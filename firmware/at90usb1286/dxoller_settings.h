#pragma once
#include "../src/dxoller/protocol.h"
dx_result dxoller_settings_exchange(dx_session *session,const uint8_t request[64],uint8_t response[64]);

void dxoller_scratch_counts(uint8_t *start,uint8_t *reverse);

uint8_t dxoller_ring_percent();
bool dxoller_rgb_changed();

bool dxoller_rgb_render(uint8_t pixel,uint8_t count,uint32_t now,int8_t motion,uint8_t out[3]);

uint8_t dxoller_resolution();

struct config;
void dxoller_input_config(config *effective);
uint16_t dxoller_effective_word(uint8_t index,uint16_t global);

bool dxoller_local_word(uint8_t index);

void dxoller_lighting_activity(uint32_t now,uint16_t buttons,uint32_t transitions);
bool dxoller_ring_enabled();
bool dxoller_buttons_enabled();

void dxoller_hid_options(uint8_t out[4]);

void dxoller_keyboard_options(uint8_t out[3]);

uint8_t dxoller_run_mode();

void dxoller_lr2_options(uint8_t out[4]);

void dxoller_beatoraja_options(uint8_t out[5]);
void dxoller_fn_keys(uint8_t out[2]);

void dxoller_bar_render(uint8_t pixel,uint8_t count,uint32_t now,uint16_t buttons,uint8_t out[3]);

bool dxoller_start_swap();

bool dxoller_digital_tt();

void dxoller_preview_step(int32_t counts);

void dxoller_bar_press(uint32_t now);
#if BEEF_DX_RP2354B
void dxoller_settings_reload();
#endif
