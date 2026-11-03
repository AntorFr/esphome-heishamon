#pragma once

#include "esphome/core/component.h"
#include "esphome/core/gpio.h"
#include "esphome/components/uart/uart.h"
#include "esphome/core/log.h"
#include "heishamon_protocol.h"
#include "heishamon_callbacks.h"
#include <vector>
#include <map>
#include <string>
#include <functional>

// Conditional includes for optional components
#ifdef USE_CLIMATE
#include "esphome/components/climate/climate.h"
#endif
#ifdef USE_WATER_HEATER
#include "esphome/components/water_heater/water_heater.h"
#endif

namespace esphome {
namespace heishamon {

// Forward declarations
#ifdef USE_CLIMATE
class HeishaMonClimate;
#endif
#ifdef USE_NUMBER
class HeishamonNumber;
#endif
#ifdef USE_WATER_HEATER
class HeishamonWaterHeater;
#endif

// Structure for topics and their data
struct HeishaTopic {
  std::string name;
  uint8_t byte_index;
  std::function<float(uint8_t)> decode_func;
  std::string unit;
  std::string description;
};

// Structure for topics and their data
struct TopicData {
  std::string topic;
  float value;
  bool valid;
};

// Zone Sensor Mode enum (from TOP111/TOP112)
enum class ZoneSensorMode : uint8_t {
  WATER = 0,
  EXT_THERMO = 1,
  INT_THERMO = 2,
  THERMISTOR = 3
};

// Temperatures travel as byte - 128. A model without the probe or setting sends
// filler instead (0x00 -> -128 °C, other fillers seen too); nothing an Aquarea
// measures or sets goes below -50 °C / K, so such a value means "not provided".
static constexpr float MIN_PLAUSIBLE_TEMPERATURE = -50.0f;
inline float plausible_temperature(float value) { return value < MIN_PLAUSIBLE_TEMPERATURE ? NAN : value; }

// What a climate entity asks of its zone
enum class ZoneDemand : uint8_t { OFF, HEAT, COOL };

// Compensation curve: water target_high at outside_low, target_low at outside_high
struct CompensationCurve {
  float target_high{NAN};
  float target_low{NAN};
  float outside_low{NAN};
  float outside_high{NAN};
};

class HeishamonComponent : public Component, public uart::UARTDevice {
 public:
  HeishamonComponent();
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  // Configuration
  void set_update_interval(uint32_t interval) { this->update_interval_ = interval; }
  void set_listen_only(bool listen_only) { 
    this->listen_only_ = listen_only; 
    if (this->protocol_) {
      this->protocol_->set_listen_only(listen_only);
    }
  }
  void set_optional_pcb(bool optional_pcb) {
    this->optional_pcb_ = optional_pcb;
    if (this->protocol_) {
      this->protocol_->set_optional_pcb(optional_pcb);
    }
  }
  void set_tx_enable_pin(GPIOPin *pin) { this->tx_enable_pin_ = pin; }

  // Public functions for sensors
  void register_sensor_callback(const std::string &topic, std::function<void(float)> &&callback);
  void register_binary_sensor_callback(const std::string &topic, std::function<void(bool)> callback);
  void register_switch_callback(const std::string &topic, std::function<void(bool)> callback);
  void register_select_callback(const std::string &topic, std::function<void(const std::string&)> callback);
  void register_text_sensor_callback(const std::string &topic, std::function<void(const std::string&)> callback);

  // Command sending functions
  void send_command(const std::string &command);
  void send_command(const std::string &command, const std::string &value);
  bool send_command(const std::string &command, uint8_t value);
  bool send_command(const std::vector<uint8_t> &command);
  void create_command(const std::string &command, uint8_t value);
  bool send_number_command(const std::string &command, float value);

  // Climate support (zone = 1 or 2)
  void request_zone_demand(uint8_t zone, ZoneDemand demand);
  void set_zone_request_temperature(uint8_t zone, bool cool, int value);
  float get_zone_current_temperature(uint8_t zone) const;
  // TOP27/28/34/35: a shift (-5..+5) in compensation curve mode, an absolute temperature otherwise
  float get_zone_request_temperature(uint8_t zone, bool cool) const;
  // Water temperature the compensation curve yields for the current outdoor temperature (NAN if unknown)
  float get_zone_curve_temperature(uint8_t zone, bool cool) const;
  bool get_zone_demand_active(uint8_t zone, ZoneDemand demand) const;
  bool get_heating_uses_curve() const { return this->heating_uses_curve_; }
  bool get_cooling_uses_curve() const { return this->cooling_uses_curve_; }
  ZoneSensorMode get_zone_sensor_mode(uint8_t zone) const {
    return zone == 2 ? this->zone2_sensor_mode_ : this->zone1_sensor_mode_;
  }
  // Called after each decoded heat pump frame, once the zone state above is up to date
  void add_on_frame_callback(std::function<void()> &&callback) { this->frame_callbacks_.push_back(std::move(callback)); }

