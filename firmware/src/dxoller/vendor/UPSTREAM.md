Source: https://github.com/kokke/tiny-AES-c
Revision: 23856752fbd139da0b8ca6e471a13d5bcc99a08d
License: unlicense.txt (retained verbatim).

Local changes: default CBC/CTR off; on AVR, S-boxes and Rcon live in PROGMEM
and are accessed with pgm_read_byte. Host builds use ordinary const access.
No original DXOLLER executable or SS900 firmware code is included.
