from pathlib import Path
import subprocess,tempfile
r=Path(__file__).resolve().parents[1]
def without_includes(path):
    return '\n'.join(line for line in path.read_text().splitlines() if not line.startswith('#include'))

axis_source = without_includes(r / 'at90usb1286/axis.cpp')
pwm_source = without_includes(r / 'at90usb1286/button_led_pwm.cpp')
pre=r"""
#include <stdint.h>
#include <cassert>
#include <cstdio>
#include <initializer_list>
#define DXOLLER_COMPAT 1
#include "axis.h"
#include "encoder_capture.h"
#define PINF0 0
#define PINF1 1
#define PINF2 2
#define PINF3 3
#define PINF4 4
#define PINF5 5
#define ADSC 6
#define F_CPU 16000000UL
#define OCF3A 1
#define OCIE3A 1
#define WGM32 3
#define CS31 1
#define _BV(bit) (1u << (bit))
#define ISR(vector) void vector()
static volatile uint8_t PORTA, PORTB, PORTC, PORTD, PORTE;
static volatile uint8_t TCCR3A, TCCR3B, TIFR3, TIMSK3;
static volatile uint16_t TCNT3, OCR3A;
#define ATOMIC_RESTORESTATE 0
#define ATOMIC_BLOCK(x) for(bool once=true;once;once=false)
static volatile uint8_t PINF,ADMUX,ADCSRA,ADCH;
static volatile uint32_t milliseconds;
bool dxoller_mode=true;
static struct {bool reverse_tt;uint16_t multiplier;} current_config={false,1000};
static uint16_t turntable_multiplier(const decltype(current_config)&c){return c.multiplier;}
"""
main=r"""
static void pins(uint8_t ab){PINF=((ab>>1)&1)|((ab&1)<<1);}
int main(){
 const uint8_t forward[4]={1,3,2,0},reverse[4]={2,3,1,0};
 for(unsigned batch:{1u,4u,17u,400u})for(int sign:{-1,1}){
  pins(0);turntable_encoder_begin();auto start=tt_x.get();auto edges=tt_x.transitions();
  for(unsigned i=0;i<batch;++i){pins((sign>0?forward:reverse)[i%4]);TIMER3_COMPA_vect();}
  // No main-loop poll during the whole batch: every observed edge survives.
  milliseconds+=20;tt_x.poll();assert(tt_x.last_step()==int(batch)*sign);
  assert(tt_x.get()==uint8_t(start+int(batch)*sign));assert(tt_x.transitions()-edges==batch);
  tt_x.poll();assert(tt_x.last_step()==0);
 }
 pins(0);turntable_encoder_begin();current_config.reverse_tt=true;
 for(unsigned i=0;i<16;i++){pins(forward[i%4]);TIMER3_COMPA_vect();}
 tt_x.poll();assert(tt_x.last_step()==-16);current_config.reverse_tt=false;
 pins(0);turntable_encoder_begin();pins(3);TIMER3_COMPA_vect();tt_x.poll();assert(tt_x.last_step()==0); // diagonal is ambiguous, never invent counts
 EncoderCapture c;c.begin(0);for(unsigned i=0;i<40000;i++)c.sample(forward[i%4]);assert(c.pending==32767 && c.edges==40000);
 // Normal mode must capture a full cycle between polls and retain fractional gain.
 dxoller_mode=false;
 current_config.multiplier=375;
 pins(0);turntable_encoder_begin();
 const auto normal_edges=tt_x.transitions();
 for(unsigned i=0;i<4;++i){pins(forward[i]);TIMER3_COMPA_vect();}
 tt_x.poll();
 assert(tt_x.last_step()==4 && tt_x.get()==1 && tt_x.transitions()==normal_edges+4);
 for(unsigned i=0;i<4;++i){pins(forward[i]);TIMER3_COMPA_vect();}
 tt_x.poll();
 assert(tt_x.last_step()==4 && tt_x.get()==3);
 for(unsigned i=0;i<804;++i){pins(reverse[i%4]);TIMER3_COMPA_vect();}
 tt_x.poll();
 assert(tt_x.last_step()==-804 && tt_x.get()==213 && tt_x.transitions()==normal_edges+812);
 puts("PASS production encoder: interrupt capture in normal and DXOLLER modes, direction, gain, wrap and saturation");
}
"""
with tempfile.TemporaryDirectory() as d:
 t=Path(d);(t/'test.cpp').write_text(pre+axis_source+"\n"+pwm_source+main)
 subprocess.run(['g++','-std=c++11','-O2','-Wall','-Wextra','-Werror','-I'+str(r/'at90usb1286'),str(t/'test.cpp'),'-o',str(t/'test.exe')],check=True)
 subprocess.run([str(t/'test.exe')],check=True)
