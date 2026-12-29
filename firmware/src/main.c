#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "pico/stdlib.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "hardware/uart.h"
#include "hardware/timer.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/sync.h"
#include "beef_runtime.h"
#include "beef_lighting.h"
#include "phoenixwan_uart.h"
#include "ws2812.pio.h"
#include "tusb.h"

#include "beef_config_store.h"
#include "beef_protocol.h"
#include "button_debounce.h"
#include "button_chatter.h"
#if BEEF_DX_RP2354B
#include "rp_dxoller/rp_dxoller.h"
#define beef_config_store_data() rp_dx_config()
#endif

#define CFG_DISABLE_LEDS              5u
#define CFG_IIDX_INPUT_MODE          32u
#define CFG_IIDX_BUTTONS_DEBOUNCE    75u
#define CFG_LED_REFRESH              78u
#define CFG_TT_LEDS                  80u
#define CFG_DIGITAL_TT               85u
#define CFG_BUTTON_LED_BRIGHTNESS    88u
#define CFG_BUTTON_LED_INVERT        89u
#define CFG_BUTTON_LED_INDIVIDUAL    90u
#define CFG_BUTTON_LED_FADE_BASE      91u
#define CFG_BUTTON_LED_LEVEL_BASE    102u
#define CFG_BUTTON_LED_INVERT_BASE   113u
#define CFG_BUTTON_LED_FADE_EXT_LO   125u
#define CFG_BUTTON_MAPPING_BASE      127u
#define CFG_BAR_LEDS                 138u

#define INPUT_MODE_JOYSTICK 0u
#define INPUT_MODE_KEYBOARD 1u


#define BUTTON_COUNT BEEF_BUTTON_COUNT
#define B8_REMAP_VALUE 11u
#define B8_LOGICAL_MASK (1u << 13)

typedef unsigned int gpio_pin_t;

typedef struct __attribute__((packed)) {
  uint8_t x;
  uint8_t y;
  uint16_t buttons;
} gamepad_payload_t;

typedef struct __attribute__((packed)) {
  uint16_t buttons;
  uint8_t sensor_ab;
  uint8_t raw_position;
  uint8_t filtered_position;
  uint8_t output_position;
  int8_t direction;
  uint32_t transitions;
  uint16_t last_transition_ms;
  uint8_t led_levels[BUTTON_COUNT];
  uint16_t chatter_edges[7];
  uint16_t raw_buttons;
  uint16_t edge_sequence;
  uint8_t edge_events[BEEF_CHATTER_EVENT_COUNT * 3u];
} diagnostics_t;

_Static_assert(sizeof(diagnostics_t) == BEEF_DIAGNOSTICS_SIZE,
               "diagnostics layout must fit the HID endpoint");

typedef struct __attribute__((packed)) {
  uint16_t edges[7];
  uint16_t detected[7];
} chatter_counts_t;

_Static_assert(sizeof(chatter_counts_t) == BEEF_CHATTER_COUNTS_SIZE,
               "chatter counts must fit the HID endpoint");

static gpio_pin_t const button_inputs[BUTTON_COUNT] = {
  46, 44, 43, 36, 34, 32, 31, 7, 6, 24, 17
};
static gpio_pin_t const button_leds[BUTTON_COUNT] = {
  47, 45, 33, 35, 42, 30, 29, 4, 5, 26, 25
};
static PIO rgb_pio = pio0;
static uint rgb_sm_tt;
static uint rgb_sm_bar;
static repeating_timer_t led_timer;

static uint16_t stable_buttons;
static uint16_t logical_buttons;
static beef_button_debouncer_t button_debouncer;
static beef_button_chatter_t button_chatter;
static uint16_t button_press_debounce_100us[BUTTON_COUNT];
static uint16_t button_release_debounce_100us[BUTTON_COUNT];
static uint16_t reported_buttons;

static volatile uint8_t encoder_prev;
static volatile int32_t encoder_delta;
static volatile uint32_t encoder_transitions;
static volatile uint32_t encoder_last_ms, encoder_interval_ms;
static beef_turntable_t turntable;
static uint16_t pending_tt_buttons;
static beef_lighting_t lighting;
static beef_rgb_t ring_pixels[BEEF_MAX_LEDS], bar_pixels[BEEF_MAX_LEDS];
static uint32_t ring_words[BEEF_MAX_LEDS], bar_words[BEEF_MAX_LEDS];
static int dma_tt, dma_bar;
static uint8_t previous_tt_count, previous_bar_count;
static uint32_t rgb_last_frame, rgb_dma_done_us;
static bool rgb_transmitting, rgb_latching;
static uint32_t uart_tt_previous_raw_ms;
static uint16_t uart_tt_interval_ms;

