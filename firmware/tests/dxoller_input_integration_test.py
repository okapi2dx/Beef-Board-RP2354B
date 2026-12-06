from pathlib import Path
import tempfile,subprocess
r=Path(__file__).resolve().parents[1];src=r/'src/dxoller'
def body(path):
 return '\n'.join(x for x in path.read_text().splitlines() if not x.startswith('#include'))
adapter=body(r/'at90usb1286/dxoller_settings.cpp')
s=(r/'at90usb1286/devices/iidx/iidx_usb.cpp').read_text();a=s.index('  void UsbHandler::update(const config &original_config)');b=s.index('  void UsbHandler::config_update',a)
update=s[a:b].replace('void UsbHandler::update','static void firmware_update')
stubs=(r/'tests/at90_turntable_update_test.cpp').read_text();a=stubs.index('static uint32_t clock_ms;');b=stubs.index('#include "at90_update_under_test.h"')
stubs=stubs[a:b].replace('static uint16_t button_state;','').replace('static uint16_t turntable_multiplier(const config &c){return c.milli;}','')
stubs=stubs.replace('static struct {uint16_t buttons;uint8_t sensor_ab,raw_position,filtered_position,output_position;int8_t direction;uint32_t transitions;uint16_t last_transition_ms;} diagnostics;','')
settings=(r/'tests/dxoller_settings_stubs.h').read_text().replace('static uint16_t button_state;','').replace('static struct {uint8_t raw_position,output_position;int8_t direction;} diagnostics;','')
extra="""
static uint16_t button_state;
static bool dxoller_mode=true;
static uint8_t dx_start_seen=255,dx_reverse_seen=255,dx_resolution_seen=255;
static DxFnTap dx_fn1,dx_fn2;
static int16_t dx_mouse_pending;
static DxReverseGap dx_reverse_gap;
static uint16_t legacy_multiplier=1000;
static uint16_t turntable_multiplier(const config &){return legacy_multiplier;}
static struct {void configure(const uint8_t*,const uint8_t*,uint8_t){}} buttons_debounce;
static struct {uint16_t buttons;uint8_t sensor_ab,raw_position,filtered_position,output_position;int8_t direction;uint32_t transitions;uint16_t last_transition_ms;} diagnostics;
"""
main="""
int main(){
 current_config.tt_deadzone=2;current_config.tt_sustain_ms=20;
 current_config.iidx_input_mode=InputMode::Joystick;
 turntable_gate.reset(127,127,0);turntable_direction.reset(127,0);analog_turntable.reset(127,0);turntable_delay.reset(0,{127,0},0);
 for(unsigned i=1;i<=4;++i){clock_ms=i;tt_x.step=1;firmware_update(current_config);assert(button_x.direction==(i>2?1:0));}
 load_profiles();mode_words[1][10]=4;mode_global[1][10]=0;
 for(unsigned i=5;i<=9;++i){clock_ms=i;tt_x.step=1;firmware_update(current_config);assert(button_x.direction==(i==9?1:0));}
 assert(current_config.tt_deadzone==2);
 // Legacy sensitivity must never silence or attenuate DX scratch movement.
 mode_global[1][10]=mode_global[1][15]=mode_global[1][9]=0;
 mode_words[1][10]=mode_words[1][15]=0;
 for(unsigned resolution=0;resolution<4;++resolution) for(unsigned old: {0u,1u,167u,1000u,2000u}){
  legacy_multiplier=old;mode_words[1][9]=resolution;dx_resolution_seen=255;
  for(unsigned i=0;i<32;++i){clock_ms++;tt_x.step=1;firmware_update(current_config);assert(button_x.direction==1);}
  // The actual gate accumulates exactly 32 / 2^resolution output counts.
  uint8_t before=delayed_position;uint16_t preview_before=dxoller_preview_position;
  for(unsigned i=0;i<32;++i){clock_ms++;tt_x.step=1;firmware_update(current_config);}
  assert(uint8_t(delayed_position-before)==(32u>>resolution));
  uint8_t poll[64]={},reply[64];dx_session session={};session.established=1;
  poll[0]=9;poll[1]=0x15;poll[2]=0x31;memcpy(poll+3,"XXCCVBN",7);poll[63]=dx_checksum(poll+1,poll[0]);
  assert(dxoller_settings_exchange(&session,poll,reply)==DX_OK);
  assert(uint16_t(dxoller_preview_position-preview_before)==(32u>>resolution));
  assert(reply[25]==delayed_position && reply[27]==delayed_position && (uint16_t(reply[28])*256u+reply[29])==dxoller_preview_position);

 }

 // Preserve high bits and sign when an ISR batch exceeds the 8-bit axis width.
 for(unsigned resolution=0;resolution<4;++resolution)for(int sign:{-1,1}){
  mode_words[1][9]=resolution;dx_resolution_seen=255;tt_x.step=0;clock_ms++;firmware_update(current_config);
  uint16_t before=dxoller_preview_position;tt_x.step=sign*400;clock_ms++;firmware_update(current_config);
  assert(dxoller_preview_position==uint16_t(before+sign*int(400u>>resolution)));
 }

 // Mouse and wheel modes must preserve complete batches, including >127 counts
 // per tick and reversals. A wrapped 8-bit axis cannot represent this motion.
 logical_mode_loaded=true;logical_mode=4;
 current_config.iidx_input_mode=InputMode::Keyboard;
 keyboard_options_loaded=true;keyboard_options[0]=0;
 mode_global[4][9]=mode_global[4][10]=mode_global[4][15]=0;
 mode_words[4][9]=mode_words[4][10]=mode_words[4][15]=0;
 for(int sign:{-1,1}){
  dx_resolution_seen=255;tt_x.step=0;clock_ms++;firmware_update(current_config);
  dx_mouse_pending=0;
  tt_x.step=sign*200;clock_ms++;firmware_update(current_config);
  assert(dx_mouse_pending==sign*200);
  assert(analog_turntable.last_delta()==sign*200);
 }
 logical_mode=2;current_config.iidx_input_mode=InputMode::Keyboard;
 mode_global[2][9]=mode_global[2][10]=mode_global[2][15]=0;
 mode_words[2][9]=mode_words[2][10]=mode_words[2][15]=0;
 lr2_loaded=true;lr2_options[2]=1;button_state=1u<<7;
 dx_resolution_seen=255;tt_x.step=0;clock_ms++;firmware_update(current_config);
}
"""
with tempfile.TemporaryDirectory() as temp:
 t=Path(temp);objects=[]
 for n,p in [('protocol',src/'protocol.c'),('aes',src/'vendor/aes.c')]:
  o=t/(n+'.o');objects.append(str(o));subprocess.run(['gcc','-O2','-c',str(p),'-o',str(o)],check=True)
 test=t/'test.cpp';test.write_text('#define DXOLLER_COMPAT 1\n#include <initializer_list>\n'+settings+'\n'+
  '#include "turntable_gate.h"\n#include "turntable_direction.h"\n#include "analog_turntable.h"\n#include "dxoller_delta_accumulator.h"\n#include "turntable_delay.h"\n#include "reverse_gap.h"\n#include "fn_tap.h"\n'+extra+'\n'+adapter+'\n'+stubs+'\n'+update+main)
 exe=t/'test.exe';subprocess.run(['g++','-std=c++11','-O2','-Wall','-Wextra','-Werror','-I'+str(src),'-I'+str(r/'at90usb1286'),str(test),*objects,'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
print('PASS actual DX adapter + input update: global and mode-specific scratch thresholds, legacy config preserved')

