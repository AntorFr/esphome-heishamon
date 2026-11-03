#include "esphome/core/defines.h"
#if defined(USE_CLIMATE) && defined(USE_SENSOR)
#include "room_climate.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include <algorithm>
#include <cmath>

namespace esphome {
namespace heishamon {

static const char *const TAG = "heishamon.room_climate";

static const char *const FROST_PRESET = "Hors-gel";
// A demand change shows up in the heat pump frames within a few query cycles
static const uint32_t DEMAND_SETTLE_MS = 2 * 60 * 1000;
static const uint32_t WRONG_MODE_LOG_MS = 10 * 60 * 1000;
// Lets a knob settle before a hand-set target reaches the heat pump
static const uint32_t RETUNE_DELAY_MS = 5000;
// Keeps the escape flag apart from the climate restore state, which uses the entity's own key
static const uint32_t ESCAPE_PREF_VERSION = 0x7E5CA9E1;

static bool differs(float a, float b) {
  return std::isnan(a) != std::isnan(b) || (!std::isnan(a) && std::fabs(a - b) > 0.05f);
}

void HeishaMonRoomClimate::setup() {
  this->set_supported_custom_presets({FROST_PRESET});

  auto restore = this->restore_state_();
  if (restore.has_value()) {
    restore->apply(this);
  } else {
    // The mode follows the heat pump from its first frame
    this->mode = climate::CLIMATE_MODE_OFF;
    this->set_preset_(climate::CLIMATE_PRESET_COMFORT);
  }
  if (std::isnan(this->target_temperature))
    this->target_temperature = this->comfort_temperature_;

  this->escape_pref_ = this->make_entity_preference<uint8_t>(ESCAPE_PREF_VERSION);
  uint8_t stored = 0;
  if (this->escape_pref_.load(&stored) && stored != 0 && this->mode == climate::CLIMATE_MODE_HEAT) {
    this->escaped_ = true;
    this->escape_since_ms_ = millis();
  }

  this->room_sensor_->add_on_state_callback([this](float value) { this->on_room_temperature_(value); });
  if (this->room_sensor_->has_state())
    this->on_room_temperature_(this->room_sensor_->state);

  this->parent_->add_on_frame_callback([this]() { this->on_frame_(); });
  this->publish_if_changed_();
}

void HeishaMonRoomClimate::dump_config() {
  ESP_LOGCONFIG(TAG, "HeishaMon Room Climate:");
  ESP_LOGCONFIG(TAG,
                "  Zone ID: %d\n"
                "  Gain: %.2f K/K\n"
                "  Integral time: %.0f s\n"
                "  Max shift: +/-%d K\n"
                "  Hysteresis: %.2f K\n"
                "  Shift min interval: %u s\n"
                "  Sensor timeout: %u s\n"
                "  Off margin: %.1f K\n"
                "  Demand min interval: %u s\n"
                "  Max off time: %u s\n"
                "  Presets: comfort %.1f, eco %.1f, away %.1f, frost %.1f",
                this->zone_id_, this->compensator_.params.gain, this->compensator_.params.integral_time,
                this->compensator_.params.max_shift, this->compensator_.params.hysteresis,
                static_cast<unsigned>(this->shift_min_interval_ / 1000), static_cast<unsigned>(this->sensor_timeout_ / 1000),
                this->off_margin_, static_cast<unsigned>(this->demand_min_interval_ / 1000),
                static_cast<unsigned>(this->max_off_time_ / 1000), this->comfort_temperature_, this->eco_temperature_,
                this->away_temperature_, this->frost_temperature_);
  LOG_SENSOR("  ", "Room sensor", this->room_sensor_);
  LOG_SENSOR("  ", "Curve shift", this->curve_shift_sensor_);
}

climate::ClimateTraits HeishaMonRoomClimate::traits() {
  auto traits = climate::ClimateTraits();
  traits.add_feature_flags(climate::CLIMATE_SUPPORTS_CURRENT_TEMPERATURE | climate::CLIMATE_SUPPORTS_ACTION);
  traits.add_supported_mode(climate::CLIMATE_MODE_OFF);
  traits.add_supported_mode(climate::CLIMATE_MODE_HEAT);
  traits.add_supported_preset(climate::CLIMATE_PRESET_COMFORT);
  traits.add_supported_preset(climate::CLIMATE_PRESET_ECO);
  traits.add_supported_preset(climate::CLIMATE_PRESET_AWAY);
  traits.set_visual_min_temperature(5.0f);
  traits.set_visual_max_temperature(30.0f);
  traits.set_visual_target_temperature_step(0.5f);
  traits.set_visual_current_temperature_step(0.1f);
  return traits;
}

void HeishaMonRoomClimate::control(const climate::ClimateCall &call) {
  uint32_t now = millis();
  bool retune = false;

  bool preset_set = false;
  if (call.get_preset().has_value()) {
    climate::ClimatePreset preset = *call.get_preset();
    this->set_preset_(preset);
    if (preset == climate::CLIMATE_PRESET_ECO) {
      this->target_temperature = this->eco_temperature_;
    } else if (preset == climate::CLIMATE_PRESET_AWAY) {
      this->target_temperature = this->away_temperature_;
    } else {
      this->target_temperature = this->comfort_temperature_;
    }
    preset_set = retune = true;
  }
  if (call.has_custom_preset()) {
    // Frost guard is the only custom preset
    this->set_custom_preset_(call.get_custom_preset());
    this->target_temperature = this->frost_temperature_;
    preset_set = retune = true;
  }
  if (call.get_target_temperature().has_value()) {
    auto traits = this->get_traits();
    this->target_temperature = std::clamp(*call.get_target_temperature(), traits.get_visual_min_temperature(),
                                          traits.get_visual_max_temperature());
    if (!preset_set) {
      // A hand-set temperature no longer matches any preset
      this->preset.reset();
      this->clear_custom_preset_();
    }
    retune = true;
  }

  if (call.get_mode().has_value() && *call.get_mode() != this->mode) {
    if (!this->frame_seen_) {
      // Zone commands depend on the operating mode, unknown until the first frame
      ESP_LOGW(TAG, "Zone %d: heat pump state not known yet, mode change ignored", this->zone_id_);
    } else {
      this->mode = *call.get_mode();
      bool heat = this->mode == climate::CLIMATE_MODE_HEAT;
      ESP_LOGI(TAG, "Zone %d: heating %s", this->zone_id_, heat ? "on" : "off");
      this->set_escaped_(false, now);
      this->compensator_.reset();
      this->step_started_ = false;
      this->request_heat_(heat, now);
      if (!heat && this->zone_uses_curve_shift_() && this->applied_shift_() != 0) {
        // Leave the bare curve behind for whoever switches heating back on
        this->write_shift_(0, now);
      }
      retune = heat;
    }
  }

  this->publish_if_changed_(true);
  if (retune)
    this->set_timeout("retune", RETUNE_DELAY_MS, [this]() { this->step_(true); });
}

void HeishaMonRoomClimate::on_frame_() {
  uint32_t now = millis();
  this->frame_seen_ = true;

  // Follow heating switched on or off elsewhere (remote controller, other entity)
  bool actual_heat = this->parent_->get_zone_demand_active(this->zone_id_, ZoneDemand::HEAT);
  bool expected_heat = this->mode == climate::CLIMATE_MODE_HEAT && !this->escaped_;
  bool settled = !this->demand_sent_ || now - this->last_demand_ms_ >= DEMAND_SETTLE_MS;
  if (actual_heat != expected_heat && settled) {
    if (actual_heat) {
      ESP_LOGI(TAG, "Zone %d: heating switched on outside this thermostat, following it", this->zone_id_);
      this->mode = climate::CLIMATE_MODE_HEAT;
      this->set_escaped_(false, now);
      this->compensator_.reset();
      this->step_started_ = false;
    } else if (this->mode == climate::CLIMATE_MODE_HEAT) {
      ESP_LOGI(TAG, "Zone %d: heating switched off outside this thermostat, following it", this->zone_id_);
      this->mode = climate::CLIMATE_MODE_OFF;
    }
  }

  this->step_(false);

  if (this->curve_shift_sensor_ != nullptr) {
    float shift = this->zone_uses_curve_shift_() ? this->parent_->get_zone_request_temperature(this->zone_id_, false)
                                                 : NAN;
    if (differs(shift, this->published_shift_)) {
      this->published_shift_ = shift;
      this->curve_shift_sensor_->publish_state(shift);
    }
  }

  this->publish_if_changed_();
}

void HeishaMonRoomClimate::on_room_temperature_(float value) {
  this->room_ = value;
  if (!std::isnan(value)) {
    this->room_ms_ = millis();
    this->room_seen_ = true;
  }
  this->current_temperature = value;
  this->publish_if_changed_();
}

void HeishaMonRoomClimate::step_(bool force) {
  uint32_t now = millis();
  if (!this->frame_seen_ || this->mode != climate::CLIMATE_MODE_HEAT)
    return;

  if (!this->zone_uses_curve_shift_()) {
    if (!this->wrong_mode_logged_ || now - this->last_wrong_mode_log_ms_ >= WRONG_MODE_LOG_MS) {
      ESP_LOGW(TAG, "Zone %d is not on its compensation curve with water or external thermostat control: idle",
               this->zone_id_);
      this->wrong_mode_logged_ = true;
      this->last_wrong_mode_log_ms_ = now;
    }
    return;
  }

  int applied = this->applied_shift_();
  float target = this->target_temperature;

  if (!this->room_valid_(now)) {
    this->compensator_.reset();
    this->step_started_ = false;
    if (!this->room_seen_)
      return;  // Nothing measured since boot: leave the heat pump alone
    // Room temperature lost: back to the bare curve, heating on, so the house stays warm
    this->current_temperature = NAN;
    if (this->escaped_) {
      ESP_LOGW(TAG, "Zone %d: room temperature lost, heating back on", this->zone_id_);
      this->set_escaped_(false, now);
      this->request_heat_(true, now);
    }
    if (applied != 0) {
      ESP_LOGW(TAG, "Zone %d: room temperature lost, curve shift back to 0", this->zone_id_);
      this->write_shift_(0, now);
    }
    return;
  }

  float dt = this->step_started_ ? (now - this->last_step_ms_) / 1000.0f : 0.0f;
  this->last_step_ms_ = now;
  this->step_started_ = true;

  if (this->escaped_) {
    bool too_long = this->max_off_time_ > 0 && now - this->escape_since_ms_ >= this->max_off_time_;
    bool cooled = this->room_ < target && this->demand_hold_elapsed_(now);
    if (!too_long && !cooled)
      return;
    ESP_LOGI(TAG, "Zone %d: room %.1f°C %s, heating back on", this->zone_id_, this->room_,
             too_long ? "after the longest allowed pause" : "back under target");
    this->set_escaped_(false, now);
    this->request_heat_(true, now);
    this->compensator_.reset();
    dt = 0.0f;
    force = true;
  }

  float output = this->compensator_.update(this->room_, target, dt);
  int desired = this->compensator_.quantize(output, applied);
  bool interval_elapsed = !this->shift_written_ || now - this->last_write_ms_ >= this->shift_min_interval_;
  if (desired != applied && (force || interval_elapsed)) {
    ESP_LOGI(TAG, "Zone %d: room %.1f°C for %.1f°C, curve shift %+d -> %+d", this->zone_id_, this->room_, target,
             applied, desired);
    this->write_shift_(desired, now);
    applied = desired;
  }

  // Past the reach of the shift: switch the zone off until the room cools down
  if (applied <= -this->compensator_.params.max_shift && this->room_ >= target + this->off_margin_ &&
      this->demand_hold_elapsed_(now)) {
    ESP_LOGI(TAG, "Zone %d: room %.1f°C still %.1f K over target at shift %+d, heating off", this->zone_id_,
             this->room_, this->room_ - target, applied);
    this->set_escaped_(true, now);
    this->request_heat_(false, now);
  }
}

bool HeishaMonRoomClimate::room_valid_(uint32_t now) const {
  return this->room_seen_ && !std::isnan(this->room_) && now - this->room_ms_ < this->sensor_timeout_;
}

bool HeishaMonRoomClimate::zone_uses_curve_shift_() const {
  // With a room sensor in the heat pump, the request is a room temperature, not a shift
  ZoneSensorMode sensor_mode = this->parent_->get_zone_sensor_mode(this->zone_id_);
  if (sensor_mode == ZoneSensorMode::INT_THERMO || sensor_mode == ZoneSensorMode::THERMISTOR)
    return false;
  return this->parent_->get_heating_uses_curve();
}

int HeishaMonRoomClimate::applied_shift_() const {
  float request = this->parent_->get_zone_request_temperature(this->zone_id_, false);
  return std::isnan(request) ? 0 : static_cast<int>(lroundf(request));
}

void HeishaMonRoomClimate::write_shift_(int shift, uint32_t now) {
  this->parent_->set_zone_request_temperature(this->zone_id_, false, shift);
  this->last_write_ms_ = now;
  this->shift_written_ = true;
}

void HeishaMonRoomClimate::request_heat_(bool heat, uint32_t now) {
  this->parent_->request_zone_demand(this->zone_id_, heat ? ZoneDemand::HEAT : ZoneDemand::OFF);
  this->last_demand_ms_ = now;
  this->demand_sent_ = true;
}

void HeishaMonRoomClimate::set_escaped_(bool escaped, uint32_t now) {
  if (this->escaped_ == escaped)
    return;
  this->escaped_ = escaped;
  if (escaped)
    this->escape_since_ms_ = now;
  uint8_t value = escaped ? 1 : 0;
  this->escape_pref_.save(&value);
}

bool HeishaMonRoomClimate::demand_hold_elapsed_(uint32_t now) const {
  return !this->demand_sent_ || now - this->last_demand_ms_ >= this->demand_min_interval_;
}

void HeishaMonRoomClimate::publish_if_changed_(bool force) {
  if (this->mode != climate::CLIMATE_MODE_HEAT) {
    this->action = climate::CLIMATE_ACTION_OFF;
  } else if (!this->escaped_ && this->frame_seen_ &&
             this->parent_->get_zone_demand_active(this->zone_id_, ZoneDemand::HEAT)) {
    this->action = climate::CLIMATE_ACTION_HEATING;
  } else {
    this->action = climate::CLIMATE_ACTION_IDLE;
  }

  if (!force && this->mode == this->published_mode_ && this->action == this->published_action_ &&
      !differs(this->current_temperature, this->published_current_))
    return;
  this->published_mode_ = this->mode;
  this->published_action_ = this->action;
  this->published_current_ = this->current_temperature;
  this->publish_state();
}

}  // namespace heishamon
}  // namespace esphome
#endif
