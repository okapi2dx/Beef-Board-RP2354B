"""Compile production RP2354B DX adapter/transport with flash and USB mocks. No device IO."""
from pathlib import Path
import subprocess,tempfile,argparse
parser=argparse.ArgumentParser(description=__doc__);parser.add_argument("--native-library",type=Path);args=parser.parse_args()
r=Path(__file__).resolve().parents[1];src=r/'src'
def stripped(p):return '\n'.join(x for x in p.read_text(encoding='utf-8-sig').splitlines() if not x.startswith('#include'))
pre=r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <vector>
#include "rp_dxoller/platform.h"
#include "rp_dxoller/rp_dxoller.h"
#include "dxoller_settings.h"
#include "dxoller/protocol.h"
#include "dxoller/settings_map.h"
#include "dxoller/rgb_render.h"
#include "dxoller/fn_tap.h"
#include "dxoller/reverse_gap.h"
#include "turntable_gate.h"
#include "turntable_direction.h"
#include "analog_turntable.h"
#include "turntable_delay.h"
extern "C" {
#include "beef_runtime.h"
#include "beef_lighting.h"
}
#define PICO_FLASH_SIZE_BYTES 2097152u
#define FLASH_SECTOR_SIZE 4096u
#define PICO_OK 0
static uint8_t flash_memory[PICO_FLASH_SIZE_BYTES],normal[139];
#define XIP_BASE ((uintptr_t)flash_memory)
static unsigned programs,erases,reboots;
static bool normal_dirty,fail_normal_flush;static unsigned normal_flushes;
static bool beef_config_store_is_dirty(){return normal_dirty;}
static bool beef_config_store_flush(){++normal_flushes;if(fail_normal_flush)return false;normal_dirty=false;return true;}
static bool fail_flash,mounted=true,usb_ready[5]={true,true,true,true,true};
static std::vector<uint8_t> reports[5];
static uint8_t const *beef_config_store_data(){return normal;}
static void flash_range_erase(unsigned off,unsigned n){assert(off>=PICO_FLASH_SIZE_BYTES-16384 && off+n<=PICO_FLASH_SIZE_BYTES-8192);++erases;memset(flash_memory+off,255,n);}
static void flash_range_program(unsigned off,const uint8_t *p,unsigned n){assert(off>=PICO_FLASH_SIZE_BYTES-16384 && off+n<=PICO_FLASH_SIZE_BYTES-8192);++programs;for(unsigned i=0;i<n;++i)flash_memory[off+i]&=p[i];}
static int flash_safe_execute(void(*f)(void*),void *arg,unsigned){if(fail_flash)return -1;f(arg);return 0;}
static void watchdog_reboot(unsigned,unsigned,unsigned){++reboots;}
static bool tud_hid_n_ready(unsigned n){return mounted && usb_ready[n];}
static bool tud_hid_n_report(unsigned n,unsigned id,const void *p,unsigned len){assert(n<5 && !id);if(!tud_hid_n_ready(n))return false;reports[n].assign((const uint8_t*)p,(const uint8_t*)p+len);return true;}
static void tud_disconnect(){mounted=false;}
static void tud_connect(){mounted=true;}
'''
main=r'''
static AES_ctx host;
static uint32_t now=100;
static uint8_t reply[64];
static void exchange(uint8_t command,const uint8_t *payload,unsigned size){
 uint8_t p[64]={0};p[0]=2+size;p[1]=command;p[2]=0x37;if(size)memcpy(p+3,payload,size);p[63]=dx_checksum(p+1,p[0]);
 if(command!=1 && command!=0x15)for(unsigned i=0;i<64;i+=16)AES_ECB_encrypt(&host,p+i);
 reports[3].clear();assert(rp_dx_set(3,0,2,p,64));rp_dx_task(now++);if(reports[3].size()!=64)fprintf(stderr,"missing response cmd=%02x reconnect=%u reboot=%d now=%u\n",command,reconnect,reboot_pending,now);assert(reports[3].size()==64);memcpy(reply,reports[3].data(),64);
 if(command!=0x15)for(unsigned i=0;i<64;i+=16)AES_ECB_decrypt(&host,reply+i);
 assert(reply[2]==0x37 && reply[63]==dx_checksum(reply+1,reply[0]));while(remaining)rp_dx_task(now++);
}
static void handshake(){uint8_t boot[16]={7,8,12,67,54,87,89,54,32,12,9},seed[40]={0};AES_init_ctx(&host,boot);uint8_t key[16]={0};AES_ECB_encrypt(&host,key);AES_init_ctx(&host,key);exchange(1,seed,40);assert(reply[1]==1);}
static void words(uint16_t *w){uint8_t zero=0;exchange(0xe,&zero,1);assert(reply[1]==0xe);for(unsigned i=0;i<25;++i)w[i]=reply[4+i*2]|(reply[5+i*2]<<8);}
static void write_words(uint16_t *w){uint8_t p[51]={1};for(unsigned i=0;i<25;++i){p[1+i*2]=w[i];p[2+i*2]=w[i]>>8;}exchange(0xe,p,51);assert(reply[1]==0xe);}
int main(int argc,char**argv){
 assert(argc==3);memset(flash_memory,255,sizeof(flash_memory));memset(normal,0xa3,sizeof(normal));
 memset(flash_memory+PICO_FLASH_SIZE_BYTES-8192,0x5a,8192);
 if(argv[1][0]!='w'){FILE*f=fopen(argv[2],"rb");assert(f);assert(fread(flash_memory,1,sizeof(flash_memory),f)==sizeof(flash_memory));fclose(f);
 if(argv[1][0]=='n' || argv[1][0]=='b'){
 rp_dx_init((1u<<3)|(1u<<7));assert(!rp_dx_enabled());normal_dirty=true;fail_normal_flush=argv[1][0]=='b';uint8_t f[16]={0};memcpy(f,"BEEFUSB1",8);f[8]=1;f[9]=1;f[15]=sum16(f);assert(rp_dx_set(3,0,3,f,16));rp_dx_task(now++);assert(normal_flushes==1);if(fail_normal_flush){assert(switch_status==2 && !programs && !reboot_pending);}else{assert(!normal_dirty && reboot_pending);rp_dx_task(now+=80);assert(!mounted && !reboots);rp_dx_task(now+=300);assert(reboots==1);}return 0;
 }
 if(argv[1][0]=='f'){rp_dx_init((1u<<3)|(1u<<7));assert(!rp_dx_enabled() && record.boot==1 && rp_dx_config()==normal && !programs);return 0;}
 if(argv[1][0]=='c'){int last=-1;for(unsigned i=0;i<8;++i)if(valid(*slot(i)) && (last<0 || int32_t(slot(i)->sequence-slot(last)->sequence)>0))last=i;assert(last>=0);flash_memory[store_offset+last*sizeof(Record)+1020]^=1;rp_dx_init(0);assert(!rp_dx_enabled() && record.base[88]==42 && !programs);return 0;}
 rp_dx_init(0);assert(rp_dx_enabled());assert(rp_dx_config()[88]==42);assert(!programs);handshake();uint16_t w[25];words(w);assert(w[6]==42 && w[9]==2);return 0;}
 rp_dx_init((1u<<2)|(1u<<7));assert(rp_dx_enabled() && !programs && !erases);
 handshake();uint16_t w[25];words(w);w[6]=42;w[9]=0;w[10]=w[15]=0;w[3]=0;write_words(w);assert(programs==1);
 uint8_t position;int8_t direction;
 rp_dx_scan(0,now++,0,0,&position,&direction);rp_dx_scan(300,now++,0,300,&position,&direction);assert(position==uint8_t(127+300) && direction==1);
 uint8_t poll[7]={'X','X','C','C','V','B','N'};exchange(0x15,poll,7);assert(reply[1]==0x15 && (uint16_t(reply[28])*256+reply[29])==300);
 assert(rp_dx_reports(1,now++));assert(reports[0].size()==4 && reports[0][0]==position && reports[0][2]==1);
 w[7]=50;write_words(w);beef_rgb_t ring[24],bar[16];rp_dx_rgb(now,24,16,ring,bar);assert(ring[0].r==128 && ring[0].g==0 && ring[0].b==0);
 w[7]=0;write_words(w);rp_dx_rgb(now,24,16,ring,bar);for(auto c:ring)assert(!c.r && !c.g && !c.b);w[7]=100;write_words(w);
 // A transient digital scratch survives a busy active report endpoint.
 uint8_t mode[2]={1,2};exchange(0x12,mode,2);assert(reply[1]==0x12);rp_dx_task(now++);assert(!mounted);rp_dx_task(now+=300);assert(mounted);handshake();
 usb_ready[1]=false;rp_dx_scan(1,now++,0,301,&position,&direction);assert(!rp_dx_reports(0,now++));rp_dx_scan(0,now++,0,301,&position,&direction);usb_ready[1]=true;assert(rp_dx_reports(0,now++));assert(reports[1][0]==0x52);
 uint8_t reset=9;exchange(0x1b,&reset,1);assert(reply[1]==0x1b && reply[0]==2);words(w);assert(w[9]==2 && w[10]==6 && w[15]==4 && w[6]==42);
 uint8_t commit=0;exchange(0x11,&commit,0);assert(reply[1]==0x11);
 // Readback and failed flash must not be acknowledged as a successful setting write.
 fail_flash=true;uint8_t bad[51]={1};for(unsigned i=0;i<25;++i){bad[1+i*2]=w[i];bad[2+i*2]=w[i]>>8;}bad[1+6*2]=10;exchange(0xe,bad,51);assert(reply[1]==5);
 fail_flash=false;
 write_words(w); // Recover the rejected RAM change before persisting boot mode.
 for(unsigned i=0;i<20;++i){w[6]=i;write_words(w);}w[6]=42;write_words(w);assert(erases>0);
 // USB mode selection persists separately and only reboots after status ACK time.
 uint8_t feature[16]={0};memcpy(feature,"BEEFUSB1",8);feature[8]=1;feature[9]=1;feature[15]=sum16(feature);
 assert(rp_dx_set(4,0,3,feature,16));rp_dx_task(now++);assert(!reboots);rp_dx_task(now+=80);assert(!mounted && !reboots);rp_dx_task(now+=300);assert(reboots==1);
 for(auto b:normal)assert(b==0xa3);for(unsigned i=PICO_FLASH_SIZE_BYTES-8192;i<PICO_FLASH_SIZE_BYTES;++i)assert(flash_memory[i]==0x5a);
 FILE*f=fopen(argv[2],"wb");assert(f);assert(fwrite(flash_memory,1,sizeof(flash_memory),f)==sizeof(flash_memory));fclose(f);
}
'''
with tempfile.TemporaryDirectory(prefix='beef-rp-dx-') as tmp:
 t=Path(tmp);objects=[]
 for n,p in [('protocol',src/'dxoller/protocol.c'),('aes',src/'dxoller/vendor/aes.c'),('runtime',src/'beef_runtime.c')]:
  obj=t/(n+'.o');objects.append(str(obj));subprocess.run(['gcc','-std=c11','-O2','-Wall','-Wextra','-Werror','-c',str(p),'-o',str(obj)],check=True)
 p=t/'rp.cpp';p.write_text(pre+'\n'+stripped(r/'at90usb1286/dxoller_settings.cpp')+'\n'+stripped(src/'rp_dxoller/rp_dxoller.cpp')+'\n'+main,encoding='utf-8')
 exe=t/'rp.exe';subprocess.run(['g++','-std=c++11','-O2','-Wall','-Wextra','-Werror','-Wno-misleading-indentation','-DBEEF_DX_RP2354B=1','-DDXOLLER_COMPAT=1','-I'+str(src),'-I'+str(r/'at90usb1286'),str(p),*objects,'-o',str(exe)],check=True)
 for phase in ['write','read','force-normal','corrupt-latest','normal-flush','bad-normal-flush']:subprocess.run([str(exe),phase,str(t/'flash.bin')],check=True)
 if args.native_library:
  bridge=r'''
