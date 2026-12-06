from pathlib import Path
import subprocess,tempfile
r=Path(__file__).resolve().parents[1]/'at90usb1286'
body=lambda p:'\n'.join(x for x in p.read_text().splitlines() if not x.startswith('#include'))
pre='''#include <stdint.h>
#include <cassert>
struct config{}; config current_config; struct callback{uint8_t*addr;uint8_t val;};struct combo{bool continuous;callback(*config_set)(config*);};struct timer{};
bool reactive_led,dxoller_mode=true;unsigned changes;
void timer_arm(timer*,unsigned){} bool timer_is_armed(timer*){return false;} bool timer_check_if_expired_reset(timer*){return true;}void timer_reset(timer*){}void config_update_setting(uint8_t*,uint8_t){} namespace RgbHelper{timer combo_timer;}
constexpr unsigned CONFIG_CHANGE_NOTIFY_TIME=100;
'''
for i in range(1,12):pre+=f'constexpr uint16_t BUTTON_{i}=1u<<{i-1};\n'
pre+='constexpr uint16_t BUTTON_TT_NEG=1u<<11,BUTTON_TT_POS=1u<<12;uint16_t button_state;\n'
for name in ['toggle_reverse_tt','cycle_tt_effects','increase_deadzone','decrease_deadzone','increase_ratio','decrease_ratio','cycle_bar_effects','toggle_disable_leds','tt_hsv_set_hue','tt_hsv_set_sat','tt_hsv_set_val']:pre+=f'callback {name}(config*){{++changes;return {{}};}}\n'
with tempfile.TemporaryDirectory() as t:
 p=Path(t)/'combo.cpp';exe=Path(t)/'combo.exe';p.write_text(pre+body(r/'combo.cpp')+body(r/'devices/iidx/iidx_combo.cpp')+'\nint main(){get_button_combo_callback=IIDX::get_button_combo;button_state=BUTTON_1|BUTTON_7|BUTTON_8;if(!dxoller_mode)process_combos();assert(changes==0);dxoller_mode=false;if(!dxoller_mode)process_combos();assert(changes==1);}',encoding='utf-8')
 subprocess.run(['g++','-std=c++20',str(p),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
assert 'if (!dxoller_mode) process_combos();' in (r/'beef.cpp').read_text()
print('FIX VERIFIED: main skips Beefboard combo callbacks in DX mode and still invokes them in normal mode.')
