"""Execute production report creators and settings adapter with deterministic USB endpoints."""
from pathlib import Path
import subprocess,tempfile
r=Path(__file__).resolve().parents[1];src=r/'src/dxoller'
def function(source,signature):
 a=source.index(signature);b=source.index('{',a);end=b+1;depth=1
 while depth:
  depth+=(source[end]=='{')-(source[end]=='}');end+=1
 return source[a:end]
adapter='\n'.join(x for x in (r/'at90usb1286/dxoller_settings.cpp').read_text().splitlines() if not x.startswith('#include'))
stubs=(r/'tests/dxoller_settings_stubs.h').read_text().replace('uint8_t digital_tt,tt_delay_ms;','uint8_t digital_tt,tt_delay_ms;uint8_t button_mapping[11];')
s=(r/'at90usb1286/devices/iidx/iidx_usb.cpp').read_text()
report=function(s,'  bool UsbHandler::create_hid_report').replace('UsbHandler::create_hid_report','create_report')
beef=(r/'at90usb1286/beef.cpp').read_text()
extra=r'''
#include "fn_tap.h"
#define JOYSTICK_IN_EPADDR 1
#define KEYBOARD_IN_EPADDR 2
#define MOUSE_IN_EPADDR 3
#define BUTTONS 11
#define B8_REMAP_VALUE 11
#define B8_LOGICAL_MASK (1u<<13)
#define BUTTON_TT_NEG (1u<<11)
#define BUTTON_TT_POS (1u<<12)
#define MAIN_BUTTONS_ALL 0x7f
#define EFFECTORS_ALL 0x780
struct DebouncerStub {uint16_t debounce(uint16_t buttons,uint16_t){return buttons;}};
static DebouncerStub buttons_debounce,effectors_debounce;
namespace Beef {struct USB_KeyboardReport_Data_t {uint8_t KeyCode[13];};}
struct __attribute__((packed)) USB_JoystickReport_Data_t {uint8_t X,Y;uint16_t Button;};
struct DxMouse {int8_t X,Y,Wheel;};
struct USB_ClassInfo_HID_Device_t {struct {struct {uint8_t Address;} ReportINEndpoint;} Config;};
static bool dxoller_mode=true,stalled;
static uint8_t delayed_position=42;
static int16_t dx_mouse_pending;
static DxFnTap dx_fn1,dx_fn2;

static void Endpoint_StallTransaction(){stalled=true;}
'''
main=r'''
static void set_mode(uint8_t mode){logical_mode_loaded=true;logical_mode=mode;current_config.iidx_input_mode=(mode==2 || mode==4)?InputMode::Keyboard:InputMode::Joystick;}
static void get(uint8_t endpoint,void*data,uint16_t size){memset(data,0,size);USB_ClassInfo_HID_Device_t info={{{endpoint}}};uint16_t length=0;uint8_t id=0;create_report(&info,&id,data,&length);assert(length==size);}
int main(){
 for(uint8_t i=0;i<11;++i)current_config.button_mapping[i]=i;
 for(uint8_t i=0;i<13;++i)current_config.iidx_keys.key_codes[i]=4+i;
 USB_JoystickReport_Data_t joy;Beef::USB_KeyboardReport_Data_t key;DxMouse mouse;
 hid_options_loaded=true;hid_options[0]=0;hid_options[1]=0;set_mode(1);
 button_state=1;get(1,&joy,sizeof(joy));assert(joy.X==42 && joy.Y==127 && joy.Button==1);
 hid_options[0]=1;hid_options[1]=1;get(1,&joy,sizeof(joy));assert(joy.X==127 && joy.Y==213);
 start_swap_loaded=true;start_swap=true;button_state=1u<<7;get(1,&joy,sizeof(joy));assert(joy.Button==(1u<<11));
 button_state=1u<<10;get(1,&joy,sizeof(joy));assert(joy.Button==(1u<<8));
 hid_fn_loaded=true;hid_fn_values[0]=0x29;hid_fn_values[1]=0x28;
 button_state=1u<<7;get(2,&key,sizeof(key));assert(key.KeyCode[0]==0x29 && !key.KeyCode[1]);
 button_state=0;get(2,&key,sizeof(key));for(uint8_t c:key.KeyCode)assert(c==0);
 set_mode(4);get(1,&joy,sizeof(joy));assert(joy.X==127 && joy.Y==127 && joy.Button==0);
 keyboard_options_loaded=true;keyboard_options[0]=1;
 for(uint8_t i=0;i<13;++i){button_state=1u<<i;get(2,&key,sizeof(key));assert(key.KeyCode[0]==4+i);}
 keyboard_options[2]=1;button_state=1u<<11;get(2,&key,sizeof(key));assert(key.KeyCode[0]==16);
 keyboard_options[0]=0;button_state=0x1800;get(2,&key,sizeof(key));for(uint8_t c:key.KeyCode)assert(c==0);
 keyboard_options[1]=1;keyboard_options[2]=1;dx_mouse_pending=300;get(3,&mouse,sizeof(mouse));assert(mouse.Y==-127 && !mouse.X && dx_mouse_pending==173);
 get(3,&mouse,sizeof(mouse));assert(mouse.Y==-127 && dx_mouse_pending==46);
 get(3,&mouse,sizeof(mouse));assert(mouse.Y==-46 && dx_mouse_pending==0);
 dx_mouse_pending=-128;get(3,&mouse,sizeof(mouse));assert(mouse.Y==127 && dx_mouse_pending==-1);
 set_mode(2);lr2_loaded=true;lr2_options[0]=0x29;lr2_options[1]=0x28;lr2_options[2]=lr2_options[3]=1;
 // LR2 scratch keys must survive mouse mode saved in mode 4.
 button_state=1u<<11;get(2,&key,sizeof(key));assert(key.KeyCode[0]==15);
 dx_mouse_pending=25;get(3,&mouse,sizeof(mouse));assert(!mouse.X && !mouse.Y && !mouse.Wheel && !dx_mouse_pending);
 get(3,&mouse,sizeof(mouse));assert(!mouse.Wheel);
 get(3,&mouse,sizeof(mouse));assert(!mouse.Wheel);
 dx_fn1.update(true,false,40);button_state=1u<<7;get(2,&key,sizeof(key));assert(!key.KeyCode[0]);
 dx_fn1.update(false,false,41);button_state=0;get(2,&key,sizeof(key));assert(key.KeyCode[0]==0x29);
 dx_fn1.update(false,false,57);get(2,&key,sizeof(key));assert(!key.KeyCode[0]);
 dx_fn2.update(true,true,60);button_state=(1u<<8)|(1u<<11);get(2,&key,sizeof(key));assert(key.KeyCode[0]==15 && key.KeyCode[1]==0);
 set_mode(3);beatoraja_loaded=true;beatoraja_options[2]=1;beatoraja_options[3]=0;beatoraja_options[4]=1;button_state=0;get(1,&joy,sizeof(joy));assert(joy.X==127 && joy.Y==42);
 dx_mouse_pending=10;get(3,&mouse,sizeof(mouse));assert(!mouse.X && !mouse.Y && !mouse.Wheel);
 current_config.digital_tt=1;beatoraja_options[4]=0;beatoraja_options[3]=1;button_state=1u<<11;get(1,&joy,sizeof(joy));assert(joy.Button==(1u<<13) && joy.X==127 && joy.Y==127);current_config.digital_tt=0;
 // Boot into each DX mode with a contradictory legacy flag. Actual direction bits
 // and reports must follow that PC mode, without rewriting the legacy config.
 for(uint8_t mode=1;mode<=4;++mode){set_mode(mode);beatoraja_options[4]=1;
   bool digital=mode==2 || mode==4;current_config.digital_tt=!digital;
   button_state=0;process_buttons(1);assert(bool(button_state&BUTTON_TT_POS)==digital);
   config effective=current_config;dxoller_input_config(&effective);assert(bool(effective.digital_tt)==digital);
   assert(bool(current_config.digital_tt)==!digital);
 }

 // Legacy personality keeps original axis and button mapping behavior.
 dxoller_mode=false;current_config.iidx_input_mode=InputMode::Joystick;button_state=1u<<7;get(1,&joy,sizeof(joy));assert(joy.X==42 && joy.Y==127 && joy.Button==(1u<<8));
 assert(!stalled);
}
'''
with tempfile.TemporaryDirectory(prefix='beef-reports-') as directory:
 t=Path(directory);objects=[]
 for n,p in [('protocol',src/'protocol.c'),('aes',src/'vendor/aes.c')]:
  o=t/(n+'.o');objects.append(str(o));subprocess.run(['gcc','-O2','-c',str(p),'-o',str(o)],check=True)
 p=t/'test.cpp';p.write_text('#define DXOLLER_COMPAT 1\n#include <initializer_list>\n'+stubs+'\n'+adapter+'\n'+extra+'\n'+function(beef,'void process_keyboard(')+'\n'+function(beef,'uint16_t remap_buttons(')+'\n'+function(s,'  void process_buttons(')+'\n'+report+main)
 exe=t/'test.exe';subprocess.run(['g++','-std=c++11','-O2','-Wall','-Wextra','-Werror','-Wno-unused-parameter','-I'+str(src),str(p),*objects,'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
print('PASS production USB reports: four PC modes, all keys, axis/reverse, E1/E4 swap, releases, mouse saturation, LR2 Fn/wheel, legacy personality')
