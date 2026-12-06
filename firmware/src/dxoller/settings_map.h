#ifndef DX_SETTINGS_MAP_H
#define DX_SETTINGS_MAP_H
#include <stdint.h>
#include <string.h>
/* V4.7 widget/packet mapping: word 0 release ms, 1 press ms, 2 reverse gap ms, 3 hold ms, 5 button fade ms,
 * 6 button brightness %. Word 12 is DAMPER LEVEL, NOT reverse direction.
 * Other fields are fixed compatibility
 * values; they do not advertise supported physical functionality. */
typedef struct {
  uint8_t press[7], release[7]; /* Beef units: 100 us */
  uint8_t hold_ms, brightness, reverse, reverse_gap_ms, start_counts, reverse_counts, ring_percent;
  uint8_t ring_style,resolution;uint16_t fade_ms;
} dx_mapped_settings;
static inline uint16_t dx_global_debounce(const uint8_t v[7]) {
  uint8_t maximum=0;
  for(uint8_t i=0;i<7;++i) if(v[i]>maximum)maximum=v[i];
  return (maximum+9u)/10u;
}
static inline void dx_settings_words(const dx_mapped_settings *s,uint16_t w[25]) {
  memset(w,0,50);
  w[14]=1; /* key-reactive bar; audio modes excluded */
  w[9]=s->resolution;w[5]=s->fade_ms;w[13]=s->ring_style;
  w[0]=dx_global_debounce(s->release); w[1]=dx_global_debounce(s->press);
  w[3]=s->hold_ms;w[2]=s->reverse_gap_ms;w[6]=s->brightness;w[7]=s->ring_percent;w[12]=9; /* fixed native minimum level; no AVR damper */
  w[10]=s->start_counts;w[15]=s->reverse_counts;w[11]=2; /* fixed unsupported native deadzone selectors */
}
static inline void dx_settings_limits(const dx_mapped_settings *s,uint16_t w[25],uint8_t upper) {
  dx_settings_words(s,w);
  /* Qt range initialization emits a spurious edit for a 0..0 spinbox.
   * Keep the native-looking range for the excluded resistance-hold field;
   * dx_apply_words still rejects every nonzero value (no damper support). */
  w[4]=upper?255:0;
  w[14]=upper?3:0;w[9]=upper?3:0;w[5]=upper?1000:0;w[13]=upper?4:0;
  w[0]=w[1]=upper?16:0;w[3]=upper?255:0;w[6]=w[7]=upper?100:0;w[2]=upper?255:0;w[10]=w[15]=upper?50:0;
}
static inline int dx_apply_words(const dx_mapped_settings *s,const uint16_t w[25],dx_mapped_settings *out) {
  uint16_t before[25];dx_settings_words(s,before);
  for(uint8_t i=0;i<25;++i)
    if(i!=0 && i!=1 && i!=5 && i!=9 && i!=13 && i!=3 && i!=2 && i!=6 && i!=7 && i!=10 && i!=15 && w[i]!=before[i])return 0;
  if(w[9]>3)return 0;
  if(w[5]>1000 || w[13]>4)return 0;
  if(w[10]>50 || w[15]>50)return 0;
  if(w[0]>16 || w[1]>16 || w[3]>255 || w[2]>255 || w[6]>100 || w[7]>100)return 0;
  *out=*s;out->resolution=w[9];out->fade_ms=w[5];out->ring_style=w[13];
  /* Unedited aggregate values preserve all individual/sub-ms settings. */
  if(w[0]!=before[0])for(uint8_t i=0;i<7;++i)out->release[i]=(uint8_t)(w[0]*10);
  if(w[1]!=before[1])for(uint8_t i=0;i<7;++i)out->press[i]=(uint8_t)(w[1]*10);
  out->ring_percent=w[7];
  out->start_counts=w[10];out->reverse_counts=w[15];
  out->hold_ms=(uint8_t)w[3];out->reverse_gap_ms=(uint8_t)w[2];out->brightness=(uint8_t)w[6];
  return 1;
}
#endif