static diagnostics_t diagnostics;
static chatter_counts_t chatter_counts;
static uint8_t previous_input_mode = 0xffu;

static uint16_t host_led_buttons;
static uint8_t host_tt_rgb[3];
static uint8_t host_center_rgb[3];
static uint32_t host_lighting_ms;
static bool host_lighting_seen;

static volatile uint8_t led_pwm_duty[BUTTON_COUNT];
static volatile uint8_t led_pwm_phase;

static bool led_active[BUTTON_COUNT];
static bool led_fading[BUTTON_COUNT];
static uint32_t led_released_ms[BUTTON_COUNT];

static void gpio_input_pullup(gpio_pin_t pin) {
  gpio_init(pin);
  gpio_set_dir(pin, GPIO_IN);
  gpio_pull_up(pin);
}
static void gpio_output(gpio_pin_t pin) {
  gpio_init(pin);
  gpio_set_dir(pin, GPIO_OUT);
  gpio_put(pin, 0);
}

static uint16_t read_le16(uint8_t const *p) {
  return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint ws2812_sm_init(uint pin) {
  uint sm = pio_claim_unused_sm(rgb_pio, true);
  static int program_offset = -1;
  if (program_offset < 0) program_offset = (int)pio_add_program(rgb_pio, &ws2812_program);
  pio_sm_config c = ws2812_program_get_default_config((uint)program_offset);
  sm_config_set_sideset_pins(&c, pin);
  sm_config_set_out_shift(&c, false, true, 24);
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
  // Integer divider at 150 MHz keeps every bit above the 1.25 us minimum.
  sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / (ws2812_BIT_RATE * ws2812_CYCLES_PER_BIT));
  pio_gpio_init(rgb_pio, pin);
  pio_sm_set_consecutive_pindirs(rgb_pio, sm, pin, 1, true);
  pio_sm_init(rgb_pio, sm, (uint)program_offset, &c);
  pio_sm_set_enabled(rgb_pio, sm, true);
  return sm;
}
static int ws2812_dma_init(uint sm) {
  int channel = dma_claim_unused_channel(true);
  dma_channel_config c = dma_channel_get_default_config(channel);
  channel_config_set_transfer_data_size(&c, DMA_SIZE_32);
  channel_config_set_read_increment(&c, true);
  channel_config_set_write_increment(&c, false);
  channel_config_set_dreq(&c, pio_get_dreq(rgb_pio, sm, true));
  dma_channel_configure(channel, &c, &rgb_pio->txf[sm], NULL, 0, false);
  return channel;
}
static uint32_t rgb_word(beef_rgb_t c) {
  return ((uint32_t)c.g<<24) | ((uint32_t)c.r<<16) | ((uint32_t)c.b<<8);
}
static void update_rgb_leds(uint32_t now) {
  if (rgb_transmitting) {
    if (dma_channel_is_busy(dma_tt) || dma_channel_is_busy(dma_bar)) return;
    rgb_transmitting = false; rgb_latching = true; rgb_dma_done_us = time_us_32();
  }
  // DMA completion precedes the final FIFO/shifter bits. Allow 9 x 24 x 1.28 us
  // plus a WS2813B reset low time of at least 280 us, without blocking input scanning or USB.
  if (rgb_latching && (uint32_t)(time_us_32()-rgb_dma_done_us)<600) return;
  rgb_latching = false;
  const uint8_t *cfg = beef_config_store_data();
  if (!beef_lighting_due(now, rgb_last_frame, cfg[CFG_LED_REFRESH])) return;
  rgb_last_frame = now;
  bool host_active = host_lighting_seen && (uint32_t)(now-host_lighting_ms)<1000;
  beef_lighting_render(&lighting,cfg,host_active,host_tt_rgb,host_center_rgb,ring_pixels,bar_pixels);
#if BEEF_DX_RP2354B
  if(rp_dx_enabled()){
    rp_dx_rgb(now,cfg[CFG_TT_LEDS],cfg[CFG_BAR_LEDS],ring_pixels,bar_pixels);
    if(host_active && (rp_dx_host_flags()&2))for(unsigned i=0;i<cfg[CFG_TT_LEDS];++i)ring_pixels[i]=(beef_rgb_t){(uint16_t)host_tt_rgb[0]*rp_dx_ring_level()/100u,(uint16_t)host_tt_rgb[1]*rp_dx_ring_level()/100u,(uint16_t)host_tt_rgb[2]*rp_dx_ring_level()/100u};
  }
#endif
  // Send black pixels to the old tail when counts shrink.
  uint n=cfg[CFG_TT_LEDS]>previous_tt_count?cfg[CFG_TT_LEDS]:previous_tt_count;
  uint m=cfg[CFG_BAR_LEDS]>previous_bar_count?cfg[CFG_BAR_LEDS]:previous_bar_count;
  for(uint i=0;i<n;++i)ring_words[i]=rgb_word(ring_pixels[i]);
  for(uint i=0;i<m;++i)bar_words[i]=rgb_word(bar_pixels[i]);
  previous_tt_count=cfg[CFG_TT_LEDS]; previous_bar_count=cfg[CFG_BAR_LEDS];
  dma_channel_set_read_addr(dma_tt,ring_words,false);
  dma_channel_set_read_addr(dma_bar,bar_words,false);
  dma_channel_set_trans_count(dma_tt,n,false);
  dma_channel_set_trans_count(dma_bar,m,false);
  dma_start_channel_mask((1u<<dma_tt)|(1u<<dma_bar));
  rgb_transmitting=true;
}
static void encoder_irq(uint gpio, uint32_t events) {
  (void)gpio; (void)events;
  static const int8_t table[16]={0,-1,1,0,1,0,0,-1,-1,0,0,1,0,1,-1,0};
  uint8_t current=(gpio_get(21)?1u:0u)|(gpio_get(20)?2u:0u);
  int8_t direction=table[(encoder_prev<<2)|current]; encoder_prev=current;
  if(direction) {
    encoder_delta+=direction; ++encoder_transitions;
    uint32_t now=to_ms_since_boot(get_absolute_time());
    encoder_interval_ms=now-encoder_last_ms; encoder_last_ms=now;
  }
}

