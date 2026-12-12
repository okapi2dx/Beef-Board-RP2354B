#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "button_chatter.h"

static uint8_t last_code(const beef_button_chatter_t *state) {
  return state->events[(state->event_sequence % BEEF_CHATTER_HISTORY_COUNT) * 3u];
}

int main(void) {
  beef_button_chatter_t state;
  beef_button_chatter_init(&state, 0);
  beef_button_chatter_edge(&state, 0, 1, 1000, 0, 0);
  assert(state.close_edges[0] == 0 && state.edge_count[0] == 1);
  assert((last_code(&state) & 0x10u) == 0x10u);
  beef_button_chatter_edge(&state, 0, 0, 1400, 0, 0);
  assert(state.close_edges[0] == 0 && (last_code(&state) & 0x60u) == 0x40u);
  assert((last_code(&state) & 0x10u) == 0u);
  beef_button_chatter_edge(&state, 0, 1, 1900, 0, 0);
  assert(state.close_edges[0] == 0 && (last_code(&state) & 0x60u) == 0u);

  beef_button_chatter_init(&state, 0);
  beef_button_chatter_edge(&state, 0, 1, 1000, 5, 5);
  beef_button_chatter_edge(&state, 0, 0, 1400, 5, 5);
  assert(state.close_edges[0] == 1); // 0.4 ms is suppressed by a 0.5 ms window.
  beef_button_chatter_init(&state, 0);
  beef_button_chatter_edge(&state, 0, 1, 1000, 4, 4);
  beef_button_chatter_edge(&state, 0, 0, 1400, 4, 4);
  assert(state.close_edges[0] == 0); // The exact guard boundary is not suppressed.

  beef_button_chatter_init(&state, 0);
  beef_button_chatter_edge(&state, 0, 1, 1000, 5, 5);
  beef_button_chatter_edge(&state, 0, 0, 20000, 0, 0);
  assert(state.close_edges[0] == 0 && (last_code(&state) & 0x60u) == 0x20u);
  assert((last_code(&state) & 0x10u) == 0x10u);
  beef_button_chatter_edge(&state, 0, 1, 20400, 0, 5);
  assert(state.close_edges[0] == 1 && (last_code(&state) & 0x60u) == 0x60u);
  beef_button_chatter_edge(&state, 0, 0, 20900, 0, 0);
  assert(state.close_edges[0] == 1 && (last_code(&state) & 0x60u) == 0x20u);
  beef_button_chatter_edge(&state, 0, 1, 21200, 0, 0);
  assert(state.close_edges[0] == 1); // Candidate remains observable even when setting is zero.

  beef_button_chatter_init(&state, 0);
  beef_button_chatter_edge(&state, 0, 1, UINT32_MAX - 200u, 0, 0);
  beef_button_chatter_edge(&state, 0, 0, 100u, 0, 0);
  assert((last_code(&state) & 0x40u) != 0); // Candidate observation survives clock wrap.
  beef_button_chatter_init(&state, 0);
  beef_button_chatter_edge(&state, 0, 1, 1000, 0, 0);
  beef_button_chatter_edge(&state, 0, 0, 17000, 0, 0);
  assert(state.close_edges[0] == 0); // Exactly 16 ms starts release.
  beef_button_chatter_init(&state, 0);
  beef_button_chatter_edge(&state, 0, 1, 1000, 8, 8);
  beef_button_chatter_edge(&state, 0, 0, 1299, 8, 8);
  beef_button_chatter_edge(&state, 0, 1, 1598, 8, 8);
  beef_button_chatter_edge(&state, 0, 0, 1897, 8, 8);
  // Rounded intervals sum to 0.6 ms, but real phase time is 0.897 ms.
  // Carry the firmware decision so the app cannot call this suppressed.
  unsigned slot = (state.event_sequence % BEEF_CHATTER_HISTORY_COUNT) * 3u;
  uint16_t word = state.events[slot + 1u] | ((uint16_t)state.events[slot + 2u] << 8);
  assert(state.close_edges[0] == 1);
  assert((word & 0xc000u) == 0x4000u && (word & 0x3fffu) == 2u);
  beef_button_chatter_t burst;
  beef_button_chatter_init(&burst, 0);
  for (unsigned i = 1; i <= 19; ++i)
    beef_button_chatter_edge(&burst, 0, i & 1u, i * 100u, 20, 20);
  uint8_t wire[BEEF_CHATTER_EVENT_COUNT * 3u] = {0};
  uint16_t raw;
  uint16_t sent = 0;
  for (unsigned batch = 1; batch <= 3; ++batch) {
    sent = beef_button_chatter_report(&burst, sent, &raw, wire);
    assert(sent == batch * 6u && raw == 0);
    for (uint16_t seq = sent - 5u; seq <= sent; ++seq)
      assert((wire[(seq % 6u) * 3u] & 0x80u) == ((seq & 1u) ? 0x80u : 0));
  }
  assert(beef_button_chatter_report(&burst, sent, &raw, wire) == 19 && raw == 1);
  beef_button_chatter_init(&burst, 0);
  burst.event_sequence = UINT16_MAX - 2u;
  for (unsigned i = 1; i <= 8; ++i)
    beef_button_chatter_edge(&burst, 0, i & 1u, i * 100u, 20, 20);
  sent = beef_button_chatter_report(&burst, UINT16_MAX - 2u, &raw, wire);
  assert(sent == UINT16_MAX && raw == 0);
  assert(beef_button_chatter_report(&burst, sent, &raw, wire) == 5 && raw == 0);

  beef_button_chatter_init(&burst, 0);
  for (unsigned i = 1; i <= BEEF_CHATTER_HISTORY_COUNT + 16u; ++i)
    beef_button_chatter_edge(&burst, 0, i & 1u, i * 100u, 20, 20);
  assert(beef_button_chatter_report(&burst, 0, &raw, wire) == 22 && raw == 0);
  beef_button_chatter_init(&burst, 0);
  beef_record_raw_edge(&burst, 0, 1, 30000u);
  beef_record_raw_edge(&burst, 0, 0, 30590u);
  beef_record_raw_edge(&burst, 0, 1, 31080u);
  assert(beef_button_chatter_report(&burst, 0, &raw, wire) == 3 && raw == 1);
  assert(wire[3] == 0x80u && (wire[4] | (wire[5] << 8)) == (0x8000u | 300u));
  assert(wire[6] == 0x10u && (wire[7] | (wire[8] << 8)) == (0x8000u | 590u));
  assert(wire[9] == 0x90u && (wire[10] | (wire[11] << 8)) == (0x8000u | 490u));
  // Preserve the entire precise window, including 10.001 through 15.999 ms.
  const uint32_t us[] = {9999u, 10000u, 10001u, 12500u, 15999u, 16000u, 999900u, 1000000u, 2000000u};
  for (unsigned i = 0; i < sizeof(us) / sizeof(us[0]); ++i) {
    beef_button_chatter_init(&burst, 0);
    beef_record_raw_edge(&burst, 0, 1, 30000u);
    beef_record_raw_edge(&burst, 0, 0, 30000u + us[i]);
    assert(beef_button_chatter_report(&burst, 0, &raw, wire) == 2 && raw == 0);
    const uint32_t expected = us[i] < 16000u ? us[i] : (us[i] >= 1000000u ? 10000u : us[i] / 100u);
    assert(wire[6] == (us[i] < 16000u ? 0x10u : 0u));
    assert((wire[7] | ((uint32_t)wire[8] << 8)) == (0x8000u | expected));
  }
  puts("PASS button chatter: candidates, active thresholds, phase attribution, zero setting, wrap");
  return 0;
}
