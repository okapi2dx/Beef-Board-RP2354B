#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
extern "C" {
#include "../src/beef_runtime.h"
}
#include "../at90usb1286/turntable_gate.h"
#include "../at90usb1286/analog_turntable.h"
#include "../at90usb1286/dxoller_delta_accumulator.h"

int main() {
  assert(dxoller_accumulate_delta(0, INT32_MAX) == 32767);
  assert(dxoller_accumulate_delta(32767, INT32_MAX) == 32767);
  assert(dxoller_accumulate_delta(-32767, INT32_MIN) == -32767);
  assert(dxoller_accumulate_delta(32767, INT32_MIN) == -32767);
  assert(dxoller_accumulate_delta(-32767, INT32_MAX) == 32767);
  assert(dxoller_accumulate_delta(123, -23) == 100);
  assert(dxoller_accumulate_delta(123, 70000) == 32767);
  assert(dxoller_accumulate_delta(-123, -70000) == -32767);
  beef_encoder_gate_t gate = {};
  gate.direction = 1;
  gate.pending = INT32_MIN;
  assert(beef_encoder_gate_reversing(&gate));

  gate = {};
  assert(beef_encoder_gate_update_split(&gate, INT32_MIN, 1, 1, 1) ==
         -INT32_MAX);
  gate = {};
  gate.direction = 1;
  gate.pending = -255;
  assert(beef_encoder_gate_update_split(&gate, INT32_MIN, 1, 1, 1) ==
         INT32_MIN);

  TurntableGate scaled;
  scaled.reset(0, 0, 0);
  assert(scaled.update_milli_split(INT32_MAX, 1, 0, 0, 2000) == 254);
  assert(scaled.scaled_steps() == INT32_MAX);
  scaled.reset(0, 0, 0);
  assert(scaled.update_steps(INT32_MAX, 1, 0, 10) == 254);
  assert(scaled.update_steps(1, 2, 0, 10) == 0);

  AnalogTurntable analog;
  analog.reset(200, 0);
  assert(analog.update_steps(INT32_MAX, 1, 0) == 199);
  assert(analog.last_delta() == INT32_MAX);
  assert(analog.update_steps(200, 2, 0) == 143);
  assert(analog.last_delta() == 200);

  uint8_t cfg[139] = {};
  cfg[0] = 45;
  cfg[1] = 1;
  cfg[30] = 6;
  cfg[71] = 0xd0;
  cfg[72] = 0x07; // 2000/1000 sensitivity; large product exceeds int32.
  beef_turntable_t runtime = {};
  beef_turntable_update(&runtime, cfg, 0, 0);
  beef_turntable_update(&runtime, cfg, INT32_MIN, 1);
  assert(runtime.raw == 125 && runtime.output.position == 125);
  assert(runtime.output.direction == 1);
  puts("PASS full-width encoder: signed extremes, fractions, analog wrap, RP reversal");
}