static void input_gpio_irq(uint gpio, uint32_t events) {
  if (gpio == 20u || gpio == 21u) encoder_irq(gpio, events);
}

static bool led_pwm_tick(repeating_timer_t *timer) {
  (void)timer;
  uint8_t phase = (uint8_t)(led_pwm_phase + 1u);
  if (phase >= 100u) phase = 0u;
  led_pwm_phase = phase;
  for (uint32_t i = 0; i < BUTTON_COUNT; ++i)
    gpio_put(button_leds[i], phase < led_pwm_duty[i]);
  return true;
}
static uint16_t sample_raw_buttons(void);
typedef struct { uint16_t bits; uint32_t time_us; } button_sample_t;
static volatile button_sample_t button_queue[BEEF_BUTTON_QUEUE_SLOTS];
static volatile uint8_t button_head, button_tail;
static uint16_t button_last;
static volatile uint32_t dropped_samples;
static repeating_timer_t button_timer;
static bool button_timer_tick(repeating_timer_t *timer) {
  (void)timer;
  uint16_t const bits = sample_raw_buttons();
  if (bits != button_last) {
    uint8_t const next = (button_head + 1u) & (BEEF_BUTTON_QUEUE_SLOTS - 1u);
    if (next == button_tail) {
      button_tail = (button_tail + 1u) & (BEEF_BUTTON_QUEUE_SLOTS - 1u);
      ++dropped_samples;
    }
    button_queue[button_head].bits = bits;
    button_queue[button_head].time_us = time_us_32();
    button_head = next;
    button_last = bits;
  }
  return true;
}
static void controller_hardware_init(void) {
  for (uint32_t i = 0; i < BUTTON_COUNT; ++i) {
    gpio_input_pullup(button_inputs[i]);
    gpio_output(button_leds[i]);
  }
  gpio_input_pullup(21);
  gpio_input_pullup(20);
  gpio_input_pullup(3);
  gpio_input_pullup(2);
  rgb_sm_tt = ws2812_sm_init(1);
  rgb_sm_bar = ws2812_sm_init(0);
  dma_tt=ws2812_dma_init(rgb_sm_tt);
  dma_bar=ws2812_dma_init(rgb_sm_bar);
  uart_init(uart0, 115200);
  // These RP2350 pin pairs expose TX/RX through F11; F2 is CTS/RTS.
  gpio_set_function(18, GPIO_FUNC_UART_AUX);
  gpio_set_function(19, GPIO_FUNC_UART_AUX);
  uart_init(uart1, 115200);
  gpio_set_function(22, GPIO_FUNC_UART_AUX);
  gpio_set_function(23, GPIO_FUNC_UART_AUX);
  phoenixwan_uart_init();
  encoder_prev = (gpio_get(21) ? 1u : 0u) | (gpio_get(20) ? 2u : 0u);
  gpio_set_irq_enabled_with_callback(21, GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL, true, input_gpio_irq);
  gpio_set_irq_enabled(20, GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL, true);
  add_repeating_timer_us(-100, led_pwm_tick, NULL, &led_timer);
}

