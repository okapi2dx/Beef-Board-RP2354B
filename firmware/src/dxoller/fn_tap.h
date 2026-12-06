#pragma once
#include <stdint.h>
class DxFnTap {
 bool held=false,drag=false,pulsing=false;uint32_t pulse_time=0;
public:
 void reset(){held=drag=pulsing=false;}
 void update(bool down,bool moving,uint32_t now){
  if(down){if(!held){drag=false;pulsing=false;}held=true;drag|=moving;}
  else if(held){if(!drag){pulsing=true;pulse_time=now;}held=false;drag=false;}
  if(pulsing && uint32_t(now-pulse_time)>=16)pulsing=false;
 }
 bool tap()const{return pulsing;}
 bool dragging()const{return held && drag;}
};
