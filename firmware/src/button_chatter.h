#pragma once

#include <stdint.h>

// Diagnostic only: group physical edges for up to the configurable 16 ms
// range. The event bit records an opposite-edge bounce candidate so automatic
// tuning can still work from a 0.0 ms setting. close_edges only counts a
// candidate that the currently configured debounce window would suppress.
// This never changes controller input state.
#define BEEF_CHATTER_BUTTONS 11u
#define BEEF_CHATTER_EVENT_COUNT 6u
#define BEEF_CHATTER_HISTORY_COUNT 128u
// One slot is reserved to distinguish an empty input queue from a full one.
#define BEEF_BUTTON_QUEUE_SLOTS 64u
#define BEEF_CHATTER_OBSERVATION_US 16000u

typedef struct {
  uint16_t raw;
  uint16_t seen;
  uint16_t release_phase;
  uint32_t phase_start_us[BEEF_CHATTER_BUTTONS];
  uint32_t last_edge_us[BEEF_CHATTER_BUTTONS];
  uint16_t edge_count[7];
  uint16_t close_edges[BEEF_CHATTER_BUTTONS];
  uint16_t event_sequence;
  // Each ring entry is [button/state, elapsed 100us low, elapsed high].
  // Low 14 bits: interval (10000 means >999.9 ms). Bit 14 marks a
  // firmware decision; bit 15 is that decision. No report size change.
  uint8_t events[BEEF_CHATTER_HISTORY_COUNT * 3u];
  uint8_t history_count;
} beef_button_chatter_t;

static inline void beef_button_chatter_init(beef_button_chatter_t *state,
                                            uint16_t raw) {
  state->raw = raw;
  state->seen = 0;
  state->release_phase = 0;
  for (unsigned i = 0; i < BEEF_CHATTER_BUTTONS; ++i) {
    state->phase_start_us[i] = 0;
    state->last_edge_us[i] = 0;
    state->close_edges[i] = 0;
  }
  for (unsigned i = 0; i < 7u; ++i) state->edge_count[i] = 0;
  state->event_sequence = 0;
  state->history_count = 0;
}

static inline void beef_button_chatter_edge(beef_button_chatter_t *state,
                                            unsigned button, int pressed,
                                            uint32_t now_us,
                                            uint16_t press_threshold_100us,
                                            uint16_t release_threshold_100us) {
  uint16_t const bit = (uint16_t)(1u << button);
  if (((state->raw & bit) != 0) == (pressed != 0)) return;
  ++state->event_sequence;
  if (button < 7u) ++state->edge_count[button];
  uint32_t const elapsed_us = now_us - state->last_edge_us[button];
  int release_phase = (state->release_phase & bit) != 0;
  int const same_phase = (state->seen & bit) &&
      (uint32_t)(now_us - state->phase_start_us[button]) < BEEF_CHATTER_OBSERVATION_US;
  if (!same_phase) {
    release_phase = !pressed;
    state->phase_start_us[button] = now_us;
    if (release_phase) state->release_phase |= bit;
    else state->release_phase &= (uint16_t)~bit;
  }
  int const candidate = same_phase && (release_phase ? pressed : !pressed);
  uint16_t const threshold_100us =
      release_phase ? release_threshold_100us : press_threshold_100us;
  int const detected = candidate && threshold_100us &&
      (uint32_t)(now_us - state->phase_start_us[button]) <
          (uint32_t)threshold_100us * 100u;
  if (detected) ++state->close_edges[button];
  unsigned const slot = (state->event_sequence % BEEF_CHATTER_HISTORY_COUNT) * 3u;
  if (state->history_count < BEEF_CHATTER_HISTORY_COUNT) ++state->history_count;
  uint32_t const units = elapsed_us / 100u;
  uint16_t const interval = units > 9999u ? 10000u : (uint16_t)units;
  state->events[slot] = (uint8_t)((pressed ? 0x80u : 0u) |
                                  (candidate ? 0x40u : 0u) |
                                  (release_phase ? 0x20u : 0u) |
                                  (!same_phase ? 0x10u : 0u) | button);
  uint16_t const event_interval = interval | 0x4000u | (detected ? 0x8000u : 0u);
  state->events[slot + 1u] = (uint8_t)event_interval;
  state->events[slot + 2u] = (uint8_t)(event_interval >> 8);
  state->seen |= bit;
  state->last_edge_us[button] = now_us;
  if (pressed) state->raw |= bit;
  else state->raw &= (uint16_t)~bit;
}

