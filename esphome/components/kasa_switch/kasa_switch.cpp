#include "kasa_switch.h"
#include <cmath>
#include <cstdio>
#include "esphome/core/log.h"

namespace esphome::kasa_switch {

static constexpr uint8_t LED_MODE_ON = 0x01;
static constexpr uint8_t LED_MODE_OFF = 0x80;
static constexpr uint8_t REPLY_STATUS = 0x40;
static constexpr uint8_t REPLY_ECHO_VERSION = 0x79;
static constexpr uint8_t REPLY_ECHO_VOLTAGE = 0x7D;
static constexpr float VOLTAGE_SCALE = 0.01f;

ESPHOME_LOG_TAG(TAG, "kasa_switch");

void KasaSwitchComponent::dump_config() {
  ESP_LOGCONFIG(TAG, "Kasa Switch:");
  LOG_I2C_DEVICE(this);
}

bool KasaSwitchComponent::send_command(uint8_t reg, uint16_t value, uint8_t *reply, size_t reply_size) {
  uint8_t frame[4];
  frame[0] = reg;
  frame[1] = static_cast<uint8_t>(value >> 8);
  frame[2] = static_cast<uint8_t>(value & 0xFF);
  frame[3] = frame[0] ^ frame[1] ^ frame[2] ^ CHECKSUM_XOR;

  uint8_t local_reply[VERSION_REPLY_SIZE];
  uint8_t *buffer = reply != nullptr ? reply : local_reply;
  const auto err = this->write_read(frame, sizeof(frame), buffer, reply_size);
  if (err != i2c::ERROR_OK) {
    ESP_LOGW(TAG, "I2C command 0x%02X failed", reg);
    return false;
  }

  uint8_t checksum = CHECKSUM_XOR;
  for (size_t i = 0; i + 1 < reply_size; i++)
    checksum ^= buffer[i];
  if (checksum != buffer[reply_size - 1]) {
    ESP_LOGW(TAG, "Bad reply checksum for command 0x%02X: 0x%02X, expected 0x%02X", reg,
             buffer[reply_size - 1], checksum);
  }
  return true;
}

light::LightTraits KasaSwitchLight::get_traits() {
  auto traits = light::LightTraits();
  traits.set_supported_color_modes({light::ColorMode::BRIGHTNESS});
  return traits;
}

void KasaSwitchLight::send_indicator_(uint8_t mode, uint8_t level) {
  const uint16_t value = (static_cast<uint16_t>(mode) << 8) | level;
  const bool ok = this->hub_->send_command(REG_LED_INDICATOR, value);
  this->status_comm_result(ok);
}

void KasaSwitchLight::setup() {
  // Init sequence observed on the device: version, config, floor calibration, then OFF state.
  if (!this->setup_check(this->hub_->send_command(REG_GET_VERSION, 0x0000)))
    return;
  if (!this->setup_check(this->hub_->send_command(REG_SET_CONFIG, 0x0A3C)))
    return;
  if (!this->setup_check(this->hub_->send_command(REG_FLOOR, FLOOR_OFF_CYCLES)))
    return;
  if (!this->setup_check(this->hub_->send_command(REG_INITIAL_BRIGHTNESS, OFF_CYCLES_OFF)))
    return;
  if (!this->setup_check(this->hub_->send_command(REG_LED_INDICATOR, (LED_MODE_OFF << 8) | 1)))
    return;
}

void KasaSwitchLight::dump_config() {
  ESP_LOGCONFIG(TAG, "Kasa Switch Light:");
}

static uint16_t level_off_cycles(uint8_t level) {
  // Off-cycle curve from the protocol analysis. Smaller values are brighter.
  switch (level) {
    case 1:
      return 0x15CE;  // 5582, dimmest ON
    case 2:
      return 0x14A7;  // 5287
    case 3:
      return 0x1345;  // 4933
    case 4:
      return 0x1132;  // 4402
    case 5:
      return 0x0EA9;  // 3753
    case 6:
      return 0x0B34;  // 2868
    default:
      return 0x01F4;  // 500, brightest
  }
}

void KasaSwitchLight::write_state(light::LightState *state) {
  // Use the raw brightness. The device off-cycle curve already applies the non-linear response.
  float brightness = state->current_values.get_brightness();

  uint16_t off_cycles;
  if (!state->current_values.is_on() || brightness <= 0.0f) {
    off_cycles = OFF_CYCLES_OFF;
    this->pending_mode_ = LED_MODE_OFF;
  } else {
    if (brightness > 1.0f)
      brightness = 1.0f;
    uint8_t level = static_cast<uint8_t>(ceilf(brightness * MAX_LEVEL));
    if (level < 1)
      level = 1;
    if (level > MAX_LEVEL)
      level = MAX_LEVEL;
    off_cycles = level_off_cycles(level);
    this->last_level_ = level;
    this->pending_mode_ = LED_MODE_ON;
  }

  this->pending_level_ = this->last_level_;
  if (!this->hub_->send_command(REG_SET_BRIGHTNESS, off_cycles)) {
    this->status_set_warning(LOG_STR(ESP_LOG_MSG_COMM_FAIL));
    return;
  }

  this->set_timeout(INDICATOR_TIMEOUT_ID, INDICATOR_DELAY_MS,
                    [this]() { this->send_indicator_(this->pending_mode_, this->pending_level_); });
}

void KasaSwitchVersionTextSensor::setup() {
  uint8_t reply[VERSION_REPLY_SIZE];
  if (!this->setup_check(this->hub_->send_command(REG_GET_VERSION, 0x0000, reply, sizeof(reply))))
    return;
  if (!this->setup_check(reply[0] == REPLY_STATUS && reply[1] == REPLY_ECHO_VERSION,
                         LOG_STR("Unexpected version reply")))
    return;

  char version[16];
  snprintf(version, sizeof(version), "%u.%u.%u", reply[2], reply[3], reply[4]);
  this->publish_state(version);
}

void KasaSwitchVersionTextSensor::dump_config() {
  ESP_LOGCONFIG(TAG, "Kasa Switch Version:");
}

void KasaSwitchVoltageSensor::setup() { this->update(); }

void KasaSwitchVoltageSensor::update() {
  uint8_t reply[REPLY_SIZE];
  if (!this->hub_->send_command(REG_GET_VOLTAGE, 0x0000, reply)) {
    this->status_set_warning(LOG_STR(ESP_LOG_MSG_COMM_FAIL));
    return;
  }
  if (reply[0] != REPLY_STATUS || reply[1] != REPLY_ECHO_VOLTAGE) {
    ESP_LOGW(TAG, "Unexpected voltage reply: 0x%02X 0x%02X", reply[0], reply[1]);
    this->status_set_warning(LOG_STR("Unexpected voltage reply"));
    return;
  }

  const uint16_t raw = (static_cast<uint16_t>(reply[2]) << 8) | reply[3];
  this->publish_state(raw * VOLTAGE_SCALE);
  this->status_clear_warning();
}

void KasaSwitchVoltageSensor::dump_config() {
  ESP_LOGCONFIG(TAG, "Kasa Switch Voltage:");
  LOG_UPDATE_INTERVAL(this);
}

}  // namespace esphome::kasa_switch