static uint16_t sample_raw_buttons(void) {
  uint16_t state = 0;
  for (uint32_t i = 0; i < BUTTON_COUNT; ++i) {
    if (gpio_get(button_inputs[i]) == 0) {
      state |= (uint16_t)(1u << i);
    }
  }
  return state;
}

static void refresh_button_debounce(void) {
  uint8_t const *cfg = beef_config_store_data();
  uint32_t const irq = save_and_disable_interrupts();
  uint32_t now = time_us_32();
  bool const sample_due = button_tail != button_head;
  uint16_t raw = button_debouncer.raw;
  if (sample_due) {
    raw = button_queue[button_tail].bits;
    now = button_queue[button_tail].time_us;
    button_tail = (button_tail + 1u) & (BEEF_BUTTON_QUEUE_SLOTS - 1u);
  }
  for (unsigned i = 0; i < BUTTON_COUNT; ++i) {
    uint16_t const press_window = i < 7u ? cfg[48u + i] : (uint16_t)cfg[CFG_IIDX_BUTTONS_DEBOUNCE] * 10u;
    uint16_t const release_window = i < 7u ? cfg[64u + i] : (uint16_t)cfg[CFG_IIDX_BUTTONS_DEBOUNCE] * 10u;
    if (press_window != button_press_debounce_100us[i] ||
        release_window != button_release_debounce_100us[i]) {
      uint16_t const bit = (uint16_t)(1u << i);
      button_press_debounce_100us[i] = press_window;
      button_release_debounce_100us[i] = release_window;
      button_debouncer.press_guard &= (uint16_t)~bit;
      button_debouncer.release_guard &= (uint16_t)~bit;
      button_debouncer.press_window_100us[i] = press_window;
      button_debouncer.release_window_100us[i] = release_window;
      if (button_debouncer.raw & bit) button_debouncer.accepted |= bit;
      else button_debouncer.accepted &= (uint16_t)~bit;
    }
    if (sample_due) {
      bool const pressed = (raw & (1u << i)) != 0;
      beef_record_raw_edge(&button_chatter, i, pressed, now);
      beef_button_debouncer_edge(&button_debouncer, i, pressed, now, press_window, release_window);
    } else {
      beef_button_debouncer_tick_button(&button_debouncer, i, now);
    }
  }
  stable_buttons = button_debouncer.accepted;
  restore_interrupts(irq);
}

static uint16_t remap_buttons(uint16_t physical) {
  uint8_t const *cfg = beef_config_store_data();
  if (cfg[CFG_IIDX_INPUT_MODE] != INPUT_MODE_JOYSTICK) return physical;
  uint16_t mapped = 0;

  for (uint32_t i = 0; i < BUTTON_COUNT; ++i) {
    if ((physical & (1u << i)) == 0u) continue;
    uint8_t logical = cfg[CFG_BUTTON_MAPPING_BASE + i];
    if (logical < BUTTON_COUNT) mapped |= (uint16_t)(1u << logical);
    else if (logical == B8_REMAP_VALUE) mapped |= B8_LOGICAL_MASK;
  }

  return mapped;
}

