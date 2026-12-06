#pragma once
#include <stdint.h>
// A neutral interval for opposite digital scratch outputs, never axis data.
// Latch a brief opposite movement so a zero hold-time cannot swallow it.
class DxReverseGap {
  int8_t output=0, last=0, pending=0;
  uint32_t released=0;
public:
  void reset() { output=last=pending=0; released=0; }
  int8_t update(int8_t desired,uint32_t now,uint8_t gap) {
    if(!gap) { pending=0;output=desired;last=desired;released=now;return desired; }
    if(pending) {
      if(desired)pending=desired;
      if(uint32_t(now-released)<gap)return 0;
      output=last=pending;pending=0;return output;
    }
    if(output && desired!=output) {last=output;output=0;released=now;}
    if(!desired)return output=0;
    if(desired!=last && last && uint32_t(now-released)<gap) {
      pending=desired;return 0;
    }
    output=last=desired;return output;
  }
};
