#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "protocol.h"
#include "settings_map.h"
#include "rgb_render.h"
enum class InputMode:uint8_t {Joystick,Keyboard};
struct HSV {uint8_t h,s,v;};
struct config {
 uint16_t button_led_fade_ms_extended;
  HSV tt_static_hsv,tt_breathing_hsv;
  struct {uint8_t button_debounce[7];uint8_t key_codes[13];} iidx_keys;
  struct {uint8_t button_release_debounce[7];uint8_t padding[4];} sdvx_keys;
  uint8_t digital_tt,tt_delay_ms;
  uint8_t tt_deadzone=2;
  uint8_t tt_sustain_ms,button_led_brightness,reverse_tt,unrelated;
  InputMode iidx_input_mode;
};
static config current_config;
static unsigned saves;
static bool reject_save;
static void config_save(const config &next) {if(!reject_save){current_config=next;++saves;}}

static uint16_t button_state;

static struct {uint8_t raw_position,output_position;int8_t direction;} diagnostics;

uint16_t dxoller_effective_word(uint8_t,uint16_t);

bool dxoller_local_word(uint8_t index);

bool dxoller_ring_enabled();

uint8_t dxoller_run_mode();
