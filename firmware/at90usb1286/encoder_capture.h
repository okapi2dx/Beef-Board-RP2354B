#pragma once
#include <stdint.h>
// ISR-owned transition capture. Drain both counters atomically from main.
struct EncoderCapture {
  uint8_t previous=0;
  volatile int16_t pending=0;
  volatile uint16_t edges=0;
  void begin(uint8_t ab){previous=ab;pending=0;edges=0;}
  void sample(uint8_t ab){
    static const int8_t delta[16]={0,1,-1,0,-1,0,0,1,1,0,0,-1,0,-1,1,0};
    const int8_t step=delta[(previous<<2)|ab];previous=ab;
    if(!step)return;
    if(edges!=65535u)++edges;
    if((step>0 && pending<32767)||(step<0 && pending>-32767))pending+=step;
  }
};
