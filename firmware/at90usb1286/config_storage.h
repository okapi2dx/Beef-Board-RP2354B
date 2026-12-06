#pragma once
#include <stdint.h>
#if DXOLLER_COMPAT
extern bool dxoller_mode;
// Boot-latched personality selects every base-setting read/write, including
// migrations, hardware shortcuts and factory reset. Never import the other bank.
#define CONFIG_BASE_ADDR ((uint8_t*)(uintptr_t)(dxoller_mode ? 1538u : 2u))
#else
#define CONFIG_BASE_ADDR ((uint8_t*)2)
#endif
