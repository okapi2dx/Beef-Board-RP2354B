"""Compile production LED presentation against a recording controller."""
from pathlib import Path
import tempfile,subprocess
r=Path(__file__).resolve().parents[1]
s=(r/'at90usb1286/rgb_helper.cpp').read_text();start=s.index('  void show_tt()');end=s.index('  void show_bar()',start)
body=s[start:end]
with tempfile.TemporaryDirectory() as t:
 p=Path(t)/'test.cpp';exe=Path(t)/'test.exe'
 p.write_text('''#include <stdint.h>
#include <assert.h>
#define DXOLLER_COMPAT 1
static bool dxoller_mode;
static uint8_t num_tt_leds=24,percent=100;
static uint8_t dxoller_ring_percent(){return percent;}
static uint16_t dxoller_effective_word(uint8_t,uint16_t value){return value;}
struct Controller {unsigned frames=0;uint8_t level=0;void showLeds(uint8_t b=255){++frames;level=b;}} controller;
static Controller *tt_controller=&controller;
'''+body+'''int main(){
 dxoller_mode=true;
 for(unsigned i=0;i<=100;++i){percent=i;show_tt();assert(controller.level==(i*255+50)/100);}
 percent=0;dxoller_mode=false;show_tt();assert(controller.level==255);
 unsigned frames=controller.frames;num_tt_leds=0;show_tt();assert(controller.frames==frames);
}''')
 subprocess.run(['g++','-O2','-Wall','-Wextra','-Werror',str(p),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
print('PASS production ring LED output: 0..100 percent, ordinary mode unchanged, zero LEDs')
