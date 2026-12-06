#pragma once
#include <stdint.h>
#include <string.h>
enum class InputMode:uint8_t {Joystick,Keyboard};
struct HSV {uint8_t h,s,v;};
struct config {
 uint16_t button_led_fade_ms_extended;
 HSV tt_static_hsv,tt_breathing_hsv;
 struct {uint8_t button_debounce[7],key_codes[13];} iidx_keys;
 struct {uint8_t button_release_debounce[7],padding[4];} sdvx_keys;
 uint8_t tt_sustain_ms,button_led_brightness,reverse_tt,tt_deadzone,digital_tt;
 InputMode iidx_input_mode;
};
extern config current_config;
extern uint16_t button_state;
extern struct DxRpDiagnostics {uint8_t output_position;int8_t direction;} diagnostics;
void config_save(const config &next);
uint8_t rp_dx_scratch_read(uint16_t i);
void rp_dx_scratch_write(uint16_t i,uint8_t value);
