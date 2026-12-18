#pragma once

#include "esphome/core/component.h"
#include "esphome/components/output/float_output.h"
#include "esphome/components/i2c/i2c.h"

namespace esphome {
namespace pca9685_manual {

enum class PhaseBalancer {
  NONE = 0x00,
  LINEAR = 0x01,
  MANUAL = 0x02,
};

/// Inverts polarity of channel output signal
inline constexpr uint8_t PCA9685_MODE_INVERTED = 0x10;
/// Channel update happens upon ACK (post-set) rather than on STOP (endTransmission)
inline constexpr uint8_t PCA9685_MODE_OUTPUT_ONACK = 0x08;
/// Use a totem-pole (push-pull) style output rather than an open-drain structure.
inline constexpr uint8_t PCA9685_MODE_OUTPUT_TOTEM_POLE = 0x04;
/// For active low output enable, sets channel output to high-impedance state
inline constexpr uint8_t PCA9685_MODE_OUTNE_HIGHZ = 0x02;
/// Similarly, sets channel output to high if in totem-pole mode, otherwise
inline constexpr uint8_t PCA9685_MODE_OUTNE_LOW = 0x01;

/// Sentinel value meaning "no manual phase configured for this channel"
static constexpr uint16_t PCA9685_NO_MANUAL_PHASE = 0xFFFF;

class PCA9685Output;

class PCA9685Channel : public output::FloatOutput {
 public:
  void set_channel(uint8_t channel) { channel_ = channel; }
  void set_parent(PCA9685Output *parent) { parent_ = parent; }
  void set_manual_phase(uint16_t phase) { manual_phase_ = phase; }
  bool has_manual_phase() const { return manual_phase_ != PCA9685_NO_MANUAL_PHASE; }
  uint16_t get_manual_phase() const { return manual_phase_; }

 protected:
  friend class PCA9685Output;

  void write_state(float state) override;

  uint8_t channel_;
  uint16_t manual_phase_{PCA9685_NO_MANUAL_PHASE};
  PCA9685Output *parent_;
};

/// PCA9685 float output component.
class PCA9685Output : public Component, public i2c::I2CDevice {
 public:
  PCA9685Output(uint8_t mode = PCA9685_MODE_OUTPUT_ONACK | PCA9685_MODE_OUTPUT_TOTEM_POLE) : mode_(mode) {}

  void register_channel(PCA9685Channel *channel);

  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::HARDWARE; }
  void loop() override;
  void set_extclk(bool extclk) { this->extclk_ = extclk; }
  void set_frequency(float frequency) { this->frequency_ = frequency; }
  void set_phase_balancer(PhaseBalancer balancer) { this->balancer_ = balancer; }

 protected:
  friend PCA9685Channel;

  void set_channel_value_(uint8_t channel, uint16_t value) {
    if (this->pwm_amounts_[channel] != value)
      this->dirty_mask_ |= (1u << channel);
    this->pwm_amounts_[channel] = value;
  }

  float frequency_;
  uint8_t mode_;
  bool extclk_ = false;
  PhaseBalancer balancer_ = PhaseBalancer::LINEAR;

  uint8_t min_channel_{0xFF};
  uint8_t max_channel_{0x00};
  uint16_t pwm_amounts_[16] = {
      0,
  };
  // Per-channel manual phase offsets (PCA9685_NO_MANUAL_PHASE = not set)
  uint16_t manual_phases_[16] = {
      PCA9685_NO_MANUAL_PHASE, PCA9685_NO_MANUAL_PHASE, PCA9685_NO_MANUAL_PHASE, PCA9685_NO_MANUAL_PHASE,
      PCA9685_NO_MANUAL_PHASE, PCA9685_NO_MANUAL_PHASE, PCA9685_NO_MANUAL_PHASE, PCA9685_NO_MANUAL_PHASE,
      PCA9685_NO_MANUAL_PHASE, PCA9685_NO_MANUAL_PHASE, PCA9685_NO_MANUAL_PHASE, PCA9685_NO_MANUAL_PHASE,
      PCA9685_NO_MANUAL_PHASE, PCA9685_NO_MANUAL_PHASE, PCA9685_NO_MANUAL_PHASE, PCA9685_NO_MANUAL_PHASE,
  };
  bool registered_channels_[16] = { false };
  // Bit n set = channel n must be (re)written over I2C. Only changed channels are sent,
  // which keeps the bus quiet during 15 ms animation ticks. All ones = write everything.
  uint16_t dirty_mask_{0xFFFF};
  // Channels for which the "pulse wraps over period end" warning was already logged.
  uint16_t wrap_warned_mask_{0};
};

}  // namespace pca9685_manual
}  // namespace esphome