static void process_turntable(uint32_t now) {
  uint32_t irq=save_and_disable_interrupts();
  int32_t delta=encoder_delta; encoder_delta=0;
  restore_interrupts(irq);
  const uint8_t *cfg=beef_config_store_data();
  if (delta) {
    uint32_t interval = now - uart_tt_previous_raw_ms;
    uart_tt_interval_ms = interval > 65535u ? 65535u : (uint16_t)interval;
    uart_tt_previous_raw_ms = now;
  }
#if BEEF_DX_RP2354B
  if(rp_dx_enabled()){
    rp_dx_scan(delta,now,stable_buttons,encoder_transitions,&turntable.output.position,&turntable.output.direction);
    turntable.raw=turntable.filtered=turntable.output.position;
    if(cfg[CFG_DIGITAL_TT]){if(turntable.output.direction<0)pending_tt_buttons=1u<<11;if(turntable.output.direction>0)pending_tt_buttons=1u<<12;}else pending_tt_buttons=0;
    return;
  }
#endif
  beef_turntable_update(&turntable,cfg,delta,now);
  if(cfg[CFG_DIGITAL_TT]) {
    if(turntable.output.direction<0)pending_tt_buttons=1u<<11;
    if(turntable.output.direction>0)pending_tt_buttons=1u<<12;
  } else pending_tt_buttons=0;
}

static uint16_t controller_buttons(void) {
  uint16_t result = remap_buttons(stable_buttons);
  uint8_t const *cfg = beef_config_store_data();

  if (cfg[CFG_DIGITAL_TT]) {
    if (turntable.output.direction < 0) result |= (uint16_t)(1u << 11);
    if (turntable.output.direction > 0) result |= (uint16_t)(1u << 12);
  }

  return result;
}

static void update_button_leds(uint32_t now) {
  uint8_t const *cfg = beef_config_store_data();
  bool individual = cfg[CFG_BUTTON_LED_INDIVIDUAL] != 0u;
  uint16_t global_fade = read_le16(&cfg[CFG_BUTTON_LED_FADE_EXT_LO]);
  bool host_active = host_lighting_seen &&
      (uint32_t)(now - host_lighting_ms) < 1000u;
#if BEEF_DX_RP2354B
  if(rp_dx_enabled() && !(rp_dx_host_flags()&1))host_active=false;
#endif
  uint16_t led_source = host_active ? host_led_buttons : stable_buttons;

  for (uint32_t i = 0; i < BUTTON_COUNT; ++i) {
    bool on = (led_source & (1u << i)) != 0;

    bool inverted = cfg[CFG_BUTTON_LED_INVERT] != 0u;
    if (individual) {
      inverted ^= cfg[CFG_BUTTON_LED_INVERT_BASE + i] != 0u;
    }
    on ^= inverted;

    uint8_t brightness = individual
        ? cfg[CFG_BUTTON_LED_LEVEL_BASE + i]
        : cfg[CFG_BUTTON_LED_BRIGHTNESS];
    if (brightness > 100u) brightness = 100u;

    uint16_t fade = individual
        ? cfg[CFG_BUTTON_LED_FADE_BASE + i]
        : global_fade;

    uint8_t duty = 0u;

    if (cfg[CFG_DISABLE_LEDS] || brightness == 0u) {
      led_active[i] = false;
      led_fading[i] = false;
      duty = 0u;
    } else if (on) {
      led_active[i] = true;
      led_fading[i] = false;
      duty = brightness;
    } else {
      if (led_active[i]) {
        led_active[i] = false;
        led_fading[i] = true;
        led_released_ms[i] = now;
      }

      uint32_t elapsed = now - led_released_ms[i];
      if (!led_fading[i] || fade == 0u || elapsed >= fade) {
        led_fading[i] = false;
        duty = 0u;
      } else {
        duty = (uint8_t)(((uint32_t)brightness * (fade - elapsed)) / fade);
      }
    }

    led_pwm_duty[i] = duty;
  }
}

