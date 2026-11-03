#pragma once
// Room compensation of the water law. Kept free of ESPHome types so the maths can be
// unit-tested on the host (tests/test_room_compensation.cpp).
#include <algorithm>
#include <cmath>

namespace esphome {
namespace heishamon {

struct RoomCompensationParams {
  float gain{2.0f};               // K of curve shift per K of room error
  float integral_time{14400.0f};  // s for the integral to repeat the proportional action
  int max_shift{5};               // Panasonic accepts -5..+5 K
  float hysteresis{0.2f};         // K past the half degree before the whole shift moves
  float max_step{600.0f};         // s: longest gap integrated at once (gaps are not caught up)
};

// PI controller turning the room error (target - room) into a curve shift:
// output = gain * (error + integral / integral_time), clamped to +/-max_shift
class RoomCompensator {
 public:
  RoomCompensationParams params;

  // Integrates one sample taken dt seconds after the previous one and returns the output
  float update(float room, float target, float dt) {
    float error = target - room;
    float limit = static_cast<float>(this->params.max_shift);
    dt = std::min(std::max(dt, 0.0f), this->params.max_step);

    // Anti-windup: the integral alone never asks for more than the full range...
    float integral_limit = limit * this->params.integral_time / this->params.gain;
    float candidate = std::clamp(this->integral_ + error * dt, -integral_limit, integral_limit);
    // ...and stops growing while the output is already saturated in the direction of the error
    float raw = this->output_(error, candidate);
    bool winding_up = (raw > limit && error > 0.0f) || (raw < -limit && error < 0.0f);
    if (!winding_up)
      this->integral_ = candidate;

    return std::clamp(this->output_(error, this->integral_), -limit, limit);
  }

  // Whole-degree shift for an output, holding the current one inside the hysteresis band
  int quantize(float output, int current) const {
    int max_shift = this->params.max_shift;
    float limit = static_cast<float>(max_shift);
    output = std::clamp(output, -limit, limit);
    if (current >= -max_shift && current <= max_shift &&
        std::fabs(output - static_cast<float>(current)) <= 0.5f + this->params.hysteresis)
      return current;
    return std::clamp(static_cast<int>(std::lround(output)), -max_shift, max_shift);
  }

  void reset() { this->integral_ = 0.0f; }
  float integral() const { return this->integral_; }

 protected:
  float output_(float error, float integral) const {
    return this->params.gain * (error + integral / this->params.integral_time);
  }

  float integral_{0.0f};
};

}  // namespace heishamon
}  // namespace esphome
