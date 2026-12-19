#pragma once

#include "esphome/components/i2c/i2c.h"
#include "esphome/components/light/light_output.h"
#include "esphome/components/light/light_state.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/core/component.h"

namespace esphome::kasa_switch {

static constexpr uint8_t REG_GET_VERSION = 0xF9;
static constexpr uint8_t REG_GET_VOLTAGE = 0xFD;
static constexpr uint8_t CHECKSUM_XOR = 0x33;
static constexpr size_t REPLY_SIZE = 5;
static constexpr size_t VERSION_REPLY_SIZE = 6;

class KasaSwitchComponent final : public Component, public i2c::I2CDevice {
 public:
  void dump_config() override;

  /// Send a 3-byte command frame and read the reply. If reply is given, the reply_size reply bytes are stored in it.
  bool send_command(uint8_t reg, uint16_t value, uint8_t *reply = nullptr,
                    size_t reply_size = REPLY_SIZE);
};

class KasaSwitchLight final : public light::LightOutput, public Component {
 public:
  void set_hub(KasaSwitchComponent *hub) { this->hub_ = hub; }

  light::LightTraits get_traits() override;
  void setup_state(light::LightState *state) override { this->state_ = state; }
  void setup() override;
  void dump_config() override;
  void write_state(light::LightState *state) override;

  /// Start or stop a brightness ramp up.
  void dim_up(bool enable);
  /// Start or stop a brightness ramp down.
  void dim_down(bool enable);

  void set_dim_rate(float rate) { this->dim_rate_ = rate; }
  void set_dim_single_step_rate(float rate) { this->dim_single_step_rate_ = rate; }
  void set_dim_interval_ms(uint32_t interval_ms) { this->dim_interval_ms_ = interval_ms; }
  void set_dim_initial_delay_ms(uint32_t initial_delay_ms) {
    this->dim_initial_delay_ms_ = initial_delay_ms;
  }

 protected:
  enum class DimDirection : uint8_t {
    DIM_DIRECTION_NONE,
    DIM_DIRECTION_UP,
    DIM_DIRECTION_DOWN,
  };

  static constexpr uint8_t REG_SET_BRIGHTNESS = 0x05;
  static constexpr uint8_t REG_LED_INDICATOR = 0xF7;
  static constexpr uint8_t REG_SET_CONFIG = 0xFB;
  static constexpr uint8_t REG_FLOOR = 0xF2;
  static constexpr uint8_t REG_INITIAL_BRIGHTNESS = 0x0A;

  static constexpr uint16_t FLOOR_OFF_CYCLES = 0x15CE;  // level 1 (dimmest ON)
  static constexpr uint16_t OFF_CYCLES_OFF = 0x15CF;    // one above the floor
  static constexpr uint8_t MAX_LEVEL = 7;
  static constexpr uint32_t INDICATOR_DELAY_MS = 25;

  static constexpr uint32_t INDICATOR_TIMEOUT_ID = 0;
  static constexpr uint32_t DIM_INITIAL_DELAY_ID = 1;
  static constexpr uint32_t DIM_INTERVAL_ID = 2;

  static uint16_t off_cycles_for_brightness(float brightness);
  void send_indicator_(uint8_t mode, uint8_t level);
  void set_dim_ramp_(bool enable, bool up);
  void start_dim_ramp_timer_();
  bool dim_step_(float step_rate);
  void stop_dim_ramp_();

  light::LightState *state_{nullptr};
  KasaSwitchComponent *hub_{nullptr};
  float dim_rate_{0.05f};
  float dim_single_step_rate_{0.1f};
  uint32_t dim_interval_ms_{100};
  uint32_t dim_initial_delay_ms_{500};
  DimDirection dim_direction_{DimDirection::DIM_DIRECTION_NONE};
  uint8_t pending_mode_{0x80};
  uint8_t pending_level_{1};
  uint8_t last_level_{1};
};

class KasaSwitchVersionTextSensor final : public text_sensor::TextSensor,
                                          public Component {
 public:
  void set_hub(KasaSwitchComponent *hub) { this->hub_ = hub; }

  void setup() override;
  void dump_config() override;

 protected:
  KasaSwitchComponent *hub_{nullptr};
};

class KasaSwitchVoltageSensor final : public sensor::Sensor,
                                      public PollingComponent {
 public:
  void set_hub(KasaSwitchComponent *hub) { this->hub_ = hub; }

  void setup() override;
  void update() override;
  void dump_config() override;

 protected:
  KasaSwitchComponent *hub_{nullptr};
};

}  // namespace esphome::kasa_switch