static bool virtual_pending,virtual_initialized;static int virtual_last;
extern "C" {
__declspec(dllexport) int virtual_write(const uint8_t *data,unsigned n){
 if(n!=65 || data[0])return -1;
 if(!virtual_initialized){memset(flash_memory,255,sizeof(flash_memory));rp_dx_init((1u<<2)|(1u<<7));virtual_initialized=true;}
 uint8_t plain[64];virtual_last=dx_decode(&session,data+1,64,plain)==DX_OK?plain[1]:-1;
 if(virtual_pending)return -1;
 reports[3].clear();if(!rp_dx_set(3,0,2,data+1,64))return -1;rp_dx_task(now++);virtual_pending=!reports[3].empty();return 65;
}
__declspec(dllexport) int virtual_read(uint8_t *data,unsigned n){
 if(n<64)return -1;if(!virtual_pending){reports[3].clear();rp_dx_task(now++);virtual_pending=!reports[3].empty();}
 if(!virtual_pending)return 0;memcpy(data,reports[3].data(),64);virtual_pending=false;return 64;
}
__declspec(dllexport) int virtual_command(){return virtual_last;}
}
'''
  dll=t/'virtual.cpp';dll.write_text(pre+'\n'+stripped(r/'at90usb1286/dxoller_settings.cpp')+'\n'+stripped(src/'rp_dxoller/rp_dxoller.cpp')+'\n'+main.split('int main(')[0]+bridge,encoding='utf-8')
  subprocess.run(['g++','-std=c++11','-O2','-shared','-static-libgcc','-static-libstdc++','-DBEEF_DX_RP2354B=1','-DDXOLLER_COMPAT=1','-I'+str(src),'-I'+str(r/'at90usb1286'),str(dll),*objects,'-o',str(args.native_library.resolve())],check=True)
print('PASS production RP DX stack: AES handshake, settings, native reset/commit, fast encoder counts and 16-bit preview, report backpressure, mode reconnect, separate normal flash, durable boot selection, cold restart and write failure')
