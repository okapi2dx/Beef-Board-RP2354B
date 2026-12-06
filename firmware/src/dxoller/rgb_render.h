#pragma once
#include <stdint.h>
struct dx_rgb_hsv {uint16_t h;uint8_t s,v;};
static inline void dx_rgb_pixel(dx_rgb_hsv c,uint8_t out[3]) {
 uint8_t sector=c.h/10923u;uint16_t f=(uint32_t(c.h)*6u)&65535u;
 uint8_t p=uint16_t(c.v)*(255-c.s)/255;
 uint8_t q=uint32_t(c.v)*(65535u-uint32_t(c.s)*f/255)/65535u;
 uint8_t t=uint32_t(c.v)*(65535u-uint32_t(c.s)*(65535u-f)/255)/65535u;
 switch(sector){case 0:out[0]=c.v;out[1]=t;out[2]=p;break;
 case 1:out[0]=q;out[1]=c.v;out[2]=p;break;case 2:out[0]=p;out[1]=c.v;out[2]=t;break;
 case 3:out[0]=p;out[1]=q;out[2]=c.v;break;case 4:out[0]=t;out[1]=p;out[2]=c.v;break;
 default:out[0]=c.v;out[1]=p;out[2]=q;break;}
}
static inline dx_rgb_hsv dx_rgb_effect(uint8_t style,const dx_rgb_hsv colors[2],uint8_t pixel,uint8_t count,uint32_t now,uint16_t phase,bool triggered,int8_t direction=1) {
 dx_rgb_hsv c=colors[0];
 if(style==1){uint16_t t=now%3000u;uint16_t wave=t<1500?t:3000-t;c.v=uint32_t(c.v)*wave/1500;}
 if(style==2){c=colors[direction<0?1:0];if(!triggered)c.v=0;}
 if(style==3){c.h=uint16_t((uint32_t(pixel)*65536u/(count?count:1))+phase);c.s=255;c.v=255;}
 if(style==4){uint16_t f=count>1?uint16_t(pixel)*255/(count-1):0;int32_t delta=int32_t(colors[1].h)-c.h;
 if(delta>32767)delta-=65536;
 if(delta< -32768)delta+=65536;
 c.h=uint16_t(c.h+delta*f/255);c.s=(uint16_t(c.s)*(255-f)+uint16_t(colors[1].s)*f)/255;
 c.v=(uint16_t(c.v)*(255-f)+uint16_t(colors[1].v)*f)/255;}
 return c;
}
