#pragma once
#include <stdint.h>
#if DXOLLER_COMPAT
bool usb_mode_saved();
bool usb_mode_control();
void usb_mode_task(uint32_t now);
#endif
