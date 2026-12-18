#pragma once

#include "esphome/components/i2c/i2c.h"
#include "esphome/components/light/light_output.h"
#include "esphome/components/light/light_state.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/core/component.h"

namespace esphome::tplink_hs220 {

static constexpr uint8_t REG_GET_VERSION = 0xF9;
static constexpr uint8_t REG_GET_VOLTAGE = 0xFD;
static constexpr uint8_t CHECKSUM_XOR = 0x33;
static constexpr size_t REPLY_SIZE = 5;
static constexpr size_t VERSION_REPLY_SIZE = 6;

/// Send a 3-byte command frame and read the reply. If reply is given, the reply_size reply bytes are stored in it.
bool send_command(i2c::I2CDevice *device, uint8_t reg, uint16_t value, uint8_t *reply = nullptr,
                  size_t reply_size = REPLY_SIZE);

class TPLinkHS220Light final : public light::LightOutput, public Component, public i2c::I2CDevice {
 public:
  light::LightTraits get_traits() override;
  void setup() override;
  void dump_config() override;
  void write_state(light::LightState *state) override;

 protected:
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

  void send_indicator_(uint8_t mode, uint8_t level);

  uint8_t pending_mode_{0x80};
  uint8_t pending_level_{1};
  uint8_t last_level_{1};
};

class TPLinkHS220VersionTextSensor final : public text_sensor::TextSensor,
                                           public Component,
                                           public i2c::I2CDevice {
 public:
  void setup() override;
  void dump_config() override;
};

class TPLinkHS220VoltageSensor final : public sensor::Sensor,
                                       public PollingComponent,
                                       public i2c::I2CDevice {
 public:
  void setup() override;
  void update() override;
  void dump_config() override;
};

}  // namespace esphome::tplink_hs220
