# DXOLLER compatibility core

Production integrations: AT90USB1286 P24 (LUFA) and RP2354B DXOLLER R1 (TinyUSB).
Both keep the normal Beefboard personality and settings independent from DXOLLER.
The host identity targets DXOLLER V4.9 PHOENIXWAN+ LMT Classic.

- `protocol.c`: 64-byte framing, checksums, session AES, handshake and model read.
- `settings_map.h`, `rgb_render.h`, `reverse_gap.h`, `fn_tap.h`: shared settings and controller helpers.
- `../../at90usb1286/dxoller_settings.cpp`: shared PC settings adapter. `BEEF_DX_RP2354B` selects the RP platform bridge; the AVR binary remains unchanged.
- `../rp_dxoller/`: RP flash journal, USB queues, mode selection, input and WS2812 bridge.
- `../../at90usb1286/dxoller_usb.cpp`: AVR USB queue and reconnect adapter.

PC modes: EAC/HID, LR2, beatoraja and keyboard/mouse. Buttons, scratch, ring/bar WS2812 settings and native 0x1B defaults are handled. Damper and audio-reactive features are excluded. The RP legacy Phoenixwan UART control stays in normal Beefboard mode; it does not implement DXOLLER's per-pixel effects.

The shared adapter uses a separate platform config type on RP and maps it to the 139-byte Beefboard layout. RP persists the DX base, 832-byte sidecar and boot choice in its own two-sector journal, immediately before the unchanged normal settings journal. Flash commits occur outside IRQs, before acknowledging configuration requests. The linked program reserves all four sectors.

Tests never flash hardware:

```powershell
python firmware/tests/run_tests.py
python firmware/tests/run_dxoller_tests.py
python firmware/tests/rp_dxoller_test.py
python firmware/tests/rp_dxoller_image_test.py --build path/to/rp-build
```

The V4.9 executable checks require the user's exact executable and optional `pefile`/`unicorn` packages. They emulate x64 instructions with all HID calls replaced by memory IO. They do not verify Windows enumeration or electrical operation.

Physical RP2354B operation, host timing and USB re-enumeration require hardware validation. Flash programming briefly suspends interrupts; sensor capture during a configuration save is not yet qualified. RP RGB uses the existing PIO/DMA path so normal LED frames do not block encoder scanning.
