from pathlib import Path
import subprocess,tempfile
r=Path(__file__).resolve().parents[1]
s='\n'.join(l for l in (r/'at90usb1286/usb_mode.cpp').read_text().splitlines() if not l.startswith('#include'))
pre=r"""
#include <stdint.h>
#include <cstring>
#include <cassert>
#include <cstdio>
#define DXOLLER_COMPAT 1
static bool dxoller_mode,stalled;
static unsigned writes,reboots;
static bool fail_write;
static uint8_t memory[4096],incoming[16],outgoing[16];
static uint8_t eeprom_read_byte(const uint8_t*p){return memory[(uintptr_t)p];}
static void eeprom_update_byte(uint8_t*p,uint8_t v){assert((uintptr_t)p>=1400 && (uintptr_t)p<1403);++writes;if(!fail_write)memory[(uintptr_t)p]=v;}
static void reboot(){++reboots;}
enum {INTERFACE_ID_Lights=4,ENDPOINT_RWCSTREAM_NoError=0};
static struct {uint16_t wIndex=4,wValue=0x300,wLength=16;uint8_t bRequest=1,bmRequestType=0xa1;} USB_ControlRequest;
static void Endpoint_ClearSETUP(){}
static void Endpoint_ClearOUT(){}
static void Endpoint_ClearIN(){}
static int Endpoint_Write_Control_Stream_LE(const void*p,unsigned n){assert(n==16);memcpy(outgoing,p,n);return 0;}
static int Endpoint_Read_Control_Stream_LE(void*p,unsigned n){assert(n==16);memcpy(p,incoming,n);return 0;}
static void Endpoint_StallTransaction(){stalled=true;}
"""
main=r"""
static void boot(){loaded=false;pending=255;status=0;reboot_wait=false;dxoller_mode=usb_mode_saved();}
static void get(){USB_ControlRequest.bRequest=1;USB_ControlRequest.bmRequestType=0xa1;assert(usb_mode_control());assert(outgoing[15]==sum(outgoing));}
static void set(uint8_t mode){memset(incoming,0,16);memcpy(incoming,magic,8);incoming[8]=1;incoming[9]=mode;incoming[15]=sum(incoming);USB_ControlRequest.bRequest=9;USB_ControlRequest.bmRequestType=0x21;stalled=false;assert(usb_mode_control());}
int main(){
 memset(memory,255,sizeof(memory));boot();assert(!dxoller_mode && writes==0);
 get();assert(outgoing[9]==0 && outgoing[10]==0 && outgoing[11]==255 && !memcmp(outgoing,magic,8));
 set(1);assert(!stalled && pending==1 && writes==0); // ISR never writes EEPROM
 set(0);assert(stalled && pending==1);
 usb_mode_task(0xfffffff0u);assert(saved && writes==4 && !reboots);
 usb_mode_task(uint32_t(0xfffffff0u+79u));assert(!reboots);
 usb_mode_task(uint32_t(0xfffffff0u+80u));assert(reboots==1);
 for(unsigned i=0;i<4096;i++)if(i<1400 || i>1402)assert(memory[i]==255);
 boot();assert(dxoller_mode);get();assert(outgoing[9]==1 && outgoing[10]==1);
 set(0);assert(!stalled);usb_mode_task(10);usb_mode_task(90);assert(reboots==2);boot();assert(!dxoller_mode);
 // Saving zero must detect a failed marker, not mistake fallback zero for success.
 memory[1400]=0;loaded=false;fail_write=true;set(0);usb_mode_task(100);assert(status==2 && pending==255 && reboots==2);fail_write=false;
 boot();get();unsigned before=writes;
 set(2);assert(stalled);set(1);pending=255;incoming[15]^=1;stalled=false;assert(usb_mode_control() && stalled);assert(writes==before);
 USB_ControlRequest.wIndex=3;assert(!usb_mode_control());USB_ControlRequest.wIndex=4;USB_ControlRequest.wValue=0x200;assert(!usb_mode_control());
 puts("PASS production USB personality: read identity, deferred writes, persistent both-way switch, timer wrap, write failure, invalid input, separate EEPROM");
}
"""
boot=(r/'at90usb1286/beef.cpp').read_text();assert boot.index('dxoller_mode=usb_mode_saved()')<boot.index('config_init(&current_config)')
assert 'boot_buttons==(BUTTON_4|BUTTON_8)' in boot and 'if(usb_mode_control())return;' in boot
with tempfile.TemporaryDirectory() as d:
 t=Path(d);(t/'test.cpp').write_text(pre+s+main)
 subprocess.run(['g++','-std=c++11','-O2','-Wall','-Wextra','-Werror',str(t/'test.cpp'),'-o',str(t/'test.exe')],check=True)
 subprocess.run([str(t/'test.exe')],check=True)
