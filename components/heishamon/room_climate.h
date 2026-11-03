#pragma once
#include "esphome/core/defines.h"
#if defined(USE_CLIMATE) && defined(USE_SENSOR)

#include "esphome/core/component.h"
#include "esphome/core/preferences.h"
#include "esphome/components/climate/climate.h"
#include "esphome/components/sensor/sensor.h"
#include "heishamon.h"
#include "room_compensation.h"

namespace esphome {
namespace heishamon {

// Room thermostat on top of the water law. Target and current are ROOM temperatures: the
// zone stays on its compensation curve and only the curve shift moves, in whole degrees.
// Past the reach of the shift, the zone demand is switched off, then back on.
class HeishaMonRoomClimate : public climate::Climate, public Component {
 public:
  void set_parent(HeishamonComponent *parent) { parent_ = parent; }
  void set_zone_id(uint8_t zone_id) { zone_id_ = zone_id; }
  void set_room_sensor(sensor::Sensor *sensor) { room_sensor_ = sensor; }
  void set_curve_shift_sensor(sensor::Sensor *sensor) { curve_shift_sensor_ = sensor; }
  void set_gain(float gain) { compensator_.params.gain = gain; }
  void set_integral_time(uint32_t ms) { compensator_.params.integral_time = ms / 1000.0f; }
  void set_max_shift(int max_shift) { compensator_.params.max_shift = max_shift; }
  void set_hysteresis(float hysteresis) { compensator_.params.hysteresis = hysteresis; }
  void set_shift_min_interval(uint32_t ms) { shift_min_interval_ = ms; }
  void set_sensor_timeout(uint32_t ms) { sensor_timeout_ = ms; }
  void set_off_margin(float margin) { off_margin_ = margin; }
  void set_demand_min_interval(uint32_t ms) { demand_min_interval_ = ms; }
  void set_max_off_time(uint32_t ms) { max_off_time_ = ms; }
  void set_preset_temperatures(float comfort, float eco, float away, float frost) {
    comfort_temperature_ = comfort;
    eco_temperature_ = eco;
    away_temperature_ = away;
    frost_temperature_ = frost;
  }

  void setup() override;
  void dump_config() override;

  climate::ClimateTraits traits() override;
  void control(const climate::ClimateCall &call) override;

 protected:
  void on_frame_();
  void on_room_temperature_(float value);
  // Runs the controller; force skips the minimum interval between two shift writes
  void step_(bool force);
  bool room_valid_(uint32_t now) const;
  bool zone_uses_curve_shift_() const;
  // Shift the heat pump currently applies (0 while unknown)
  int applied_shift_() const;
  void write_shift_(int shift, uint32_t now);
  void request_heat_(bool heat, uint32_t now);
  void set_escaped_(bool escaped, uint32_t now);
  bool demand_hold_elapsed_(uint32_t now) const;
  // Publishes when mode, action or room temperature moved (always when forced)
  void publish_if_changed_(bool force = false);

  HeishamonComponent *parent_{nullptr};
  uint8_t zone_id_{1};
  sensor::Sensor *room_sensor_{nullptr};
  sensor::Sensor *curve_shift_sensor_{nullptr};
  RoomCompensator compensator_;

  uint32_t shift_min_interval_{15 * 60 * 1000};
  uint32_t sensor_timeout_{30 * 60 * 1000};
  float off_margin_{1.0f};
  uint32_t demand_min_interval_{30 * 60 * 1000};
  uint32_t max_off_time_{6 * 60 * 60 * 1000};
  float comfort_temperature_{20.0f};
  float eco_temperature_{18.0f};
  float away_temperature_{16.0f};
  float frost_temperature_{8.0f};

  // Room temperature
  float room_{NAN};
  uint32_t room_ms_{0};
  bool room_seen_{false};

  // Controller timing
  bool frame_seen_{false};
  uint32_t last_step_ms_{0};
  bool step_started_{false};
  uint32_t last_write_ms_{0};
  bool shift_written_{false};
  float published_shift_{NAN};
  uint32_t last_wrong_mode_log_ms_{0};
  bool wrong_mode_logged_{false};

  // Zone demand: escaped_ = switched off by this thermostat because the room is too warm
  bool escaped_{false};
  uint32_t escape_since_ms_{0};
  uint32_t last_demand_ms_{0};
  bool demand_sent_{false};
  ESPPreferenceObject escape_pref_;

  // Last state handed to publish_state()
  climate::ClimateMode published_mode_{climate::CLIMATE_MODE_OFF};
  climate::ClimateAction published_action_{climate::CLIMATE_ACTION_OFF};
  float published_current_{NAN};
};

}  // namespace heishamon
}  // namespace esphome
#endif
