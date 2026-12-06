#pragma once
#include <stdint.h>
#include "../src/turntable_encoder_gate.h"
#include "../src/turntable_sensitivity.h"

class TurntableGate {
public:
  void reset(uint8_t raw, uint8_t position, uint32_t now) {
    previous = raw; output = position;
    state = {}; state.last_motion = now; fraction = 0; accepted_steps_value = scaled_steps_value = 0;
  }
  uint8_t update(uint8_t raw, uint32_t now, uint8_t counts) {
    int16_t delta = static_cast<int16_t>(raw) - previous;
    if (delta > 127) delta -= 256;
    if (delta < -128) delta += 256;
    previous = raw;
    return update_steps(delta, now, counts, 6);
  }
  uint8_t update_steps(int32_t steps, uint32_t now, uint8_t counts, uint8_t sensitivity) {
    accepted_steps_value = beef_encoder_gate_update(&state, steps, now, counts);
    sensitivity = beef_sensitivity_units(sensitivity);
    const int64_t total = (int64_t)fraction + (int64_t)accepted_steps_value * sensitivity;
    const int64_t scaled = total / 12;
    scaled_steps_value = beef_encoder_clamp_i32(scaled);
    output = static_cast<uint8_t>(output + static_cast<uint8_t>(scaled));
    fraction = static_cast<int32_t>(total % 12);
    return output;
  }
  uint8_t update_milli(int32_t steps, uint32_t now, uint8_t counts, uint16_t milli) {
    return update_milli_split(steps,now,counts,counts,milli);
  }
  uint8_t update_milli_split(int32_t steps,uint32_t now,uint8_t start,uint8_t reverse,uint16_t milli,uint8_t divisor=1) {
    accepted_steps_value = beef_encoder_gate_update_split(&state,steps,now,start,reverse);
    if (!milli) accepted_steps_value = scaled_steps_value = 0;
    const int32_t denominator = 1000L * divisor;
    const int64_t total = (int64_t)fraction + (int64_t)accepted_steps_value * milli;
    const int64_t scaled = total / denominator;
    scaled_steps_value = beef_encoder_clamp_i32(scaled);
    output = static_cast<uint8_t>(output + static_cast<uint8_t>(scaled));
    fraction = static_cast<int32_t>(total % denominator);
    return output;
  }
  int32_t scaled_steps() const { return scaled_steps_value; }
  int32_t accepted_steps() const { return accepted_steps_value; }
  bool reversing() const { return beef_encoder_gate_reversing(&state); }
private:
  uint8_t previous = 0, output = 0;
  beef_encoder_gate_t state = {};
  int32_t fraction = 0, accepted_steps_value = 0, scaled_steps_value = 0;
};
