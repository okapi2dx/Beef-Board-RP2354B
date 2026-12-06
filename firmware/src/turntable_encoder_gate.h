#pragma once
#include <stdint.h>
#include <stdbool.h>

// Gate signed valid quadrature transitions before sensitivity. Retain direction across
// small encoder reversals and uneven event spacing. A one-second pause
// starts a new gesture. Pending distance is net displacement, not path length.
typedef struct {
  int8_t direction;
  int32_t pending;
  uint32_t last_motion;
} beef_encoder_gate_t;

static inline int32_t beef_encoder_clamp_i32(int64_t value) {
  return value > INT32_MAX ? INT32_MAX : value < INT32_MIN ? INT32_MIN : (int32_t)value;
}

static inline bool beef_encoder_gate_reversing(const beef_encoder_gate_t *s) {
  return (s->direction > 0 && s->pending < 0) ||
         (s->direction < 0 && s->pending > 0);
}

static inline int32_t beef_encoder_gate_update_split(beef_encoder_gate_t *s,
                                            int32_t delta, uint32_t now,
                                            uint8_t start_counts, uint8_t reverse_counts) {
  if (!delta) return 0;
  if ((uint32_t)(now - s->last_motion) > 1000u) {
    s->direction = 0; s->pending = 0;
  }
  s->last_motion = now;
  const uint8_t counts = s->direction ? reverse_counts : start_counts;
  if (!counts) {
    s->direction = delta > 0 ? 1 : -1; s->pending = 0;
    return delta;
  }
  const int64_t threshold = (uint32_t)counts + 1u;
  // A large ISR batch must not overflow a signed 32-bit pending count.
  const int64_t pending = (int64_t)s->pending + delta;
  if ((s->direction > 0 && pending > 0) ||
      (s->direction < 0 && pending < 0)) {
    const int32_t accepted = beef_encoder_clamp_i32(pending);
    s->pending = 0;
    return accepted;
  }
  const int64_t distance = pending < 0 ? -pending : pending;
  if (distance < threshold) { s->pending = (int32_t)pending; return 0; }
  s->direction = pending > 0 ? 1 : -1;
  // Discard the blocked distance; only movement beyond the boundary passes.
  const int32_t accepted = beef_encoder_clamp_i32((int64_t)s->direction * (distance - threshold + 1));
  s->pending = 0;
  return accepted;
}

// Preserve the existing single-setting behavior for all current callers.
static inline int32_t beef_encoder_gate_update(beef_encoder_gate_t *s,
                                            int32_t delta, uint32_t now,
                                            uint8_t counts) {
  return beef_encoder_gate_update_split(s,delta,now,counts,counts);
}