  // DHW (Domestic Hot Water) getters
  float get_dhw_current_temperature() const { return this->dhw_current_temp_; }
  float get_dhw_target_temperature() const { return this->dhw_target_temp_; }
  bool get_dhw_heating_state() const { return this->dhw_heating_state_; }
  int get_dhw_mode() const { return this->dhw_mode_; }
  
  // Optional component registration - only defined if components are used
#ifdef USE_CLIMATE
  void register_climate_component(class HeishaMonClimate *climate);
#endif
#ifdef USE_WATER_HEATER
  void register_water_heater(class HeishamonWaterHeater *water_heater);
#endif
  
#ifdef USE_NUMBER
  void register_number(class HeishamonNumber *number);
#endif

 protected:
  // Protocol layer data callback
  void on_protocol_data_received(const std::vector<uint8_t> &data, uint8_t data_type);
  
  // Data processing
  void decode_and_notify_sensors(const std::vector<uint8_t> &data);
  
  // Core components
  HeishamonProtocol *protocol_{nullptr};
  HeishamonCallbackManager *callback_manager_{nullptr};
  
  // Configuration
  uint32_t update_interval_{15000};
  bool listen_only_{false};
  bool optional_pcb_{false};
  GPIOPin *tx_enable_pin_{nullptr};
  
  // Timing
  uint32_t last_run_time_{0};
  uint32_t last_optional_pcb_time_{0};
  bool initial_query_sent_{false};
  
  // Optional components - only defined if the component is used
#ifdef USE_CLIMATE
  std::vector<class HeishaMonClimate *> climate_components_;
#endif
  
#ifdef USE_NUMBER
  std::vector<class HeishamonNumber *> number_components_;
#endif
  
#ifdef USE_WATER_HEATER
  std::vector<class HeishamonWaterHeater *> water_heater_components_;
#endif
  
  std::vector<std::function<void()>> frame_callbacks_;

  // Climate state tracking
  bool heatpump_on_{false};
  uint8_t operation_mode_{0};  // byte 6, low 6 bits (TOP4 raw)
  uint8_t zones_state_{0};     // TOP94: 0=Zone 1, 1=Zone 2, 2=both
  bool heating_uses_curve_{false};  // TOP76
  bool cooling_uses_curve_{false};  // TOP81
  float outdoor_temp_{NAN};
  float zone_current_temp_[2]{NAN, NAN};
  float zone_heat_request_temp_[2]{NAN, NAN};
  float zone_cool_request_temp_[2]{NAN, NAN};
  CompensationCurve zone_heat_curve_[2];
  CompensationCurve zone_cool_curve_[2];

  // DHW state tracking
  float dhw_current_temp_{NAN};
  float dhw_target_temp_{45.0f};
  bool dhw_heating_state_{false};
  int dhw_mode_{0};

  // Zone sensor modes (TOP111/TOP112)
  ZoneSensorMode zone1_sensor_mode_{ZoneSensorMode::WATER};
  ZoneSensorMode zone2_sensor_mode_{ZoneSensorMode::WATER};

  // Decoding and data processing
  void decode_heatpump_data(const std::vector<uint8_t> &data);
  void decode_optional_data(const std::vector<uint8_t> &data);
  
  // Decoding functions (ported from HeishaMon)
  float unknown(uint8_t input);
  float get_bit_1_and_2(uint8_t input);
  float get_bit_3_and_4(uint8_t input);
  float get_bit_5_and_6(uint8_t input);
  float get_bit_7_and_8(uint8_t input);
  float get_int_minus_1(uint8_t input);
  float get_int_minus_128(uint8_t input);
  float get_int_minus_1_div_5(uint8_t input);
  float get_int_minus_1_div_50(uint8_t input);
  float get_int_minus_1_times_10(uint8_t input);
  float get_int_minus_1_times_50(uint8_t input);
  float get_power(uint8_t input);
  float get_pump_flow(const std::vector<uint8_t> &data);
  
  // Additional decoding functions for Phase 1 sensors
  float get_dhw_power(uint8_t input);
  float get_heat_delta(uint8_t input);
  float get_cool_delta(uint8_t input);
  float get_operating_hours(uint8_t input);
  float get_cop(const std::vector<uint8_t> &data);
  float get_zone_valve_pid(uint8_t input);
  
  // Select value decoding functions
  std::string decode_operation_mode(uint8_t input);
  
  // Topics définis
  std::vector<HeishaTopic> topics_;
  std::vector<HeishaTopic> optional_topics_;
};

}  // namespace heishamon
}  // namespace esphome
