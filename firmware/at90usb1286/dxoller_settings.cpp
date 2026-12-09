#if DXOLLER_COMPAT
#if BEEF_DX_RP2354B
#include "rp_dxoller/platform.h"
#include "dxoller_settings.h"
#include "dxoller/rgb_render.h"
#include "dxoller/settings_map.h"
#else
#include "dxoller_usb.h"
#include "dxoller_settings.h"
#include "beef.h"
#include "diagnostics.h"
#include "../src/dxoller/rgb_render.h"
#include "../src/dxoller/settings_map.h"
#endif
#if BEEF_DX_RP2354B
static uint8_t scratch_byte(uint16_t i){return rp_dx_scratch_read(i);}
static void scratch_byte_save(uint16_t i,uint8_t v){rp_dx_scratch_write(i,v);}
#elif defined(__AVR__)
#include <avr/eeprom.h>
static_assert(2+sizeof(config)<=512,"DX scratch record overlaps legacy config");
static_assert(512u+832u<=E2END+1u,"DX settings exceed EEPROM");
static uint8_t scratch_byte(uint16_t i) {return eeprom_read_byte((const uint8_t*)(512u+i));}
static void scratch_byte_save(uint16_t i,uint8_t v) {eeprom_update_byte((uint8_t*)(512u+i),v);}
#else
static uint8_t scratch_memory[832]={255,255,255,255,255,255,255,255,255,255,255};
static uint8_t scratch_byte(uint16_t i) {return scratch_memory[i];}
static void scratch_byte_save(uint16_t i,uint8_t v) {scratch_memory[i]=v;}
#endif
static_assert(sizeof(float)==4,"DXOLLER color protocol requires float32");
// Full-width count, accumulated before the 8-bit game axis wraps.
static uint16_t dxoller_preview_position;
void dxoller_preview_step(int32_t counts){dxoller_preview_position+=counts;}
static bool scratch_loaded,scratch_valid;
static uint8_t scratch_start,scratch_reverse;
static void load_scratch() {
  if(scratch_loaded)return;
  scratch_loaded=true;
  scratch_start=scratch_byte(2);scratch_reverse=scratch_byte(3);
  scratch_valid=scratch_byte(0)==0xd8 && scratch_byte(1)==1 &&
    scratch_start<=50 && scratch_reverse<=50 &&
    scratch_byte(4)==uint8_t(scratch_start^scratch_reverse^0xa5);
}
void dxoller_scratch_counts(uint8_t *start,uint8_t *reverse) {
  load_scratch();
  *start=scratch_valid?scratch_start:current_config.tt_deadzone;
  *reverse=scratch_valid?scratch_reverse:current_config.tt_deadzone;
}
static bool save_scratch(uint8_t start,uint8_t reverse) {
  scratch_byte_save(0,0); // Commit marker last: interrupted saves fall back safely.
  scratch_byte_save(1,1);scratch_byte_save(2,start);scratch_byte_save(3,reverse);
  scratch_byte_save(4,start^reverse^0xa5);scratch_byte_save(0,0xd8);
  scratch_loaded=false;load_scratch();
  return scratch_valid && scratch_start==start && scratch_reverse==reverse;
}
static bool rgb_loaded,rgb_dirty;
static uint8_t rgb_percent=100;
uint8_t dxoller_ring_percent() {
  if(!rgb_loaded) {
    rgb_loaded=true;
    rgb_percent=(scratch_byte(8)==0xd9 && scratch_byte(9)<=100 &&
      scratch_byte(10)==uint8_t(scratch_byte(9)^0x5a))?scratch_byte(9):100;
  }
  return rgb_percent;
}
bool dxoller_rgb_changed() {bool value=rgb_dirty;rgb_dirty=false;return value;}
static bool save_ring_percent(uint8_t percent) {
  scratch_byte_save(8,0);scratch_byte_save(9,percent);
  scratch_byte_save(10,percent^0x5a);scratch_byte_save(8,0xd9);
  rgb_loaded=false;
  const bool saved=dxoller_ring_percent()==percent;
  if(saved)rgb_dirty=true;
  return saved;
}
static bool palette_loaded,style_active;
static uint8_t ring_style;
static float palettes[5][6];
static dx_rgb_hsv render_palettes[5][2];
static void load_palettes() {
 if(palette_loaded)return;
 palette_loaded=true;
 style_active=scratch_byte(16)==0xda && scratch_byte(17)<=4 && scratch_byte(18)==uint8_t(scratch_byte(17)^0x6a);
 ring_style=style_active?scratch_byte(17):0;
 style_active=true; // A DX boot uses the pattern advertised to DXOLLER, including default static.
 for(uint8_t bank=0;bank<5;++bank){uint8_t base=64+bank*26;uint8_t check=0;
  uint8_t raw[24];for(uint8_t i=0;i<24;++i){raw[i]=scratch_byte(base+1+i);check^=raw[i];}
  if(scratch_byte(base)==0xdb && check==scratch_byte(base+25))memcpy(palettes[bank],raw,24);
  else {float defaults[6]={0,1,1,240,1,1};
    if(bank<=1){HSV legacy=bank==0?current_config.tt_static_hsv:current_config.tt_breathing_hsv;
      const uint16_t anchors[7]={0,64,96,128,160,208,256};uint8_t sector=0;
      while(sector<5 && legacy.h>=anchors[sector+1])++sector;
      defaults[0]=sector*60+float(legacy.h-anchors[sector])*60/(anchors[sector+1]-anchors[sector]);
      defaults[1]=float(legacy.s)/255;defaults[2]=float(legacy.v)/255;}
    memcpy(palettes[bank],defaults,24);}
  bool valid=true;for(uint8_t i=0;i<6;++i)valid&=palettes[bank][i]>=0 && palettes[bank][i]<=(i%3==0?360:1);
  if(!valid){float defaults[6]={0,1,1,240,1,1};memcpy(palettes[bank],defaults,24);}
  for(uint8_t i=0;i<2;++i){const float *c=palettes[bank]+3*i;
   render_palettes[bank][i]={uint16_t(c[0]*65535.0f/360.0f),uint8_t(c[1]*255),uint8_t(c[2]*255)};}

 }
}
static void save_style(uint8_t style) {
 scratch_byte_save(16,0);scratch_byte_save(17,style);scratch_byte_save(18,style^0x6a);scratch_byte_save(16,0xda);
 palette_loaded=false;load_palettes();rgb_dirty=true;
}
bool dxoller_rgb_render(uint8_t pixel,uint8_t count,uint32_t now,int8_t motion,uint8_t out[3]) {
 if(!dxoller_ring_enabled()){memset(out,0,3);return true;}
 load_palettes();
 if(!style_active && !dxoller_local_word(13))return false;
 const uint8_t style=dxoller_effective_word(13,ring_style);
 static uint32_t last_motion,last_phase;static uint16_t phase;static bool moved;static int8_t direction=1;
 if(motion){direction=motion;last_motion=now;moved=true;phase+=int32_t(motion)*uint32_t(now-last_phase)*64u;}
 last_phase=now;
 dx_rgb_pixel(dx_rgb_effect(style,render_palettes[style],pixel,count,now,phase,moved && uint32_t(now-last_motion)<200,direction),out);return true;
}
static bool resolution_loaded;static uint8_t resolution_value;
uint8_t dxoller_resolution() {
 if(!resolution_loaded){resolution_loaded=true;
  const uint8_t value=scratch_byte(21);
  resolution_value=scratch_byte(20)==0xdc && value<=3 && scratch_byte(22)==uint8_t(value^0x3c)?value:0;}
 return resolution_value;
}
static bool save_resolution(uint8_t resolution) {
 scratch_byte_save(20,0);scratch_byte_save(21,resolution);scratch_byte_save(22,resolution^0x3c);scratch_byte_save(20,0xdc);
 resolution_loaded=false;return dxoller_resolution()==resolution;
}
static bool lighting_loaded,lighting_awake=true;
static uint8_t lighting_flags[3]={0,1,1};
static void load_lighting() {
 if(lighting_loaded)return;
 lighting_loaded=true;
 uint8_t a=scratch_byte(25),b=scratch_byte(26),c=scratch_byte(27);
 if(scratch_byte(24)==0xde && a<=3 && b<=1 && c<=1 && scratch_byte(28)==uint8_t(a^b^c^0xaa)){
 lighting_flags[0]=a;lighting_flags[1]=b;lighting_flags[2]=c;}
}
void dxoller_lighting_activity(uint32_t now,uint16_t buttons,uint32_t transitions) {
 load_lighting();static uint16_t previous_buttons;static uint32_t previous_transitions,last_active;
 if(buttons!=previous_buttons || transitions!=previous_transitions){last_active=now;previous_buttons=buttons;previous_transitions=transitions;}
 uint32_t minutes=lighting_flags[0]==1?1:lighting_flags[0]==2?5:10;
 bool next=!lighting_flags[0] || uint32_t(now-last_active)<minutes*60000u;
 if(next!=lighting_awake)rgb_dirty=true;
 lighting_awake=next;
}
bool dxoller_ring_enabled(){load_lighting();return lighting_flags[1] && lighting_awake;}
bool dxoller_buttons_enabled(){load_lighting();return lighting_flags[2] && lighting_awake;}
static bool hid_options_loaded;
static uint8_t hid_options[4]={0,0,1,0};
void dxoller_hid_options(uint8_t out[4]) {
 if(!hid_options_loaded){hid_options_loaded=true;uint8_t check=0;
  for(uint8_t i=0;i<4;++i)check^=scratch_byte(33+i);
  bool valid=scratch_byte(32)==0xdf && scratch_byte(37)==check;
  for(uint8_t i=0;i<4;++i)valid&=scratch_byte(33+i)<=1;
  if(valid)for(uint8_t i=0;i<4;++i)hid_options[i]=scratch_byte(33+i);
 }
 memcpy(out,hid_options,4);
}
static bool keyboard_options_loaded;
static uint8_t keyboard_options[3]={1,0,0};
void dxoller_keyboard_options(uint8_t out[3]) {
 if(!keyboard_options_loaded){keyboard_options_loaded=true;uint8_t a=scratch_byte(45),b=scratch_byte(46),c=scratch_byte(47);
 if(scratch_byte(44)==0xe1 && a<=1 && b<=1 && c<=1 && scratch_byte(48)==uint8_t(a^b^c^0x29)){
 keyboard_options[0]=a;keyboard_options[1]=b;keyboard_options[2]=c;}}
 memcpy(out,keyboard_options,3);
}
static bool logical_mode_loaded;
static uint8_t logical_mode;
uint8_t dxoller_run_mode() {
 if(!logical_mode_loaded){logical_mode_loaded=true;
 logical_mode=scratch_byte(40)==0xe0 && scratch_byte(41)>=1 && scratch_byte(41)<=4 && scratch_byte(42)==uint8_t(scratch_byte(41)^0x42)?scratch_byte(41):0;}
 bool keyboard=current_config.iidx_input_mode==InputMode::Keyboard;
 if(logical_mode && ((logical_mode==2 || logical_mode==4)==keyboard))return logical_mode;
 return keyboard?4:1;
}
static bool lr2_loaded;static uint8_t lr2_options[4]={0x29,0x28,1,1};
void dxoller_lr2_options(uint8_t out[4]) {
 if(!lr2_loaded){lr2_loaded=true;uint8_t check=0;for(uint8_t i=0;i<4;++i)check^=scratch_byte(51+i);
  if(scratch_byte(50)==0xe2 && scratch_byte(55)==check && scratch_byte(53)<=1 && scratch_byte(54)<=1)
    for(uint8_t i=0;i<4;++i)lr2_options[i]=scratch_byte(51+i);}
 memcpy(out,lr2_options,4);
}
static bool beatoraja_loaded;static uint8_t beatoraja_options[5]={0x29,0x28,0,0,1};
void dxoller_beatoraja_options(uint8_t out[5]) {
 if(!beatoraja_loaded){beatoraja_loaded=true;uint8_t check=0;for(uint8_t i=0;i<5;++i)check^=scratch_byte(201+i);
  if(scratch_byte(200)==0xe4 && scratch_byte(206)==check && scratch_byte(203)<=1 && scratch_byte(204)<=1 && scratch_byte(205)<=1)
    for(uint8_t i=0;i<5;++i)beatoraja_options[i]=scratch_byte(201+i);}
 memcpy(out,beatoraja_options,5);
}
bool dxoller_digital_tt() {
 const uint8_t mode=dxoller_run_mode();
 if(mode==2 || mode==4)return true;
 if(mode==3){uint8_t options[5];dxoller_beatoraja_options(options);return !options[4];}
 return false;
}
static bool hid_fn_loaded;static uint8_t hid_fn_values[2];
static void hid_fn_keys(uint8_t out[2]) {
 if(!hid_fn_loaded){hid_fn_loaded=true;hid_fn_values[0]=hid_fn_values[1]=0;
 if(scratch_byte(58)==0xe3 && scratch_byte(61)==uint8_t(scratch_byte(59)^scratch_byte(60)^0x9a)){
 hid_fn_values[0]=scratch_byte(59);hid_fn_values[1]=scratch_byte(60);}}
 memcpy(out,hid_fn_values,2);
}
void dxoller_fn_keys(uint8_t out[2]) {
 if(dxoller_run_mode()==3){uint8_t options[5];dxoller_beatoraja_options(options);memcpy(out,options,2);return;}
 hid_fn_keys(out);
}
static bool role_loaded;static uint8_t board_role;
static uint8_t dxoller_role() {
 if(!role_loaded){role_loaded=true;board_role=scratch_byte(210)==0xe5 && scratch_byte(211)<=1 && scratch_byte(212)==uint8_t(scratch_byte(211)^0x51)?scratch_byte(211):0;}
 return board_role;
}
static bool bar_loaded;static float bar_palette[6];static dx_rgb_hsv bar_colors[2];
static void load_bar_palette() {
 if(bar_loaded)return;
 bar_loaded=true;uint8_t raw[24],check=0;for(uint8_t i=0;i<24;++i){raw[i]=scratch_byte(801+i);check^=raw[i];}
 if(scratch_byte(800)==0xe6 && scratch_byte(825)==check)memcpy(bar_palette,raw,24);
 else{float colors[6]={180,1,1,330,1,1};memcpy(bar_palette,colors,24);}
 bool valid=true;for(uint8_t i=0;i<6;++i)valid&=bar_palette[i]>=0 && bar_palette[i]<=(i%3==0?360:1);
 if(!valid){float colors[6]={180,1,1,330,1,1};memcpy(bar_palette,colors,24);}
 for(uint8_t i=0;i<2;++i){float *c=bar_palette+3*i;bar_colors[i]={uint16_t(c[0]*65535.0f/360),uint8_t(c[1]*255),uint8_t(c[2]*255)};}
}
static uint16_t bar_render_previous;
static uint32_t bar_last_key;
static bool bar_triggered;
void dxoller_bar_press(uint32_t now){bar_last_key=now;bar_triggered=true;}
void dxoller_bar_render(uint8_t pixel,uint8_t count,uint32_t now,uint16_t buttons,uint8_t out[3]) {
 load_bar_palette();
 buttons&=0x7ff; // Physical keys only: scratch direction bits must not retrigger the bar.
 if(buttons&~bar_render_previous){dxoller_bar_press(now);}
 bar_render_previous=buttons;
 uint32_t elapsed=now-bar_last_key;
 if(!lighting_awake || !bar_triggered || elapsed>=500){memset(out,0,3);return;}
 dx_rgb_hsv color=dx_rgb_effect(4,bar_colors,pixel,count,now,0,true);
 uint16_t center=count/2;uint16_t distance=pixel>center?pixel-center:center-pixel;
 uint16_t reach=uint32_t(elapsed)*(center+2)/350;
 uint8_t level=distance>=reach && distance<=reach+2?uint32_t(500-elapsed)*255/500:0;
 color.v=uint16_t(color.v)*level/255;dx_rgb_pixel(color,out);
}
static bool start_swap_loaded;static bool start_swap;
bool dxoller_start_swap() {
 if(!start_swap_loaded){start_swap_loaded=true;start_swap=scratch_byte(220)==0xe7 && scratch_byte(221)<=1 && scratch_byte(222)==uint8_t(scratch_byte(221)^0x72)?scratch_byte(221):0;}
 return start_swap;
}
static dx_mapped_settings snapshot() {
  dx_mapped_settings s;memset(&s,0,sizeof(s));
  memcpy(s.press,current_config.iidx_keys.button_debounce,7);
  memcpy(s.release,current_config.sdvx_keys.button_release_debounce,7);
  s.hold_ms=current_config.tt_sustain_ms;s.brightness=current_config.button_led_brightness;
  s.reverse_gap_ms=current_config.sdvx_keys.padding[3]==0xd7?current_config.sdvx_keys.padding[2]:0;
  dxoller_scratch_counts(&s.start_counts,&s.reverse_counts);
  s.ring_percent=dxoller_ring_percent();load_palettes();s.ring_style=ring_style;
  s.fade_ms=current_config.button_led_fade_ms_extended;s.resolution=dxoller_resolution();
  s.reverse=current_config.reverse_tt;return s;
}
static bool profiles_loaded;
static uint16_t mode_words[6][25];static uint8_t mode_global[6][25];
static void load_profiles() {
 if(profiles_loaded)return;
 profiles_loaded=true;dx_mapped_settings state=snapshot();uint16_t defaults[25];dx_settings_words(&state,defaults);
 for(uint8_t mode=0;mode<6;++mode){uint16_t base=256+uint16_t(mode)*78;uint8_t raw[75],check=0;
  for(uint8_t i=0;i<75;++i){raw[i]=scratch_byte(base+1+i);check^=raw[i];}
  bool valid=scratch_byte(base)==0xe8 && scratch_byte(base+76)==check;
  for(uint8_t i=50;i<75;++i)valid&=raw[i]<=1;
  if(valid){uint16_t values[25];memcpy(values,raw,50);dx_mapped_settings mapped;
    valid=dx_apply_words(&state,values,&mapped);}
  if(valid){memcpy(mode_words[mode],raw,50);memcpy(mode_global[mode],raw+50,25);}
  else{memcpy(mode_words[mode],defaults,50);memset(mode_global[mode],1,25);}
 }
}
static void save_profile(uint8_t mode) {
 uint8_t raw[75],check=0;memcpy(raw,mode_words[mode],50);memcpy(raw+50,mode_global[mode],25);
 uint16_t base=256+uint16_t(mode)*78;scratch_byte_save(base,0);
 for(uint8_t i=0;i<75;++i){scratch_byte_save(base+1+i,raw[i]);check^=raw[i];}
 scratch_byte_save(base+76,check);scratch_byte_save(base,0xe8);
 rgb_dirty=true;
}
uint16_t dxoller_effective_word(uint8_t index,uint16_t global) {
 load_profiles();uint8_t mode=dxoller_run_mode();
 return mode_global[mode][index]?global:mode_words[mode][index];
}
bool dxoller_local_word(uint8_t index) {
 load_profiles();uint8_t mode=dxoller_run_mode();
 return !mode_global[mode][index];
}
void dxoller_input_config(config *effective) {
 effective->digital_tt=dxoller_digital_tt();
#if !BEEF_DX_RP2354B
  // DXOLLER has no saved axis-delay control. Keep mouse/wheel and joystick
  // movement synchronized, independent of Beefconfig-only axis delay.
  effective->tt_delay_ms=0;
#endif
 uint16_t press=dxoller_effective_word(1,dx_global_debounce(effective->iidx_keys.button_debounce));
 uint16_t release=dxoller_effective_word(0,dx_global_debounce(effective->sdvx_keys.button_release_debounce));
 uint8_t mode=dxoller_run_mode();
 if(!mode_global[mode][1])memset(effective->iidx_keys.button_debounce,uint8_t(press*10),7);
 if(!mode_global[mode][0])memset(effective->sdvx_keys.button_release_debounce,uint8_t(release*10),7);
 effective->tt_sustain_ms=dxoller_effective_word(3,effective->tt_sustain_ms);
 effective->sdvx_keys.padding[2]=dxoller_effective_word(2,effective->sdvx_keys.padding[3]==0xd7?effective->sdvx_keys.padding[2]:0);
 effective->sdvx_keys.padding[3]=0xd7;
}
#if BEEF_DX_RP2354B
void dxoller_settings_reload(){
 scratch_loaded=rgb_loaded=palette_loaded=resolution_loaded=lighting_loaded=hid_options_loaded=keyboard_options_loaded=logical_mode_loaded=lr2_loaded=beatoraja_loaded=hid_fn_loaded=role_loaded=bar_loaded=start_swap_loaded=profiles_loaded=false;
 const uint8_t h[4]={0,0,1,0},k[3]={1,0,0},l[4]={0x29,0x28,1,1},b[5]={0x29,0x28,0,0,1};
 memcpy(hid_options,h,4);memcpy(keyboard_options,k,3);memcpy(lr2_options,l,4);memcpy(beatoraja_options,b,5);
 lighting_flags[0]=0;lighting_flags[1]=lighting_flags[2]=1;rgb_dirty=true;
}
#endif
static int read_settings(void *,uint16_t w[25]) {
  dx_mapped_settings s=snapshot();dx_settings_words(&s,w);return 1;
}
static bool save_config_checked(const config &next) {
 if(memcmp(&next,&current_config,sizeof(next)))config_save(next);
 return !memcmp(&next,&current_config,sizeof(next));
}
static int write_settings(void *,const uint16_t w[25]) {
  dx_mapped_settings before=snapshot(),after;
  if(!dx_apply_words(&before,w,&after))return 0;
  if(!memcmp(&before,&after,sizeof(before)))return 1;
  config next=current_config;
  memcpy(next.iidx_keys.button_debounce,after.press,7);
  memcpy(next.sdvx_keys.button_release_debounce,after.release,7);
  next.tt_sustain_ms=after.hold_ms;next.button_led_brightness=after.brightness;
  next.reverse_tt=after.reverse;
  next.button_led_fade_ms_extended=after.fade_ms;
  if(after.reverse_gap_ms!=before.reverse_gap_ms) {
    next.sdvx_keys.padding[2]=after.reverse_gap_ms;
    next.sdvx_keys.padding[3]=0xd7;
  }
  if(memcmp(&next,&current_config,sizeof(next)))config_save(next);
  config expected=next;
  if(memcmp(&expected,&current_config,sizeof(expected)))return 0;
  if((after.start_counts!=before.start_counts || after.reverse_counts!=before.reverse_counts) &&
     !save_scratch(after.start_counts,after.reverse_counts))return 0;
  if(after.ring_percent!=before.ring_percent && !save_ring_percent(after.ring_percent))return 0;
  if(after.ring_style!=before.ring_style)save_style(after.ring_style);
  if(after.resolution!=before.resolution)save_resolution(after.resolution);
  dx_mapped_settings saved=snapshot();
  return !memcmp(&saved,&after,sizeof(saved));
}
dx_result dxoller_settings_exchange(dx_session *s,const uint8_t request[64],uint8_t response[64]) {
  uint8_t p[64],out[64]={0};dx_result r=dx_decode(s,request,64,p);
  if(r!=DX_OK)return r;
  if(!s->established)return DX_NO_SESSION;
  if(p[1]==0x15) {
    /* V4.7 live poll is an explicit PLAINTEXT exception. Returning the usual
     * encrypted error here makes the app abandon an otherwise valid link.
     * Native payload is 48 bytes (0xae94); confirmed physical keys, role,
     * axes and lighting flags are populated. */
    if(p[0]!=9 || memcmp(p+3,"XXCCVBN",7))return DX_BAD_ARGUMENT;
    out[0]=50;out[1]=0x15;out[2]=p[2];
    /* V4.7 0x62e60 reads seven bytes at object+0x30; payload
     * starts at object+0x2e. Show physical B1-B7 before remapping. */
    const uint16_t pressed=button_state;
    for(uint8_t i=0;i<7;++i)out[5+i]=(pressed>>i)&1;
    out[3]=(pressed>>7)&1;out[4]=(pressed>>8)&1;
    out[12]=(pressed>>9)&1;out[13]=(pressed>>10)&1;
    /* V4.9 wheel preview reads payload[22] (host object +0x44).
     * Match the scaled output position, not the pre-resolution encoder. */
    out[25]=diagnostics.output_position;out[26]=diagnostics.direction!=0;
    out[23]=dxoller_role();
    uint8_t options[4];dxoller_hid_options(options);
    if(dxoller_run_mode()==3){uint8_t beatoraja[5];dxoller_beatoraja_options(beatoraja);options[0]=beatoraja[2];options[1]=beatoraja[3];}
    if(dxoller_run_mode()==4){uint8_t keyboard[3];dxoller_keyboard_options(keyboard);options[0]=keyboard[1];options[1]=keyboard[2];}
    const bool neutral=(dxoller_run_mode()==1 || dxoller_run_mode()==3) && dxoller_digital_tt();
    uint8_t position=neutral?127:options[1]?uint8_t(255-diagnostics.output_position):diagnostics.output_position;
    out[27]=options[0]?127:position;
    // V4.9 object+0x47/+0x48 = packet[28]/[29], big-endian
    // 16-bit turntable preview, NOT the two gamepad X/Y axes.
    uint16_t preview=dxoller_preview_position;
    if(options[1])preview=uint16_t(65535u-preview);
    out[28]=preview>>8;out[29]=preview;
    load_lighting();out[42]=lighting_flags[1];out[43]=lighting_flags[2];
    out[63]=dx_checksum(out+1,out[0]);memcpy(response,out,64);return DX_OK;
  }
  // Native V4.9 ThreadSetDefault uses 0x1b + one group byte. Keep
  // the old prototype's payload-bearing 0x11 alias; native 0x11 without
  // a payload is the commit barrier (writes here are already persistent).
  const bool reset_command=p[1]==0x1b || p[1]==0x11;
  if(p[1]==0x11 && p[0]==2){
    out[0]=2;out[1]=p[1];out[2]=p[2];out[63]=dx_checksum(out+1,2);
    for(uint8_t i=0;i<64;i+=16)AES_ECB_encrypt(&s->cipher,out+i);
    memcpy(response,out,64);return DX_OK;
  }
  if(reset_command && p[0]==3 && p[3]==0xff){
    const uint8_t groups[9]={8,9,10,1,2,3,4,5,6};
    for(uint8_t group:groups){uint8_t inner[64]={0},answer[64];inner[0]=3;inner[1]=p[1];inner[2]=p[2];inner[3]=group;
      inner[63]=dx_checksum(inner+1,3);for(uint8_t i=0;i<64;i+=16)AES_ECB_encrypt(&s->cipher,inner+i);
      if(dxoller_settings_exchange(s,inner,answer)!=DX_OK || dx_decode(s,answer,64,answer)!=DX_OK || answer[1]!=p[1])
        return dx_settings_exchange(s,request,64,nullptr,response);}
    scratch_byte_save(24,0);lighting_flags[0]=0;lighting_flags[1]=lighting_flags[2]=1;lighting_loaded=false;lighting_awake=true;
    scratch_byte_save(210,0);role_loaded=false;rgb_dirty=true;
    out[0]=2;out[1]=p[1];out[2]=p[2];out[63]=dx_checksum(out+1,2);
    for(uint8_t i=0;i<64;i+=16)AES_ECB_encrypt(&s->cipher,out+i);
    memcpy(response,out,64);return DX_OK;
  }
  if(p[1]==0x13 && p[0]==4 && p[3]==1 && p[4]<=1){
    scratch_byte_save(210,0);scratch_byte_save(211,p[4]);scratch_byte_save(212,p[4]^0x51);scratch_byte_save(210,0xe5);role_loaded=false;
    out[0]=3;out[1]=0x13;out[2]=p[2];out[3]=1;out[63]=dx_checksum(out+1,3);
    for(uint8_t i=0;i<64;i+=16)AES_ECB_encrypt(&s->cipher,out+i);
    memcpy(response,out,64);return DX_OK;
  }
  if(reset_command && p[0]==3 && (p[3]==8 || p[3]==9 || p[3]==10 || (p[3]>=1 && p[3]<=6))) {
    const uint8_t group=p[3];
    if(group<=6){load_profiles();uint8_t mode=group-1;dx_mapped_settings defaults=snapshot();
      // An invalid profile record means all-global defaults on cold boot.
      // Avoid rewriting 75 payload bytes per mode during an all-reset: that
      // exceeds the host's read timeout on AVR EEPROM.
      const uint16_t base=256+uint16_t(mode)*78;scratch_byte_save(base,0);
      if(scratch_byte(base)!=0)return dx_settings_exchange(s,request,64,nullptr,response);
      dx_settings_words(&defaults,mode_words[mode]);memset(mode_global[mode],1,25);rgb_dirty=true;
      if(mode==1){scratch_byte_save(32,0);scratch_byte_save(58,0);hid_fn_loaded=false;scratch_byte_save(220,0);start_swap_loaded=false;uint8_t values[4]={0,0,1,0};memcpy(hid_options,values,4);hid_options_loaded=false;}
      if(mode==2){scratch_byte_save(50,0);uint8_t values[4]={0x29,0x28,1,1};memcpy(lr2_options,values,4);lr2_loaded=false;}
      if(mode==3){scratch_byte_save(200,0);uint8_t values[5]={0x29,0x28,0,0,1};memcpy(beatoraja_options,values,5);beatoraja_loaded=false;
        if(dxoller_run_mode()==3){config next=current_config;next.digital_tt=false;
          if(!save_config_checked(next))return dx_settings_exchange(s,request,64,nullptr,response);}}
      if(mode==4){scratch_byte_save(44,0);uint8_t values[3]={1,0,0};memcpy(keyboard_options,values,3);keyboard_options_loaded=false;
        const uint8_t keys[13]={0x16,7,9,44,13,14,15,30,31,32,33,81,82};config next=current_config;memcpy(next.iidx_keys.key_codes,keys,13);if(!save_config_checked(next))return dx_settings_exchange(s,request,64,nullptr,response);}

    }else if(group==8){config next=current_config;memset(next.iidx_keys.button_debounce,100,7);memset(next.sdvx_keys.button_release_debounce,30,7);
      next.button_led_fade_ms_extended=200;if(!save_config_checked(next))return dx_settings_exchange(s,request,64,nullptr,response);
    }else if(group==9){config next=current_config;next.tt_sustain_ms=50;next.sdvx_keys.padding[2]=0;next.sdvx_keys.padding[3]=0xd7;if(!save_config_checked(next))return dx_settings_exchange(s,request,64,nullptr,response);
      if(!save_scratch(6,4))return dx_settings_exchange(s,request,64,nullptr,response);
      if(!save_resolution(2))return dx_settings_exchange(s,request,64,nullptr,response);
    }else{config next=current_config;next.button_led_brightness=100;
      if(!save_config_checked(next) || !save_ring_percent(100))return dx_settings_exchange(s,request,64,nullptr,response);
      save_style(0);
      for(uint8_t bank=0;bank<5;++bank)scratch_byte_save(64+bank*26,0);
      palette_loaded=false;load_palettes();scratch_byte_save(800,0);bar_loaded=false;load_bar_palette();
    }
    out[0]=2;out[1]=p[1];out[2]=p[2];out[63]=dx_checksum(out+1,out[0]);
    for(uint8_t i=0;i<64;i+=16)AES_ECB_encrypt(&s->cipher,out+i);
    memcpy(response,out,64);return DX_OK;
  }
  if(p[1]==0x1c && ((p[0]==3 && p[3]==0)||(p[0]==6 && p[3]==1))) {
    load_lighting();
    if(p[3]==1){if(p[4]>3 || p[5]>1 || p[6]>1)return dx_settings_exchange(s,request,64,nullptr,response);
      if(memcmp(lighting_flags,p+4,3)){scratch_byte_save(24,0);
        for(uint8_t i=0;i<3;++i)scratch_byte_save(25+i,p[4+i]);
        scratch_byte_save(28,p[4]^p[5]^p[6]^0xaa);scratch_byte_save(24,0xde);
        lighting_loaded=false;load_lighting();rgb_dirty=true;}
    }
    out[0]=p[3]==1?2:5;out[1]=0x1c;out[2]=p[2];memcpy(out+3,lighting_flags,3);out[63]=dx_checksum(out+1,out[0]);
    for(uint8_t i=0;i<64;i+=16)AES_ECB_encrypt(&s->cipher,out+i);
    memcpy(response,out,64);return DX_OK;
  }
  if(p[1]==0x12 && p[0]==4 && p[3]==1 && (p[4]>=1 && p[4]<=4)) {
    config next=current_config;next.iidx_input_mode=(p[4]==2 || p[4]==4)?InputMode::Keyboard:InputMode::Joystick;
    next.digital_tt=p[4]==2 || p[4]==4;
    if(p[4]==3){uint8_t options[5];dxoller_beatoraja_options(options);next.digital_tt=!options[4];}
    if(!save_config_checked(next))return dx_settings_exchange(s,request,64,nullptr,response);
    if(!logical_mode_loaded)dxoller_run_mode();
    if(logical_mode!=p[4]){scratch_byte_save(40,0);scratch_byte_save(41,p[4]);scratch_byte_save(42,p[4]^0x42);scratch_byte_save(40,0xe0);logical_mode_loaded=false;}
    out[0]=3;out[1]=0x12;out[2]=p[2];out[3]=1;out[63]=dx_checksum(out+1,out[0]);
    for(uint8_t i=0;i<64;i+=16)AES_ECB_encrypt(&s->cipher,out+i);
    memcpy(response,out,64);return DX_OK;
  }
  if(p[1]==0x21 && ((p[0]>=3 && p[0]<=4 && p[3]==0)||(p[0]==27 && p[3]==1))){
    load_bar_palette();
    if(p[3]==1){float values[6];memcpy(values,p+4,24);
      for(uint8_t color=0;color<2;++color){float *c=values+3*color;
        if(!(c[1]>=0 && c[1]<=1 && c[2]>=0 && c[2]<=1))return dx_settings_exchange(s,request,64,nullptr,response);
        if(c[0]==-1 && (c[1]==0 || c[2]==0))c[0]=0;
        if(!(c[0]>=0 && c[0]<=360))return dx_settings_exchange(s,request,64,nullptr,response);}
      if(memcmp(values,bar_palette,24)){scratch_byte_save(800,0);uint8_t check=0;
        for(uint8_t i=0;i<24;++i){uint8_t v=reinterpret_cast<uint8_t*>(values)[i];scratch_byte_save(801+i,v);check^=v;}
        scratch_byte_save(825,check);scratch_byte_save(800,0xe6);bar_loaded=false;load_bar_palette();
        if(memcmp(values,bar_palette,24))return dx_settings_exchange(s,request,64,nullptr,response);
        rgb_dirty=true;}
      out[0]=3;out[3]=1;
    }else{out[0]=27;memcpy(out+4,bar_palette,24);}
    out[1]=0x21;out[2]=p[2];out[63]=dx_checksum(out+1,out[0]);
    for(uint8_t i=0;i<64;i+=16)AES_ECB_encrypt(&s->cipher,out+i);
    memcpy(response,out,64);return DX_OK;
  }
  if(p[1]==0x19 && p[4]==3 && ((p[0]==4 && p[3]==0)||(p[0]==54 && p[3]==1))) {
    uint8_t options[5];dxoller_beatoraja_options(options);
    if(p[3]==1){for(uint8_t i=2;i<50;++i)if((i==2 || i==3 || i==9)?p[5+i]>2:p[5+i]!=0)return dx_settings_exchange(s,request,64,nullptr,response);
      uint8_t next[5]={p[5],p[6],uint8_t(p[7]!=0),uint8_t(p[8]!=0),uint8_t(p[14]!=0)};
      if(memcmp(next,options,5)){scratch_byte_save(200,0);uint8_t check=0;for(uint8_t i=0;i<5;++i){scratch_byte_save(201+i,next[i]);check^=next[i];}
        scratch_byte_save(206,check);scratch_byte_save(200,0xe4);beatoraja_loaded=false;dxoller_beatoraja_options(options);}
      if(dxoller_run_mode()==3){config next=current_config;next.digital_tt=!options[4];if(!save_config_checked(next))return dx_settings_exchange(s,request,64,nullptr,response);}
      out[0]=3;out[3]=1;
    }else{out[0]=53;memcpy(out+4,options,4);out[13]=options[4];}
    out[1]=0x19;out[2]=p[2];out[63]=dx_checksum(out+1,out[0]);
    for(uint8_t i=0;i<64;i+=16)AES_ECB_encrypt(&s->cipher,out+i);
    memcpy(response,out,64);return DX_OK;
  }
  if(p[1]==0x19 && p[4]==2 && ((p[0]==4 && p[3]==0)||(p[0]==54 && p[3]==1))) {
    uint8_t options[4];dxoller_lr2_options(options);
    if(p[3]==1){for(uint8_t i=2;i<50;++i)if((i==7 || i==8)?p[5+i]>2:p[5+i]!=0)return dx_settings_exchange(s,request,64,nullptr,response);
      uint8_t next[4]={p[5],p[6],uint8_t(p[12]!=0),uint8_t(p[13]!=0)};
      if(memcmp(next,options,4)){scratch_byte_save(50,0);uint8_t check=0;
      for(uint8_t i=0;i<4;++i){scratch_byte_save(51+i,next[i]);check^=next[i];}
      scratch_byte_save(55,check);scratch_byte_save(50,0xe2);lr2_loaded=false;dxoller_lr2_options(options);}
      out[0]=3;out[3]=1;
    }else{out[0]=53;out[4]=options[0];out[5]=options[1];out[11]=options[2];out[12]=options[3];}
    out[1]=0x19;out[2]=p[2];out[63]=dx_checksum(out+1,out[0]);
    for(uint8_t i=0;i<64;i+=16)AES_ECB_encrypt(&s->cipher,out+i);
    memcpy(response,out,64);return DX_OK;
  }
  if(p[1]==0x19 && p[4]==1 && ((p[0]==4 && p[3]==0)||(p[0]==54 && p[3]==1))) {
    uint8_t options[4];dxoller_hid_options(options);
    uint8_t layout[50]={0};uint8_t fn[2];hid_fn_keys(fn);memcpy(layout,fn,2);layout[10]=dxoller_start_swap();layout[2]=options[0];layout[3]=options[1];layout[5]=options[2];layout[6]=options[3];
    if(p[3]==1){for(uint8_t i=0;i<50;++i){bool supported=i==2 || i==3 || i==5 || i==6 || i==10;
        if(i<2)continue;
        if((supported && p[5+i]>2)||(!supported && p[5+i]!=layout[i]))return dx_settings_exchange(s,request,64,nullptr,response);}
      if(p[5]!=layout[0] || p[6]!=layout[1]){scratch_byte_save(58,0);scratch_byte_save(59,p[5]);scratch_byte_save(60,p[6]);scratch_byte_save(61,p[5]^p[6]^0x9a);scratch_byte_save(58,0xe3);hid_fn_loaded=false;}
      if(bool(p[15]!=0)!=dxoller_start_swap()){scratch_byte_save(220,0);scratch_byte_save(221,p[15]!=0);scratch_byte_save(222,uint8_t(p[15]!=0)^0x72);scratch_byte_save(220,0xe7);start_swap_loaded=false;}
      uint8_t next[4]={uint8_t(p[7]!=0),uint8_t(p[8]!=0),uint8_t(p[10]!=0),uint8_t(p[11]!=0)};
      if(memcmp(next,options,4)){scratch_byte_save(32,0);uint8_t check=0;
        for(uint8_t i=0;i<4;++i){scratch_byte_save(33+i,next[i]);check^=next[i];}
        scratch_byte_save(37,check);scratch_byte_save(32,0xdf);hid_options_loaded=false;dxoller_hid_options(options);rgb_dirty=true;}
      out[0]=3;out[3]=1;
    }else{out[0]=53;memcpy(out+4,layout,50);}
    out[1]=0x19;out[2]=p[2];out[63]=dx_checksum(out+1,out[0]);
    for(uint8_t i=0;i<64;i+=16)AES_ECB_encrypt(&s->cipher,out+i);
    memcpy(response,out,64);return DX_OK;
  }
  if(p[1]==0x19 && p[4]==4 && ((p[0]==4 && p[3]==0)||(p[0]==54 && p[3]==1))) {
    static const uint8_t physical[14]={0,1,2,3,4,5,6,7,8,255,12,11,9,10};
    uint8_t options[3];dxoller_keyboard_options(options);
    if(p[3]==1){
      for(uint8_t i=14;i<50;++i)if((i<23 || i>25) && p[5+i])return dx_settings_exchange(s,request,64,nullptr,response);
      if(p[14] || p[28]>2 || p[29]>2 || p[30]>2)return dx_settings_exchange(s,request,64,nullptr,response);
      config next=current_config;for(uint8_t i=0;i<14;++i)if(physical[i]!=255)next.iidx_keys.key_codes[physical[i]]=p[5+i];
      if(memcmp(&next,&current_config,sizeof(next)))config_save(next);
      if(memcmp(&next,&current_config,sizeof(next)))return dx_settings_exchange(s,request,64,nullptr,response);
      uint8_t next_options[3]={uint8_t(p[28]!=0),uint8_t(p[29]!=0),uint8_t(p[30]!=0)};
      if(memcmp(next_options,options,3)){scratch_byte_save(44,0);for(uint8_t i=0;i<3;++i)scratch_byte_save(45+i,next_options[i]);
        scratch_byte_save(48,next_options[0]^next_options[1]^next_options[2]^0x29);scratch_byte_save(44,0xe1);
        keyboard_options_loaded=false;dxoller_keyboard_options(options);}
      out[0]=3;out[3]=1;
    }else {out[0]=53;for(uint8_t i=0;i<14;++i)if(physical[i]!=255)out[4+i]=current_config.iidx_keys.key_codes[physical[i]];
      memcpy(out+27,options,3);}
    out[1]=0x19;out[2]=p[2];out[63]=dx_checksum(out+1,out[0]);
    for(uint8_t i=0;i<64;i+=16)AES_ECB_encrypt(&s->cipher,out+i);
    memcpy(response,out,64);return DX_OK;
  }
  if(p[1]==0x1a && p[4]<5 && ((p[0]==4 && p[3]==0)||(p[0]==28 && p[3]==1))) {
    load_palettes();uint8_t bank=p[4];
    if(p[3]==1){float values[6];memcpy(values,p+5,24);
      for(uint8_t color=0;color<2;++color){float *c=values+3*color;
        if(!(c[1]>=0 && c[1]<=1 && c[2]>=0 && c[2]<=1))return dx_settings_exchange(s,request,64,nullptr,response);
        if(c[0]==-1 && (c[1]==0 || c[2]==0))c[0]=0;
        if(!(c[0]>=0 && c[0]<=360))return dx_settings_exchange(s,request,64,nullptr,response);}

      if(memcmp(values,palettes[bank],24)){uint8_t base=64+bank*26;uint8_t check=0;
        scratch_byte_save(base,0);for(uint8_t i=0;i<24;++i){uint8_t value=reinterpret_cast<const uint8_t*>(values)[i];scratch_byte_save(base+1+i,value);check^=value;}
        scratch_byte_save(base+25,check);scratch_byte_save(base,0xdb);
        palette_loaded=false;load_palettes();
        if(memcmp(values,palettes[bank],24))return dx_settings_exchange(s,request,64,nullptr,response);
      }
      if(!style_active)save_style(ring_style);
      rgb_dirty=true;out[0]=3;out[3]=1;
    }else{out[0]=27;memcpy(out+4,palettes[bank],24);}
    out[1]=0x1a;out[2]=p[2];out[63]=dx_checksum(out+1,out[0]);
    for(uint8_t i=0;i<64;i+=16)AES_ECB_encrypt(&s->cipher,out+i);
    memcpy(response,out,64);return DX_OK;
  }
  const dx_settings_backend backend={nullptr,read_settings,write_settings};
  if(p[1]==0x0e)return dx_settings_exchange(s,request,64,&backend,response);
  out[1]=p[1];out[2]=p[2];
  if(p[1]==0x16 && p[0]==4 && p[3]==0 && p[4]<=1) {
    uint16_t w[25];dx_mapped_settings current=snapshot();
    dx_settings_limits(&current,w,p[4]==1);
    /* Native 0xae32 increments length twice before copying 50 bytes at +4.
     * Last declared byte is reserved. Match that framing, not a guessed 53. */
    out[0]=54;
    for(uint8_t i=0;i<25;++i){out[4+2*i]=(uint8_t)w[i];out[5+2*i]=(uint8_t)(w[i]>>8);}
  } else if((p[1]==0x0f || p[1]==0x10) && p[4]<6 && p[3]<=1) {
    load_profiles();uint8_t mode=p[4];
    if(p[3]==0 && p[0]==4){out[4]=mode;
      if(p[1]==0x0f){out[0]=54;memcpy(out+5,mode_words[mode],50);}
      else{out[0]=29;memcpy(out+5,mode_global[mode],25);}
    }else if(p[3]==1 && ((p[1]==0x0f && p[0]==54)||(p[1]==0x10 && p[0]==29))){
      if(p[1]==0x0f){uint16_t values[25];memcpy(values,p+5,50);dx_mapped_settings before=snapshot(),after;
        if(!dx_apply_words(&before,values,&after))return dx_settings_exchange(s,request,64,nullptr,response);
        if(memcmp(values,mode_words[mode],50)){memcpy(mode_words[mode],values,50);save_profile(mode);}
      }else{for(uint8_t i=0;i<25;++i)if(p[5+i]>2)return dx_settings_exchange(s,request,64,nullptr,response);
        if(memcmp(p+5,mode_global[mode],25)){for(uint8_t i=0;i<25;++i)mode_global[mode][i]=p[5+i]!=0;save_profile(mode);}}
      out[0]=3;out[3]=1;
    }else return dx_settings_exchange(s,request,64,nullptr,response);
  } else if(p[1]==0x22 && p[0]==3 && p[3]==0) {
    /* V4.9 connection reads a 96-bit identifier after the role query. The
     * native MCU reads its chip UID; AVR has no equivalent in this adapter.
     * Supply an explicitly synthetic software identifier, never ADC data.
     * Role distinguishes the two configured player slots, not physical chips. */
    static const uint8_t software_id[12]={'B','E','E','F','A','V','R','1',0,0,0,0};
    out[0]=14;memcpy(out+3,software_id,12);out[14]=dxoller_role();
  } else if(p[1]==0x0d && p[0]==2) {
    #if BEEF_DX_RP2354B
    static const char board[]="Beefboard-RP2354B-V1.02";
#else
    static const char board[]="Beefboard-AVR-V1.02";
#endif
    out[0]=2+sizeof(board);memcpy(out+3,board,sizeof(board));
  } else if((p[1]==0x12 || p[1]==0x13) && (p[0]==3 || p[0]==4) && p[3]==0) {
    out[0]=4;
    /* Report the saved PC mode and single-board role. */
    out[4]=p[1]==0x13?dxoller_role():(dxoller_run_mode());
  } else return dx_settings_exchange(s,request,64,nullptr,response);
  out[63]=dx_checksum(out+1,out[0]);
  for(uint8_t i=0;i<64;i+=16)AES_ECB_encrypt(&s->cipher,out+i);
  memcpy(response,out,64);return DX_OK;
}
#endif
