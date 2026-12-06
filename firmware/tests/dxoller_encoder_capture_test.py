from pathlib import Path
import subprocess,tempfile
r=Path(__file__).resolve().parents[1]
s=(r/'at90usb1286/axis.cpp').read_text();s='\n'.join(l for l in s.splitlines() if not l.startswith('#include'))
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
  pins(0);dxoller_encoder_begin();auto start=tt_x.get();auto edges=tt_x.transitions();
  for(unsigned i=0;i<batch;++i){pins((sign>0?forward:reverse)[i%4]);dxoller_encoder_sample();}
  // No main-loop poll during the whole batch: every observed edge survives.
  milliseconds+=20;tt_x.poll();assert(tt_x.last_step()==int(batch)*sign);
  assert(tt_x.get()==uint8_t(start+int(batch)*sign));assert(tt_x.transitions()-edges==batch);
  tt_x.poll();assert(tt_x.last_step()==0);
 }
 pins(0);dxoller_encoder_begin();current_config.reverse_tt=true;
 for(unsigned i=0;i<16;i++){pins(forward[i%4]);dxoller_encoder_sample();}
 tt_x.poll();assert(tt_x.last_step()==-16);current_config.reverse_tt=false;
 pins(0);dxoller_encoder_begin();pins(3);dxoller_encoder_sample();tt_x.poll();assert(tt_x.last_step()==0); // diagonal is ambiguous, never invent counts
 EncoderCapture c;c.begin(0);for(unsigned i=0;i<40000;i++)c.sample(forward[i%4]);assert(c.pending==32767 && c.edges==40000);
 // ISR capture must not alter ordinary-mode decoding.
 dxoller_mode=false;const int8_t table[4][4]={{0,1,-1,0},{-1,0,0,1},{1,0,0,-1},{0,-1,1,0}};
 for(unsigned a=0;a<4;a++)for(unsigned b=0;b<4;b++)tt_transitions[a][b]=table[a][b];
 pins(0);tt_x.poll();for(unsigned i=0;i<4;i++){pins(forward[i]);tt_x.poll();assert(tt_x.last_step()==1);}
 puts("PASS production encoder: IRQ accumulation across 1/4/17/400 samples, both directions, reverse, diagonal rejection, saturation, normal poll");
}
"""
with tempfile.TemporaryDirectory() as d:
 t=Path(d);(t/'test.cpp').write_text(pre+s+main)
 subprocess.run(['g++','-std=c++11','-O2','-Wall','-Wextra','-Werror','-I'+str(r/'at90usb1286'),str(t/'test.cpp'),'-o',str(t/'test.exe')],check=True)
 subprocess.run([str(t/'test.exe')],check=True)
