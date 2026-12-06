"""Check assembled bootloader entry address; no device access."""
import argparse,subprocess,re
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--elf',type=Path,required=True);p.add_argument('--objdump',default='C:/avr-gcc-14.1.0/bin/avr-objdump.exe');a=p.parse_args()
s=subprocess.check_output([a.objdump,'-d','--disassemble=_Z18jump_to_bootloaderv',str(a.elf)],text=True)
match=re.search(r'<_Z18jump_to_bootloaderv>:(.*?)\Z',s,re.S)
assert match,'jump_to_bootloader symbol missing'
assert re.search(r'jmp\s+0x1e000\b',match[1]),'Boot entry must be byte address 0x1e000 (word address 0xf000)'
assert not re.search(r'jmp\s+0xf000\b',match[1]),'Jump enters application at byte address 0xf000'
print('PASS assembled AT90USB1286 DFU jump: byte 0x1e000 / word 0xf000')
