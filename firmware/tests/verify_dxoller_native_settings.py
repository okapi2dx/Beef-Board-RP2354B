"""Cross-check field indices against the original Classic ARM routine (memory only)."""
import argparse,struct
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM,UC_MODE_THUMB
from unicorn.arm_const import UC_ARM_REG_LR
import capstone
p=argparse.ArgumentParser();p.add_argument('--firmware',type=Path,required=True);args=p.parse_args()
x=args.firmware.read_bytes()[0x19000:0x19000+62092]
u=Uc(UC_ARCH_ARM,UC_MODE_THUMB);u.mem_map(0x4000,0x10000);u.mem_write(0x4000,x);u.mem_map(0x20000000,0x10000)
words=[0]*25
for i,v in {2:8,3:50,4:19,5:345,9:2,10:6,11:2,12:9,15:4}.items():words[i]=v
u.mem_write(0x20002228,b'\x01');u.mem_write(0x2000223e,struct.pack('<25H',*words));u.mem_write(0x20002228+0x48+25,b'\x01'*25)
u.reg_write(UC_ARM_REG_LR,0xd4b9);u.emu_start(0xd259,0xd4b8,count=3000)
def read(a,n=4):return int.from_bytes(u.mem_read(a,n),'little')
assert read(0x20000ce4)==8 # word 2 -> digital reversal neutral interval
assert read(0x20000cf0,2)==19 # word 4 -> separate resistance-hold channel
assert read(0x20000cb8)==50 and read(0x20000ca0)==6 and read(0x20000ca8)==4
assert read(0x20000c94)==4
u.mem_write(0x20002228+0x48+25+2,b'\0')
words[2]=27;u.mem_write(0x20002228+0xde+50,struct.pack('<25H',*words));u.emu_start(0xd259,0xd4b8,count=3000)
assert read(0x20000ce4)==27
m=capstone.Cs(capstone.CS_ARCH_ARM,capstone.CS_MODE_THUMB)
i=next(m.disasm(x[0xd05a-0x4000:],0xd05a));assert i.mnemonic=='ldrh' and i.op_str=='r0, [r0, #0x20]'
# At 0xd058 the PC literal resolves r0 to 0x20002228. +0x20 = global word 5.
assert struct.unpack_from('<I',x,0xd090-0x4000)[0]==0x20002228
print('PASS original Classic ARM settings: word2 reversal, word4 resistance hold, word5 button fade; mode inheritance; resolution 1:4; thresholds/hold')
