"""Validate RP2354B DXOLLER UF2, linker reservation and compiled USB descriptors; file IO only."""
from pathlib import Path
import argparse,struct,subprocess
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--build',type=Path,required=True);p.add_argument('--nm',default='C:/Program Files (x86)/GNU Arm Embedded Toolchain/10 2021.10/bin/arm-none-eabi-nm.exe');a=p.parse_args();d=a.build
binary=(d/'beef_board_rp2354b.bin').read_bytes();elf=(d/'beef_board_rp2354b.elf').read_bytes();assert elf[:4]==b'\x7fELF' and struct.unpack_from('<H',elf,18)[0]==40
assert b'Beefboard-RP2354B-V1.02\0' in binary and b'DXOLLER V1.02' in binary
u=(d/'beef_board_rp2354b.uf2').read_bytes();assert len(u)%512==0;blocks=len(u)//512;seen=set();memory={}
for i in range(0,len(u),512):
 start,magic,flags,target,size,number,count,family=struct.unpack_from('<8I',u,i)
 assert (start,magic)==(0x0a324655,0x9e5d5157) and struct.unpack_from('<I',u,i+508)[0]==0x0ab16f30
 assert flags&0x2000 and family==0xe48bff59 and count==blocks and number not in seen and size<=476
 assert 0x10000000<=target<target+size<=0x101fc000
 seen.add(number)
 for k,v in enumerate(u[i+32:i+32+size]):assert target+k not in memory;memory[target+k]=v
assert seen==set(range(blocks));assert bytes(memory[0x10000000+i] for i in range(len(binary)))==binary
symbols=subprocess.check_output([a.nm,'-S',str(d/'beef_board_rp2354b.elf')],text=True).splitlines()
def symbol(name):
 line=next(l for l in symbols if l.endswith(' '+name));base,n=(int(x,16) for x in line.split()[:2]);return binary[base-0x10000000:base-0x10000000+n]
def configuration(name,interfaces):
 data=symbol(name);assert struct.unpack_from('<H',data,2)[0]==len(data) and data[4]==interfaces
 seen=[];ep=[];offset=0
 while offset<len(data):
  length,kind=data[offset:offset+2];assert length>=2
  if kind==4:seen.append(data[offset+2])
  if kind==5:ep.append(data[offset+2]);assert struct.unpack_from('<H',data,offset+4)[0]==64
  offset+=length
 assert seen==list(range(interfaces)) and len(ep)==len(set(ep))
configuration('desc_configuration',4);configuration('desc_dx_configuration',5)
def reports(name):
 data=symbol(name);size=count=0;bits={0x80:0,0x90:0,0xb0:0};ids=[];usage_page=usage=0;top=None;i=0
 while i<len(data):
  tag=data[i];i+=1;n=(0,1,2,4)[tag&3];v=int.from_bytes(data[i:i+n],'little');i+=n;tag&=0xfc
  if tag==0x04:usage_page=v
  elif tag==0x08:usage=v
  elif tag==0xa0 and top is None:top=(usage_page,usage)
  elif tag==0x74:size=v
  elif tag==0x94:count=v
  elif tag==0x84:ids.append(v)
  elif tag in bits:bits[tag]+=size*count
 return top,bits,ids
# Windows DirectInput requires compatible lighting outputs on the joystick.
usage, bits, ids = reports('desc_gamepad_report')
assert usage == (1, 4) and bits == {0x80: 32, 0x90: 64, 0xb0: 0} and not ids
gamepad = symbol('desc_gamepad_report')
for index in range(1, 18):
    size = 1 if index <= 11 else 8
    assert bytes([0x79, 0x10 + index, 0x75, size, 0x95, 1, 0x91, 2, 0xc0]) in gamepad
usage,bits,ids=reports('desc_dx_report');assert usage==(0xff00,1) and bits[0x80]==bits[0x90]==512 and not ids
usage,bits,ids=reports('desc_mode_report');assert usage==(0xffeb,2) and bits[0xb0]==128 and not ids
usage,bits,ids=reports('desc_mouse_report');assert usage==(1,2) and bits[0x80]==24 and not ids
maptext=(d/'beef_board_rp2354b.elf.map').read_text() if (d/'beef_board_rp2354b.elf.map').exists() else (d/'beef_board_rp2354b.map').read_text()
assert '0x001fc000' in maptext or '0x1fc000' in maptext
assert 'PICO_RP2350A=0' in (d/'build.ninja').read_text()
print('PASS RP2354B ARM Secure UF2 family, block checks and BIN match; image below independent DX/normal flash journals; B-pinout build; normal 4-interface and DX 5-interface descriptors; raw MI03 64-byte IN/OUT, unnumbered 16-byte mode feature and mouse layout')
print('application bytes',len(binary),'UF2 bytes',len(u))
