#pragma once
#include <stdint.h>

// Preserve mouse/wheel movement without overflowing signed 32-bit arithmetic.
// The pending HID delta is intentionally bounded to the symmetric int16 range.
static inline int16_t dxoller_accumulate_delta(int16_t pending, int32_t delta) {
  if (delta > INT32_C(32767) - pending) return 32767;
  if (delta < -INT32_C(32767) - pending) return -32767;
  return static_cast<int16_t>(static_cast<int32_t>(pending) + delta);
}
