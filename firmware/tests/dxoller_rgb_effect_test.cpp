#include "../src/dxoller/rgb_render.h"
#include <assert.h>
int main(){
 dx_rgb_hsv colors[2]={{0,255,255},{43690,255,255}};uint8_t out[3];
 dx_rgb_pixel(colors[0],out);assert(out[0]==255 && out[1]==0 && out[2]==0);
 auto c=dx_rgb_effect(0,colors,0,24,1500,0,false);assert(c.v==255);
 c=dx_rgb_effect(1,colors,0,24,0,0,false);assert(c.v==0);
 c=dx_rgb_effect(1,colors,0,24,1500,0,false);assert(c.v==255);
 c=dx_rgb_effect(2,colors,0,24,1500,0,false);assert(c.v==0);
 c=dx_rgb_effect(2,colors,0,24,1500,0,true);assert(c.v==255);
 auto a=dx_rgb_effect(3,colors,0,24,0,0,true);auto b=dx_rgb_effect(3,colors,12,24,0,0,true);assert(a.h!=b.h);
 a=dx_rgb_effect(4,colors,0,24,0,0,true);b=dx_rgb_effect(4,colors,23,24,0,0,true);
 assert(a.h==colors[0].h && b.h==colors[1].h);
 for(unsigned style=0;style<5;++style)for(unsigned count=0;count<=255;++count)
 for(unsigned pixel=0;pixel<count;++pixel)dx_rgb_pixel(dx_rgb_effect(style,colors,pixel,count,12345,1234,true),out);
}
