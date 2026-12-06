"""Emulate hash-checked V4.9 ThreadSetDefault and its real HID exchange. No Windows/HID calls."""
from pathlib import Path
import sys,hashlib,struct,ctypes,argparse
import pefile
from unicorn import Uc,UC_ARCH_X86,UC_MODE_64,UC_HOOK_CODE
from unicorn.x86_const import *
parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--app',type=Path,required=True);parser.add_argument('--library',type=Path,required=True);args=parser.parse_args();app=args.app
assert hashlib.sha256(app.read_bytes()).hexdigest()=='b0e6a9d2f2ba1f714abf3bfca79ff1ef02b72518dd87c0b550d169ba6a1287fd'
pe=pefile.PE(str(app));base=pe.OPTIONAL_HEADER.ImageBase;image=pe.get_memory_mapped_image()
u=Uc(UC_ARCH_X86,UC_MODE_64);u.mem_map(base,(len(image)+4095)&~4095);u.mem_write(base,image);u.mem_map(0x100000,0x200000)
stop,obj,stack=0x100000,0x120000,0x2ff000
lib=ctypes.CDLL(str(args.library.resolve()))
lib.virtual_write.argtypes=lib.virtual_read.argtypes=[ctypes.c_void_p,ctypes.c_uint]
events=[];commands=[];reloads=0;seed=0;handshake=True

def ret(value=0):
 sp=u.reg_read(UC_X86_REG_RSP);u.reg_write(UC_X86_REG_RAX,value);u.reg_write(UC_X86_REG_RSP,sp+8);u.reg_write(UC_X86_REG_RIP,struct.unpack('<Q',u.mem_read(sp,8))[0])
def hook(uc,address,size,user):
 global seed,reloads
 rva=address-base
 if rva in (0xa8ec80,0xa8e610):ret(u.reg_read(UC_X86_REG_RAX))
 elif rva in (0xaa5a20,0xa9d9e4):ret(123)
 elif rva==0xa9d9b8:seed+=1;ret((seed*73+11)&0x7fff)
 elif rva==0xa912c0:
  dst=u.reg_read(UC_X86_REG_RCX);u.mem_write(dst,bytes([u.reg_read(UC_X86_REG_RDX)&255])*u.reg_read(UC_X86_REG_R8));ret(dst)
 elif rva==0xa90c10:
  dst=u.reg_read(UC_X86_REG_RCX);u.mem_write(dst,bytes(u.mem_read(u.reg_read(UC_X86_REG_RDX),u.reg_read(UC_X86_REG_R8))));ret(dst)
 elif rva==0x50c80:
  n=u.reg_read(UC_X86_REG_R8);raw=ctypes.create_string_buffer(bytes(u.mem_read(u.reg_read(UC_X86_REG_RDX),n)));result=lib.virtual_write(raw,n);commands.append(lib.virtual_command());assert result==65;ret(result)
 elif rva==0x50ae0:
  buf=ctypes.create_string_buffer(64);result=lib.virtual_read(buf,64);assert result==64
  u.mem_write(u.reg_read(UC_X86_REG_RDX),buf.raw);ret(result)
 elif rva==0x16f750:events.append(u.reg_read(UC_X86_REG_RDX)&255);ret()
 elif rva==0x3cc10 and not handshake:reloads+=1;ret()
 elif rva==0x8e31b0:raise AssertionError('Native host rejected firmware response')
u.hook_add(UC_HOOK_CODE,hook)
def run(start,end=stop):
 u.mem_write(stack,struct.pack('<Q',stop)+bytes(0x80));u.reg_write(UC_X86_REG_RSP,stack);u.reg_write(UC_X86_REG_RCX,obj);u.emu_start(base+start,end if end==stop else base+end,count=3000000)
run(0x4ea60,0x4ee74);u.mem_write(obj+0x1ba,bytes(u.mem_read(obj+0x138,16)));handshake=False
for group in [8,9,10,1,2,3,4,5,6,255]:
 events.clear();before=reloads;u.mem_write(obj+0x1b8,bytes([group]));run(0x3ee60)
 assert u.reg_read(UC_X86_REG_RIP)==stop and events==[7,8] and reloads==before+1,(group,events,reloads)
 print('PASS original V4.9 ThreadSetDefault group',group,'-> native success notifications 7,8 and settings reload')
assert commands==[1,2]+[0x1b]*10
print('PASS exact V4.9 executable reset worker and encrypted HID exchange against production firmware transport/adapter; all OS and physical HID access replaced; reload dispatch verified, reload body tested separately')
