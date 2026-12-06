"""Exercise production boot/load/save/reset against two EEPROM banks."""
from pathlib import Path
import subprocess,tempfile,re
r=Path(__file__).resolve().parents[1]; src=(r/'at90usb1286/config.cpp').read_text()
def function(signature):
 a=src.index(signature);b=src.index('{',a);e=b+1;depth=1
 while depth:
  depth+=(src[e]=='{')-(src[e]=='}');e+=1
 return src[a:e]
constants=src[src.index('// Default key mappings'):src.index('bool validate_config')]
keys=sorted(set(re.findall(r'HID_KEYBOARD_SC_[A-Z0-9_]+',constants)))
pre=r"""
#include <stdint.h>
#include <cstring>
#include <cassert>
#include <cstdio>
#include <cstddef>
#define DXOLLER_COMPAT 1
#define E2END 4095
#define B8_REMAP_VALUE 11
#include "config.h"
#include "config_storage.h"
#include "turntable_sensitivity.h"
bool dxoller_mode;
config current_config;
const unsigned MAGIC=0xBEEF,CURRENT_CONFIG_VERSION=48,DEADZONE_MIN=0,DEADZONE_MAX=50,RATIO_MIN=1,RATIO_MAX=10;
static const HSV DEFAULT_COLOUR={0,255,255};
static uint8_t memory[4096];
static void eeprom_update_block(const void* from,void* to,unsigned n){auto a=(uintptr_t)to;assert(a+n<=sizeof(memory));memcpy(memory+a,from,n);}
static void eeprom_read_block(void* to,const void* from,unsigned n){auto a=(uintptr_t)from;assert(a+n<=sizeof(memory));memcpy(to,memory+a,n);}
static uint16_t eeprom_read_word(const uint16_t* p){auto a=(uintptr_t)p;return memory[a]+256u*memory[a+1];}
static void eeprom_write_word(uint16_t* p,uint16_t v){auto a=(uintptr_t)p;memory[a]=v;memory[a+1]=v>>8;}
struct {void clear(bool){}} FastLED;
namespace RgbHelper {static void update(const config&) {}}
static struct Handler{void config_update(const config&) {}} handler,*usb_handler=&handler;
"""
code=pre+'\n'.join('#define '+k+' '+str(i+4) for i,k in enumerate(keys))+'\n'+constants
for signature in ['bool validate_config','void config_update(config* self)','void reset_config(config* self)','void config_init(config* self)','void config_save(const config &new_config)']:
 code+='\n'+function(signature)
code+=r"""
int main(){
 memset(memory,255,sizeof(memory));
 dxoller_mode=false;config_init(&current_config);
 config normal=current_config;normal.tt_deadzone=17;normal.tt_sustain_ms=201;normal.tt_leds=73;normal.button_led_brightness=19;normal.iidx_keys.key_codes[0]=42;config_save(normal);
 uint8_t normal_bytes[512];memcpy(normal_bytes,memory,512);
 // First DX boot uses defaults even when normal settings differ.
 dxoller_mode=true;config_init(&current_config);
 assert(current_config.tt_deadzone==0 && current_config.tt_sustain_ms==0 && current_config.tt_leds==24 && current_config.button_led_brightness==100);
 assert(!memcmp(normal_bytes,memory,512));
 config dx=current_config;dx.tt_deadzone=3;dx.tt_sustain_ms=7;dx.tt_leds=31;dx.iidx_keys.key_codes[0]=55;config_save(dx);
 uint8_t dx_bytes[2560];memcpy(dx_bytes,memory+1536,sizeof(dx_bytes));
 dxoller_mode=false;config_init(&current_config);assert(!memcmp(&current_config,&normal,sizeof(config)));
 reset_config(&current_config);assert(!memcmp(dx_bytes,memory+1536,sizeof(dx_bytes)));
 // Normal edits/reset cannot alter either DX bank.
 uint8_t sidecar[832];memset(memory+512,0x5a,832);memcpy(sidecar,memory+512,832);
 normal=current_config;normal.tt_sustain_ms=33;config_save(normal);
 assert(!memcmp(sidecar,memory+512,832));
 dxoller_mode=true;config_init(&current_config);assert(!memcmp(&current_config,&dx,sizeof(config)));
 memcpy(normal_bytes,memory,512);reset_config(&current_config);assert(!memcmp(normal_bytes,memory,512));
 // Normal-mode changes cannot become DX defaults after a DX reset.
 assert(current_config.tt_sustain_ms==0 && current_config.tt_leds==24);
 puts("PASS production config isolation: first boot, two-way saves, reloads, resets and untouched protocol sidecar");
}
"""
# Also check the real startup order: bank is latched before first config access.
boot=(r/'at90usb1286/beef.cpp').read_text();main=boot[boot.index('int main()'):boot.index('// this refers')]
assert main.index('dxoller_mode=usb_mode_saved()') < main.index('config_init(') < main.index('RgbHelper::init(')
with tempfile.TemporaryDirectory() as d:
 t=Path(d)
 for f in ['config.h','rgb.h','config_storage.h']:(t/f).write_text((r/'at90usb1286'/f).read_text())
 (t/'turntable_sensitivity.h').write_text((r/'src/turntable_sensitivity.h').read_text())
 (t/'test.cpp').write_text(code)
 subprocess.run(['g++','-std=c++11','-O2','-Wall','-Wextra','-Werror','-Wno-implicit-fallthrough','-Wno-missing-field-initializers',str(t/'test.cpp'),'-o',str(t/'test.exe')],check=True)
 subprocess.run([str(t/'test.exe')],check=True)