static void update_diagnostics(void) {
  diagnostics.buttons = stable_buttons; // Physical bits; Configurator applies mapping once.
  if (beef_config_store_data()[CFG_DIGITAL_TT]) {
    if (turntable.output.direction < 0) diagnostics.buttons |= 1u << 11;
    if (turntable.output.direction > 0) diagnostics.buttons |= 1u << 12;
  }
  diagnostics.sensor_ab =
      (gpio_get(21) ? 1u : 0u) |
      (gpio_get(20) ? 2u : 0u);
  diagnostics.raw_position = turntable.raw;
  diagnostics.filtered_position = turntable.filtered;
  diagnostics.output_position = turntable.output.position;
  diagnostics.direction = turntable.output.direction;
  diagnostics.transitions = encoder_transitions;
  diagnostics.last_transition_ms = encoder_interval_ms > 65535 ? 65535 : (uint16_t)encoder_interval_ms;

  for (uint32_t i = 0; i < BUTTON_COUNT; ++i) {
    diagnostics.led_levels[i] = led_pwm_duty[i];
  }
  uint32_t const irq = save_and_disable_interrupts();
  uint16_t raw_buttons;
  diagnostics.edge_sequence = beef_button_chatter_report(
      &button_chatter, beef_protocol_sent_edge_sequence(), &raw_buttons,
      diagnostics.edge_events);
  uint32_t const loss_count = dropped_samples;
  // Use the reserved diagnostic words for a version marker and 32-bit loss count.
  diagnostics.chatter_edges[3] = 0x4242u;
  diagnostics.chatter_edges[4] = 0x0102u;
  diagnostics.chatter_edges[5] = (uint16_t)loss_count;
  diagnostics.chatter_edges[6] = (uint16_t)(loss_count >> 16);
  diagnostics.raw_buttons = raw_buttons | (uint16_t)((loss_count & 31u) << 11);
  restore_interrupts(irq);

  beef_protocol_set_diagnostics((uint8_t const *)&diagnostics);
  beef_protocol_set_chatter_counts((uint8_t const *)&chatter_counts);
}

static bool send_controller_report(void) {
  if (!tud_mounted()) return false;
#if BEEF_DX_RP2354B
  if(rp_dx_enabled())return rp_dx_reports(stable_buttons,to_ms_since_boot(get_absolute_time()));
#endif

  uint8_t const *cfg = beef_config_store_data();
  uint8_t mode = cfg[CFG_IIDX_INPUT_MODE];

  if (mode != previous_input_mode) {
    bool released = true;

    if (previous_input_mode == INPUT_MODE_KEYBOARD) {
      if (!tud_hid_n_ready(BEEF_HID_INSTANCE_KEYBOARD)) {
        released = false;
      } else {
        uint8_t released_keys[13] = {0};
        released = tud_hid_n_report(BEEF_HID_INSTANCE_KEYBOARD, 0,
                                    released_keys, sizeof(released_keys));
      }
    } else if (previous_input_mode == INPUT_MODE_JOYSTICK) {
      if (!tud_hid_n_ready(BEEF_HID_INSTANCE_GAMEPAD)) {
        released = false;
      } else {
        gamepad_payload_t released_gamepad = {.x = 127, .y = 127, .buttons = 0};
        released = tud_hid_n_report(BEEF_HID_INSTANCE_GAMEPAD, 0,
                                    &released_gamepad, sizeof(released_gamepad));
      }
    }

    if (!released) return false;
    previous_input_mode = mode;
  }

  if (mode == INPUT_MODE_KEYBOARD) {
    uint8_t keys[13];
    beef_keyboard_report(cfg, logical_buttons | pending_tt_buttons, keys);

    if (tud_hid_n_ready(BEEF_HID_INSTANCE_KEYBOARD)) {
      if (tud_hid_n_report(BEEF_HID_INSTANCE_KEYBOARD, 0, keys, sizeof(keys))) {
        pending_tt_buttons=0;
        reported_buttons=stable_buttons;
        return true;
      }
    }
  } else {
    uint16_t lower = logical_buttons & 0x007fu;
    uint16_t gamepad_logical = logical_buttons & (uint16_t)~B8_LOGICAL_MASK;
    uint16_t upper = (gamepad_logical | pending_tt_buttons) >> 7;
    uint16_t iidx_buttons = lower | (uint16_t)(upper << 8);
    if (logical_buttons & B8_LOGICAL_MASK) iidx_buttons |= 1u << 7;

    gamepad_payload_t report = {
      .x = cfg[CFG_DIGITAL_TT] ? 127u : turntable.output.position,
      .y = 127u,
      .buttons = iidx_buttons
    };
    if (tud_hid_n_ready(BEEF_HID_INSTANCE_GAMEPAD)) {
      if (tud_hid_n_report(BEEF_HID_INSTANCE_GAMEPAD, 0, &report, sizeof(report))) {
        pending_tt_buttons=0;
        reported_buttons=stable_buttons;
        return true;
      }
    }
  }
  return false;
}

uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id,
                               hid_report_type_t report_type,
                               uint8_t *buffer, uint16_t reqlen) {
#if BEEF_DX_RP2354B
  uint16_t n=rp_dx_get(instance,report_id,report_type,buffer,reqlen);
  if(n || rp_dx_enabled())return n;
#endif
  if (instance != BEEF_HID_INSTANCE_CONFIG ||
      report_type != HID_REPORT_TYPE_FEATURE) {
    return 0;
  }
  return beef_protocol_get_report(report_id, buffer, reqlen);
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id,
                           hid_report_type_t report_type,
                           uint8_t const *buffer, uint16_t bufsize) {
#if BEEF_DX_RP2354B
  if(rp_dx_set(instance,report_id,report_type,buffer,bufsize))return;
#endif
  if (instance == BEEF_HID_INSTANCE_GAMEPAD &&
      report_type == HID_REPORT_TYPE_OUTPUT &&
      bufsize >= 8u) {
    (void)report_id;
    host_led_buttons = (uint16_t)buffer[0] | ((uint16_t)buffer[1] << 8);
    memcpy(host_tt_rgb, buffer + 2, sizeof(host_tt_rgb));
    memcpy(host_center_rgb, buffer + 5, sizeof(host_center_rgb));
    host_lighting_ms = to_ms_since_boot(get_absolute_time());
    host_lighting_seen = true;
    return;
  }

  if (instance == BEEF_HID_INSTANCE_CONFIG &&
      report_type == HID_REPORT_TYPE_FEATURE) {
    beef_protocol_set_report(report_id, buffer, bufsize);
  }
}

int main(void) {
  controller_hardware_init();
  beef_protocol_init();
#if BEEF_DX_RP2354B
  rp_dx_init(sample_raw_buttons());
#endif

  uint32_t const setup_irq = save_and_disable_interrupts();
  stable_buttons = sample_raw_buttons();
  beef_button_debouncer_init(&button_debouncer, stable_buttons);
  button_last = stable_buttons;
  if (!add_repeating_timer_us(-100, button_timer_tick, NULL, &button_timer)) {
    panic("button timer unavailable");
  }
  beef_button_chatter_init(&button_chatter, stable_buttons);
  uint8_t const *cfg = beef_config_store_data();
  for (unsigned i = 0; i < BUTTON_COUNT; ++i) {
    button_press_debounce_100us[i] = i < 7u ? cfg[48u + i] : (uint16_t)cfg[CFG_IIDX_BUTTONS_DEBOUNCE] * 10u;
    button_release_debounce_100us[i] = i < 7u ? cfg[64u + i] : (uint16_t)cfg[CFG_IIDX_BUTTONS_DEBOUNCE] * 10u;
  }
  reported_buttons = stable_buttons;
  stable_buttons = button_debouncer.accepted;
  reported_buttons = stable_buttons;
  restore_interrupts(setup_irq);
  logical_buttons = remap_buttons(stable_buttons);

  tusb_rhport_init_t dev_init = {.role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_AUTO};
  tusb_init(0, &dev_init);

  uint32_t last_scan_ms = to_ms_since_boot(get_absolute_time());

  while (1) {
    tud_task();
    refresh_button_debounce();
    if (stable_buttons != reported_buttons) {
      logical_buttons = controller_buttons();
      (void)send_controller_report();
    }
#if BEEF_DX_RP2354B
    rp_dx_task(to_ms_since_boot(get_absolute_time()));
    if(!rp_dx_enabled())
#endif
    beef_protocol_task();

    uint32_t now = to_ms_since_boot(get_absolute_time());
    // The existing lighting state includes encoder delay, reversal and the
    // motion timeout. Feed those same motion decisions to the UART ring.
    int8_t uart_direction = lighting.target_velocity > 0.0f ? -1 :
                            lighting.target_velocity < 0.0f ? 1 : 0;
    uint32_t uart_motion_age = lighting.motion_seen ?
        now - lighting.last_motion : UINT32_MAX;
    phoenixwan_uart_task(now, beef_config_store_data(), uart_direction,
                         uart_motion_age, uart_tt_interval_ms,
#if BEEF_DX_RP2354B
                         !rp_dx_enabled() &&
#endif
                         beef_config_store_legacy_phoenixwan_enabled());
    if (now != last_scan_ms) {
      last_scan_ms = now;

      refresh_button_debounce();
      process_turntable(now);
      logical_buttons = controller_buttons();
      update_button_leds(now);
      beef_lighting_update(&lighting,beef_config_store_data(),now,turntable.output.position,turntable.output.direction,stable_buttons);
      update_rgb_leds(now);
      update_diagnostics();
      send_controller_report();
    }

  }
}
