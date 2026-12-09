"""Check assembled bootloader entry address; no device access."""
import argparse,subprocess,re
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--elf',type=Path,required=True);p.add_argument('--objdump',default='C:/avr-gcc-14.1.0/bin/avr-objdump.exe');a=p.parse_args()
# Release LTO inlines jump_to_bootloader into the early watchdog check.
boot_paths = [
    subprocess.check_output([a.objdump, '-d', '--disassemble=' + name, str(a.elf)], text=True)
    for name in ('_Z22application_jump_checkv', '_Z18jump_to_bootloaderv')
]
assert any(re.search(r'jmp\s+0x1e000\b', body) for body in boot_paths), (
    'Boot entry must be byte address 0x1e000 (word address 0xf000)'
)
print('PASS assembled AT90USB1286 DFU jump: byte 0x1e000 / word 0xf000')
