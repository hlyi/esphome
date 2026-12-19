#include "kasa_switch.h"
#include <cmath>
#include <cstdio>
#include "esphome/core/log.h"

namespace esphome::kasa_switch {

static constexpr uint8_t LED_MODE_ON = 0x01;
static constexpr uint8_t LED_MODE_OFF = 0x80;
static constexpr uint8_t REPLY_STATUS = 0x40;
static constexpr uint8_t REPLY_ECHO_VERSION = 0x79;
static constexpr float MIN_BRIGHTNESS = 1.0f / 255.0f;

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
  // Debug logging of the I2C frames, disabled after the polling fix.
  // ESP_LOGD(TAG, "I2C TX %02X %04X RX %02X %02X %02X %02X %02X", reg, value, buffer[0], buffer[1],
  //          reply_size > 2 ? buffer[2] : 0, reply_size > 3 ? buffer[3] : 0,
  //          reply_size > 4 ? buffer[4] : 0);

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

void KasaSwitchLight::build_off_cycles_table_() {
  // Brightness 1/255 maps to floor_reference and 255/255 maps to MIN_OFF_CYCLES:
  // brightness = 1 - (254/255) * t^gamma, where t = (off_cycles - 500) / (floor - 500).
  const uint16_t floor_reference = this->hub_->get_floor_reference();
  this->off_cycles_table_[0] = floor_reference + 1;
  for (uint16_t i = 1; i < 256; i++) {
    const float brightness = i / 255.0f;
    const float normalized = (1.0f - brightness) * (255.0f / 254.0f);
    const float t = powf(normalized > 1.0f ? 1.0f : normalized, 1.0f / BRIGHTNESS_GAMMA);
    const float off_cycles = MIN_OFF_CYCLES + (floor_reference - MIN_OFF_CYCLES) * t;
    this->off_cycles_table_[i] = static_cast<uint16_t>(lroundf(off_cycles));
  }
}

void KasaSwitchLight::setup() {
  this->build_off_cycles_table_();
  // Init sequence observed on the device: version, config, floor calibration, then OFF state.
  if (!this->setup_check(this->hub_->send_command(REG_GET_VERSION, 0x0000)))
    return;
  if (!this->setup_check(this->hub_->send_command(REG_SET_CONFIG, 0x0A3C)))
    return;
  if (!this->setup_check(this->hub_->send_command(REG_FLOOR, this->hub_->get_floor_reference())))
    return;
  // Debug check of the floor readback, disabled after the polling fix.
  // uint8_t floor_reply[REPLY_SIZE];
  // if (this->hub_->send_command(REG_READ_FLOOR, 0x0000, floor_reply, sizeof(floor_reply))) {
  //   const uint16_t floor_readback =
  //       (static_cast<uint16_t>(floor_reply[2] & 0x7F) << 7) | (floor_reply[3] & 0x7F);
  //   ESP_LOGI(TAG, "Floor reference set to %u, device reads %u", this->hub_->get_floor_reference(),
  //            floor_readback);
  // }
  this->last_output_value_ = this->off_cycles_table_[0];
  if (!this->setup_check(this->hub_->send_command(REG_INITIAL_BRIGHTNESS, this->last_output_value_)))
    return;
  if (!this->setup_check(this->hub_->send_command(REG_LED_INDICATOR, (LED_MODE_OFF << 8) | 1)))
    return;
  this->set_interval(POLL_STATUS_INTERVAL_ID, POLL_STATUS_INTERVAL_MS, [this]() { this->poll_status_(); });
  this->set_interval(POLL_TIMING_INTERVAL_ID, POLL_TIMING_INTERVAL_MS, [this]() { this->poll_timing_(); });
}

void KasaSwitchLight::poll_status_() { this->hub_->send_command(REG_POLL_STATUS, 0x0100); }

void KasaSwitchLight::poll_timing_() {
  uint8_t reply[REPLY_SIZE];
  if (!this->hub_->send_command(REG_READ_FLOOR, 0x0000, reply, sizeof(reply)))
    return;
  const uint16_t timing = (static_cast<uint16_t>(reply[2] & 0x7F) << 7) | (reply[3] & 0x7F);
  if (timing != NO_MAINS_TIMING)
    return;
  // Without mains the device needs the floor calibration and current output again, as the original firmware does.
  if (!this->hub_->send_command(REG_FLOOR, this->hub_->get_floor_reference()))
    return;
  this->set_timeout(FLOOR_REAPPLY_TIMEOUT_ID, FLOOR_REAPPLY_DELAY_MS, [this]() {
    this->hub_->send_command(REG_SET_OUTPUT, this->last_output_value_);
  });
}

void KasaSwitchLight::dump_config() {
  ESP_LOGCONFIG(TAG, "Kasa Switch Light:");
}

uint16_t KasaSwitchLight::off_cycles_for_brightness(float brightness) const {
  if (brightness <= 0.0f)
    return this->off_cycles_table_[0];
  const uint8_t index = brightness >= 1.0f ? 255 : static_cast<uint8_t>(lroundf(brightness * 255.0f));
  return this->off_cycles_table_[index];
}

void KasaSwitchLight::write_state(light::LightState *state) {
  // Use the raw brightness. The device off-cycle curve already applies the non-linear response.
  float brightness = state->current_values.get_brightness();

  uint16_t off_cycles;
  if (!state->current_values.is_on() || brightness <= 0.0f) {
    off_cycles = this->off_cycles_table_[0];
    this->pending_mode_ = LED_MODE_OFF;
  } else {
    if (brightness > 1.0f)
      brightness = 1.0f;
    off_cycles = off_cycles_for_brightness(brightness);
    // Nearest level to the brightness. Any brightness above 0 maps to at least level 1.
    const uint8_t level = static_cast<uint8_t>(1 + lroundf(brightness * (MAX_LEVEL - 1)));
    this->last_level_ = level;
    this->pending_mode_ = LED_MODE_ON;
  }

  this->pending_level_ = this->last_level_;
  if (!this->hub_->send_command(REG_SET_OUTPUT, off_cycles)) {
    this->status_set_warning(LOG_STR(ESP_LOG_MSG_COMM_FAIL));
    return;
  }
  this->last_output_value_ = off_cycles;

  this->set_timeout(INDICATOR_TIMEOUT_ID, INDICATOR_DELAY_MS,
                    [this]() { this->send_indicator_(this->pending_mode_, this->pending_level_); });
}

void KasaSwitchLight::dim_up(bool enable) { this->set_dim_ramp_(enable, true); }

void KasaSwitchLight::dim_down(bool enable) { this->set_dim_ramp_(enable, false); }

void KasaSwitchLight::set_dim_ramp_(bool enable, bool up) {
  const bool pending_delay = this->cancel_timeout(DIM_INITIAL_DELAY_ID);
  this->cancel_interval(DIM_INTERVAL_ID);
  const DimDirection direction = this->dim_direction_;
  this->dim_direction_ = DimDirection::DIM_DIRECTION_NONE;

  if (!enable) {
    // A release during the initial delay is a short press: make one step at the larger rate.
    if (pending_delay && direction != DimDirection::DIM_DIRECTION_NONE) {
      this->dim_direction_ = direction;
      this->dim_step_(this->dim_single_step_rate_);
      this->dim_direction_ = DimDirection::DIM_DIRECTION_NONE;
    }
    return;
  }

  if (this->state_ == nullptr || !this->state_->remote_values.is_on() || this->dim_rate_ <= 0.0f ||
      this->dim_interval_ms_ == 0)
    return;

  this->dim_direction_ = up ? DimDirection::DIM_DIRECTION_UP : DimDirection::DIM_DIRECTION_DOWN;
  if (this->dim_initial_delay_ms_ == 0) {
    this->start_dim_ramp_timer_();
  } else {
    this->set_timeout(DIM_INITIAL_DELAY_ID, this->dim_initial_delay_ms_,
                      [this]() { this->start_dim_ramp_timer_(); });
  }
}

void KasaSwitchLight::start_dim_ramp_timer_() {
  if (this->dim_direction_ == DimDirection::DIM_DIRECTION_NONE)
    return;
  if (this->dim_step_(this->dim_rate_)) {
    this->set_interval(DIM_INTERVAL_ID, this->dim_interval_ms_,
                       [this]() { this->dim_step_(this->dim_rate_); });
  }
}

bool KasaSwitchLight::dim_step_(float step_rate) {
  if (this->state_ == nullptr) {
    this->stop_dim_ramp_();
    return false;
  }

  const bool up = this->dim_direction_ == DimDirection::DIM_DIRECTION_UP;
  const auto &values = this->state_->remote_values;
  if (!values.is_on()) {
    this->stop_dim_ramp_();
    return false;
  }
  const float current = values.get_brightness();
  const float next = current + (up ? step_rate : -step_rate);

  const bool at_min = !up && next <= MIN_BRIGHTNESS;
  const bool at_max = up && next >= 1.0f;
  auto call = this->state_->make_call();
  call.set_state(true);
  call.set_brightness(at_min ? MIN_BRIGHTNESS : at_max ? 1.0f : next);
  call.set_transition_length(0);
  call.perform();
  if (at_min || at_max) {
    this->stop_dim_ramp_();
    return false;
  }
  return true;
}

void KasaSwitchLight::stop_dim_ramp_() {
  this->cancel_timeout(DIM_INITIAL_DELAY_ID);
  this->cancel_interval(DIM_INTERVAL_ID);
  this->dim_direction_ = DimDirection::DIM_DIRECTION_NONE;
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

}  // namespace esphome::kasa_switch