static inline void beef_button_chatter_sample(beef_button_chatter_t *state,
                                              uint16_t raw, uint32_t now_us,
                                              const uint16_t *press_threshold_100us,
                                              const uint16_t *release_threshold_100us) {
  uint16_t changed = (uint16_t)(state->raw ^ raw);
  for (unsigned i = 0; i < BEEF_CHATTER_BUTTONS; ++i)
    if (changed & (1u << i))
      beef_button_chatter_edge(state, i, raw & (1u << i), now_us,
          press_threshold_100us[i], release_threshold_100us[i]);
}


// Interval flag 10 denotes a raw edge. The host reconstructs the diagnostic phase.
static inline void beef_record_raw_edge(beef_button_chatter_t *state,
                                       unsigned button, int pressed, uint32_t now_us) {
  uint16_t const bit = (uint16_t)(1u << button);
  if (((state->raw & bit) != 0) == (pressed != 0)) return;
  uint32_t const elapsed_us = now_us - state->last_edge_us[button];
  // Preserve exact intervals throughout the 16 ms diagnostic phase.
  int const precise = elapsed_us < BEEF_CHATTER_OBSERVATION_US;
  uint32_t const units = precise ? elapsed_us : elapsed_us / 100u;
  // The 10000 sentinel is for coarse 100 us ticks only. All precise values fit in 14 bits.
  uint16_t const interval = (!precise && units > 9999u ? 10000u : (uint16_t)units) | 0x8000u;
  ++state->event_sequence;
  unsigned const slot = (state->event_sequence % BEEF_CHATTER_HISTORY_COUNT) * 3u;
  if (state->history_count < BEEF_CHATTER_HISTORY_COUNT) ++state->history_count;
  state->events[slot] = (uint8_t)((pressed ? 0x80u : 0u) | (precise ? 0x10u : 0u) | button);
  state->events[slot + 1u] = (uint8_t)interval;
  state->events[slot + 2u] = (uint8_t)(interval >> 8);
  state->last_edge_us[button] = now_us;
  state->raw ^= bit;
}

// Fit buffered edges into the existing six-entry USB report. Keep each report's
// raw button state at the last edge it carries, even while draining a burst.
static inline uint16_t beef_button_chatter_report(const beef_button_chatter_t *state,
                                                  uint16_t sent, uint16_t *raw,
                                                  uint8_t *events) {
  unsigned pending = (uint16_t)(state->event_sequence - sent);
  unsigned skipped = pending > state->history_count ? pending - state->history_count : 0;
  uint16_t start = (uint16_t)(sent + skipped);
  pending -= skipped;
  unsigned count = pending > BEEF_CHATTER_EVENT_COUNT ? BEEF_CHATTER_EVENT_COUNT : pending;
  // With six wire slots, a packet crossing sequence wrap may alias older slots.
  if (start != UINT16_MAX && count > UINT16_MAX - (unsigned)start)
    count = UINT16_MAX - (unsigned)start;
  uint16_t end = (uint16_t)(start + count);
  unsigned newer = pending - count;
  *raw = state->raw;
  for (unsigned i = 0; i < newer; ++i) {
    uint16_t sequence = (uint16_t)(state->event_sequence - i);
    uint8_t code = state->events[(sequence % BEEF_CHATTER_HISTORY_COUNT) * 3u];
    *raw ^= (uint16_t)(1u << (code & 0x0fu));
  }

  unsigned available = state->history_count - newer;
  unsigned entries = available > BEEF_CHATTER_EVENT_COUNT ? BEEF_CHATTER_EVENT_COUNT : available;
  for (unsigned i = entries; i > 0; --i) {
    uint16_t sequence = (uint16_t)(end - (i - 1u));
    unsigned source = (sequence % BEEF_CHATTER_HISTORY_COUNT) * 3u;
    unsigned dest = (sequence % BEEF_CHATTER_EVENT_COUNT) * 3u;
    for (unsigned j = 0; j < 3; ++j) events[dest + j] = state->events[source + j];
  }
  return end;
}
