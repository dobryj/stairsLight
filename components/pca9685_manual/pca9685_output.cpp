#include "pca9685_output.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

namespace esphome {
namespace pca9685_manual {

static const char *const TAG = "pca9685_manual";

// PCA9685 mode constants are now inline constexpr in pca9685_output.h

static const uint8_t PCA9685_REGISTER_MODE1 = 0x00;
static const uint8_t PCA9685_REGISTER_MODE2 = 0x01;
static const uint8_t PCA9685_REGISTER_LED0 = 0x06;
static const uint8_t PCA9685_REGISTER_ALL_LED_OFF_H = 0xFD;
static const uint8_t PCA9685_REGISTER_PRE_SCALE = 0xFE;
static const uint8_t PCA9685_LED_FULL_OFF_ON = 0x10;  // bit 4 of LEDn_OFF_H

static const uint8_t PCA9685_MODE1_RESTART = 0b10000000;
static const uint8_t PCA9685_MODE1_EXTCLK = 0b01000000;
static const uint8_t PCA9685_MODE1_AUTOINC = 0b00100000;
static const uint8_t PCA9685_MODE1_SLEEP = 0b00010000;

void PCA9685Output::setup() {
  // No software reset here: a real PCA9685 SWRST is an I2C general call (addr 0x00) and
  // would reset BOTH chips on the bus, wiping the one that was already set up.
  //
  // Force every channel to FULL OFF before anything else. After an ESP-only reset the
  // PCA keeps its previous LED registers (and /OE latch may still be enabled), so the
  // stairs would stay lit until the first loop(). Full OFF has priority over full ON.
  // This first write also serves as the presence check of the chip.
  if (!this->write_byte(PCA9685_REGISTER_ALL_LED_OFF_H, PCA9685_LED_FULL_OFF_ON)) {
    this->mark_failed();
    return;
  }

  if (!this->write_byte(PCA9685_REGISTER_MODE1, PCA9685_MODE1_RESTART | PCA9685_MODE1_AUTOINC)) {
    this->mark_failed();
    return;
  }
  if (!this->write_byte(PCA9685_REGISTER_MODE2, this->mode_)) {
    this->mark_failed();
    return;
  }

  uint8_t mode1;
  if (!this->read_byte(PCA9685_REGISTER_MODE1, &mode1)) {
    this->mark_failed();
    return;
  }
  mode1 = (mode1 & ~PCA9685_MODE1_RESTART) | PCA9685_MODE1_SLEEP;
  if (!this->write_byte(PCA9685_REGISTER_MODE1, mode1)) {
    this->mark_failed();
    return;
  }

  int pre_scaler = 3;
  if (this->extclk_) {
    mode1 = mode1 | PCA9685_MODE1_EXTCLK;
    if (!this->write_byte(PCA9685_REGISTER_MODE1, mode1)) {
      this->mark_failed();
      return;
    }
  } else {
    pre_scaler = static_cast<int>((25000000 / (4096 * this->frequency_)) - 1);
    pre_scaler = clamp(pre_scaler, 3, 255);

    ESP_LOGV(TAG, "  -> Prescaler: %d", pre_scaler);
  }
  if (!this->write_byte(PCA9685_REGISTER_PRE_SCALE, pre_scaler)) {
    this->mark_failed();
    return;
  }

  mode1 = (mode1 & ~PCA9685_MODE1_SLEEP) | PCA9685_MODE1_RESTART;
  if (!this->write_byte(PCA9685_REGISTER_MODE1, mode1)) {
    this->mark_failed();
    return;
  }
  delayMicroseconds(500);

  // Validate manual phase: every registered channel must have a phase configured.
  if (this->balancer_ == PhaseBalancer::MANUAL) {
    bool valid = true;
    for (uint8_t channel = 0; channel < 16; channel++) {
      if (this->registered_channels_[channel] && this->manual_phases_[channel] == PCA9685_NO_MANUAL_PHASE) {
        ESP_LOGE(TAG,
                 "phase_balancer is 'manual' but channel %u has no 'phase' configured! "
                 "All channels must have an explicit phase value.",
                 channel);
        valid = false;
      }
    }
    if (!valid) {
      this->mark_failed();
      return;
    }
  }

  this->loop();
}

void PCA9685Output::dump_config() {
  ESP_LOGCONFIG(TAG,
                "PCA9685:\n"
                "  Mode: 0x%02X",
                this->mode_);
  if (this->extclk_) {
    ESP_LOGCONFIG(TAG, "  EXTCLK: enabled");
  } else {
    ESP_LOGCONFIG(TAG,
                  "  EXTCLK: disabled\n"
                  "  Frequency: %.0f Hz",
                  this->frequency_);
  }
  const char *balancer_str = "unknown";
  switch (this->balancer_) {
    case PhaseBalancer::NONE:   balancer_str = "none";   break;
    case PhaseBalancer::LINEAR: balancer_str = "linear"; break;
    case PhaseBalancer::MANUAL: balancer_str = "manual"; break;
  }
  ESP_LOGCONFIG(TAG, "  Phase balancer: %s", balancer_str);
  if (this->balancer_ == PhaseBalancer::MANUAL) {
    for (uint8_t channel = 0; channel < 16; channel++) {
      if (this->registered_channels_[channel])
        ESP_LOGCONFIG(TAG, "  Channel %2u: phase %4u", channel, this->manual_phases_[channel]);
    }
  }
  if (this->is_failed()) {
    ESP_LOGE(TAG, "Setting up PCA9685 failed!");
  }
}

void PCA9685Output::loop() {
  if (this->dirty_mask_ == 0)
    return;

  for (uint8_t channel = 0; channel < 16; channel++) {
    if (!(this->dirty_mask_ & (1u << channel)))
      continue;
    if (this->balancer_ == PhaseBalancer::MANUAL) {
        if (this->manual_phases_[channel] == PCA9685_NO_MANUAL_PHASE) continue;
    } else {
        if (channel < this->min_channel_ || channel > this->max_channel_) continue;
    }

    uint16_t phase_begin;
    switch (this->balancer_) {
      case PhaseBalancer::NONE:
        phase_begin = 0;
        break;
      case PhaseBalancer::LINEAR: {
        const uint16_t num_channels = this->max_channel_ - this->min_channel_ + 1;
        const uint16_t phase_delta_begin = 4096 / num_channels;
        phase_begin = (channel - this->min_channel_) * phase_delta_begin;
        break;
      }
      case PhaseBalancer::MANUAL:
        phase_begin = this->manual_phases_[channel];
        break;
      default:
        return;
    }
    // ON = phase_begin, OFF = phase_begin + duty. The config must keep phase + max duty
    // <= 4096: although the datasheet allows OFF < ON (wrap over the period end), the
    // chip glitches when such a value is changed. The wrap branch below is kept only so
    // the pulse length stays correct; it is reported once per channel.
    uint16_t phase_end;
    uint16_t amount = this->pwm_amounts_[channel];
    if (amount == 0) {
      phase_end = 4096;
    } else if (amount >= 4096) {
      phase_begin = 4096;
      phase_end = 0;
    } else {
      phase_end = phase_begin + amount;
      if (phase_end >= 4096) {
        phase_end -= 4096;
        if (!(this->wrap_warned_mask_ & (1u << channel))) {
          this->wrap_warned_mask_ |= (1u << channel);
          ESP_LOGW(TAG,
                   "Channel %u: phase %u + duty %u > 4096, pulse wraps over period end "
                   "(glitches on change). Lower the phase or the max brightness.",
                   channel, phase_begin, amount);
        }
      }
    }

    ESP_LOGVV(TAG, "Channel %02u: amount=%04u phase_begin=%04u phase_end=%04u", channel, amount, phase_begin,
              phase_end);

    uint8_t data[4];
    data[0] = phase_begin & 0xFF;
    data[1] = (phase_begin >> 8) & 0xFF;
    data[2] = phase_end & 0xFF;
    data[3] = (phase_end >> 8) & 0xFF;

    uint8_t reg = PCA9685_REGISTER_LED0 + 4 * channel;
    if (!this->write_bytes(reg, data, 4)) {
      // keep remaining bits set -> retried on next loop()
      this->status_set_warning();
      return;
    }
    this->dirty_mask_ &= ~(1u << channel);
  }

  this->dirty_mask_ = 0;  // also clears bits of channels skipped above (not in use)
  this->status_clear_warning();
}

void PCA9685Output::register_channel(PCA9685Channel *channel) {
  auto c = channel->channel_;
  this->min_channel_ = std::min(this->min_channel_, c);
  this->max_channel_ = std::max(this->max_channel_, c);
  this->registered_channels_[c] = true;
  // Initial physical state = logical OFF. For an inverted channel (e.g. the status LED,
  // which sinks current) logical OFF means full duty, otherwise it would light at boot.
  this->pwm_amounts_[c] = channel->is_inverted() ? 4096 : 0;
  // Copy the manual phase from the channel object into the parent's lookup table.
  if (channel->has_manual_phase()) {
    this->manual_phases_[c] = channel->get_manual_phase();
  }
  channel->set_parent(this);
}

void PCA9685Channel::write_state(float state) {
  const uint16_t max_duty = 4096;
  const float duty_rounded = roundf(state * max_duty);
  auto duty = static_cast<uint16_t>(duty_rounded);
  this->parent_->set_channel_value_(this->channel_, duty);
}

}  // namespace pca9685_manual
}  // namespace esphome
