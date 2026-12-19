#include "kasa_switch.h"
#include <cmath>
#include <cstdio>
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome::kasa_switch {

static constexpr uint8_t LED_MODE_ON = 0x01;
static constexpr uint8_t LED_MODE_OFF = 0x80;
static constexpr uint8_t REPLY_STATUS = 0x40;
static constexpr uint8_t REPLY_ECHO_VERSION = 0x79;
static constexpr uint8_t REPLY_ECHO_VOLTAGE = 0x7D;
static constexpr float VOLTAGE_SCALE = 0.01f;

ESPHOME_LOG_TAG(TAG, "kasa_switch");

// Off-cycle values for brightness 0..255, from a degree-6 fit through the 7 captured levels
// (5582 at 0.1%, 5287 at 16.7%, 4933 at 33.3%, 4402 at 50%, 3753 at 66.7%, 2868 at 83.3%, 500 at 100%).
// Index 0 is the OFF state (5583, one above the floor).
static constexpr uint16_t OFF_CYCLES_TABLE[256] PROGMEM = {
  5583, 5576, 5569, 5561, 5554, 5546, 5539, 5532, 5524, 5517, 5510, 5503,
  5496, 5489, 5482, 5475, 5468, 5461, 5454, 5447, 5440, 5433, 5426, 5419,
  5413, 5406, 5399, 5392, 5386, 5379, 5372, 5366, 5359, 5352, 5345, 5339,
  5332, 5325, 5318, 5312, 5305, 5298, 5291, 5284, 5277, 5270, 5263, 5256,
  5249, 5242, 5235, 5227, 5220, 5213, 5205, 5198, 5190, 5182, 5175, 5167,
  5159, 5151, 5143, 5135, 5127, 5118, 5110, 5102, 5093, 5084, 5076, 5067,
  5058, 5049, 5040, 5030, 5021, 5012, 5002, 4992, 4983, 4973, 4963, 4953,
  4942, 4932, 4922, 4911, 4901, 4890, 4879, 4868, 4857, 4846, 4835, 4823,
  4812, 4800, 4788, 4777, 4765, 4753, 4741, 4728, 4716, 4704, 4691, 4679,
  4666, 4653, 4640, 4627, 4614, 4601, 4588, 4575, 4561, 4548, 4534, 4521,
  4507, 4493, 4479, 4465, 4451, 4437, 4423, 4409, 4395, 4381, 4366, 4352,
  4337, 4323, 4308, 4294, 4279, 4264, 4250, 4235, 4220, 4205, 4190, 4175,
  4160, 4145, 4130, 4115, 4100, 4084, 4069, 4054, 4039, 4023, 4008, 3992,
  3977, 3961, 3946, 3930, 3914, 3899, 3883, 3867, 3851, 3835, 3819, 3803,
  3787, 3771, 3754, 3738, 3721, 3705, 3688, 3671, 3654, 3637, 3620, 3603,
  3585, 3568, 3550, 3532, 3514, 3496, 3477, 3459, 3440, 3420, 3401, 3381,
  3361, 3341, 3321, 3300, 3279, 3257, 3235, 3213, 3190, 3167, 3144, 3120,
  3095, 3070, 3045, 3019, 2993, 2965, 2938, 2909, 2880, 2851, 2820, 2789,
  2757, 2724, 2691, 2656, 2621, 2585, 2547, 2509, 2470, 2430, 2388, 2346,
  2302, 2257, 2211, 2163, 2114, 2064, 2012, 1959, 1904, 1848, 1790, 1730,
  1669, 1606, 1540, 1474, 1405, 1334, 1261, 1186, 1108, 1029, 947, 862,
  776, 686, 595, 500,
};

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

uint16_t KasaSwitchLight::off_cycles_for_brightness(float brightness) {
  if (brightness <= 0.0f)
    return progmem_read_uint16(&OFF_CYCLES_TABLE[0]);
  const uint8_t index = brightness >= 1.0f ? 255 : static_cast<uint8_t>(lroundf(brightness * 255.0f));
  return progmem_read_uint16(&OFF_CYCLES_TABLE[index]);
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
    off_cycles = off_cycles_for_brightness(brightness);
    // Nearest level to the brightness. Any brightness above 0 maps to at least level 1.
    const uint8_t level = static_cast<uint8_t>(1 + lroundf(brightness * (MAX_LEVEL - 1)));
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

  if (next <= 0.0f) {
    auto call = this->state_->make_call();
    call.set_state(false);
    call.set_transition_length(0);
    call.perform();
    this->stop_dim_ramp_();
    return false;
  }

  const bool at_max = next >= 1.0f;
  auto call = this->state_->make_call();
  call.set_state(true);
  call.set_brightness(at_max ? 1.0f : next);
  call.set_transition_length(0);
  call.perform();
  if (at_max) {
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
