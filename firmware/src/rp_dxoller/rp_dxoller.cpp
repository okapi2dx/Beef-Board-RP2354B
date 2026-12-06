#include "rp_dxoller.h"
#include "platform.h"
#include "dxoller_settings.h"
#include "dxoller/protocol.h"
#include "dxoller/fn_tap.h"
#include "dxoller/reverse_gap.h"
#include "turntable_gate.h"
#include "turntable_direction.h"
#include "analog_turntable.h"
#include "turntable_delay.h"
#include "pico/stdlib.h"
#include "pico/flash.h"
#include "hardware/flash.h"
#include "hardware/watchdog.h"
#include "tusb.h"
extern "C" {
#include "beef_config_store.h"
#include "beef_runtime.h"
#include "beef_lighting.h"
}
// This journal is separate from the unchanged normal Beefboard sectors.
constexpr uint32_t store_offset=PICO_FLASH_SIZE_BYTES-4*FLASH_SECTOR_SIZE;
constexpr uint32_t record_magic=0x31584442;
struct __attribute__((packed,aligned(4))) Record {
 uint32_t magic,sequence;
 uint8_t base[139],scratch[832],boot,padding[40];
 uint32_t checksum;
};
static_assert(sizeof(Record)==1024,"DX flash record layout");
static Record record;
static bool dirty,enabled;
static int newest=-1;
static unsigned write_slot;
static bool erase_slot;
static uint32_t hash(const Record &r){uint32_t h=2166136261u;auto p=(const uint8_t*)&r;for(unsigned i=0;i<sizeof(r)-4;++i){h^=p[i];h*=16777619u;}return h;}
static const Record *slot(unsigned n){return (const Record*)(XIP_BASE+store_offset+n*sizeof(Record));}
static bool valid(const Record &r){return r.magic==record_magic && r.boot<=1 && r.checksum==hash(r) && beef_config_valid(r.base);}
static bool erased(unsigned n){auto p=(const uint8_t*)slot(n);for(unsigned i=0;i<sizeof(Record);++i)if(p[i]!=255)return false;return true;}
static void flash_write(void*){
 const uint32_t off=store_offset+write_slot*sizeof(Record);
 if(erase_slot)flash_range_erase(off&~(FLASH_SECTOR_SIZE-1),FLASH_SECTOR_SIZE);
 flash_range_program(off,(const uint8_t*)&record,sizeof(record));
}
static bool flush(){
 if(!dirty)return true;
 write_slot=newest<0?0:(unsigned(newest)+1)%8;erase_slot=false;
 if(!erased(write_slot)){write_slot=newest<4?4:0;erase_slot=true;}
 record.magic=record_magic;record.sequence++;record.checksum=hash(record);
 if(flash_safe_execute(flash_write,nullptr,1000)!=PICO_OK || !valid(*slot(write_slot)) || memcmp(slot(write_slot),&record,sizeof(record)))return false;
 newest=write_slot;dirty=false;return true;
}
config current_config;
uint16_t button_state;
DxRpDiagnostics diagnostics;
static uint8_t effective[139];
static void decode_base(){
 const auto c=record.base;memcpy(current_config.iidx_keys.button_debounce,c+48,7);memcpy(current_config.sdvx_keys.button_release_debounce,c+64,7);
 memcpy(current_config.iidx_keys.key_codes,c+35,13);memcpy(current_config.sdvx_keys.padding,c+71,4);
 current_config.button_led_fade_ms_extended=uint16_t(c[125])|(uint16_t(c[126])<<8);
 current_config.tt_static_hsv={c[6],c[7],c[8]};current_config.tt_breathing_hsv={c[81],c[82],c[83]};
 current_config.reverse_tt=c[1];current_config.tt_deadzone=c[3];current_config.tt_sustain_ms=c[34];
 current_config.iidx_input_mode=c[32]?InputMode::Keyboard:InputMode::Joystick;current_config.digital_tt=c[85];current_config.button_led_brightness=c[88];
}
void config_save(const config &next){
 auto c=record.base;memcpy(c+48,next.iidx_keys.button_debounce,7);memcpy(c+64,next.sdvx_keys.button_release_debounce,7);memcpy(c+35,next.iidx_keys.key_codes,13);memcpy(c+71,next.sdvx_keys.padding,4);
 c[125]=next.button_led_fade_ms_extended;c[126]=next.button_led_fade_ms_extended>>8;c[1]=next.reverse_tt;c[3]=next.tt_deadzone;c[34]=next.tt_sustain_ms;c[32]=next.iidx_input_mode==InputMode::Keyboard;c[85]=next.digital_tt;c[88]=next.button_led_brightness;
 current_config=next;dirty=true;
}
uint8_t rp_dx_scratch_read(uint16_t i){return i<832?record.scratch[i]:255;}
void rp_dx_scratch_write(uint16_t i,uint8_t value){if(i<832 && record.scratch[i]!=value){record.scratch[i]=value;dirty=true;}}
extern "C" void rp_dx_init(uint16_t buttons){
 for(unsigned i=0;i<8;++i)if(valid(*slot(i)) && (newest<0 || int32_t(slot(i)->sequence-slot(newest)->sequence)>0))newest=i;
 if(newest>=0)record=*slot(newest);
 else {
  memset(&record,255,sizeof(record));record.sequence=0;record.boot=0;
  // DX defaults never import normal Beefboard settings.
  auto c=record.base;memset(c,0,139);c[0]=45;c[4]=8;c[30]=6;c[71]=232;c[72]=3;c[78]=60;c[79]=3;c[80]=24;c[138]=16;c[88]=100;c[61]=16;
  const uint8_t keys[13]={0x16,7,9,44,13,14,15,30,31,32,33,81,82};memcpy(c+35,keys,13);
  for(unsigned i=0;i<11;++i){c[102+i]=100;c[127+i]=i;}
  for(unsigned i=6;i<=27;i+=3)c[i+1]=c[i+2]=255;c[82]=c[83]=255;
 }
 enabled=record.boot;
 if((buttons&((1u<<2)|(1u<<7)))==((1u<<2)|(1u<<7)))enabled=true;
 if((buttons&((1u<<3)|(1u<<7)))==((1u<<3)|(1u<<7)))enabled=false;
 decode_base();
}
extern "C" bool rp_dx_enabled(){return enabled;}
extern "C" const uint8_t *rp_dx_config(){
 if(!enabled)return beef_config_store_data();
 memcpy(effective,record.base,139);config next=current_config;dxoller_input_config(&next);
 memcpy(effective+48,next.iidx_keys.button_debounce,7);memcpy(effective+64,next.sdvx_keys.button_release_debounce,7);effective[34]=next.tt_sustain_ms;
 memcpy(effective+73,next.sdvx_keys.padding+2,2);
 effective[32]=next.iidx_input_mode==InputMode::Keyboard;effective[85]=dxoller_digital_tt();
 effective[88]=dxoller_buttons_enabled()?dxoller_effective_word(6,next.button_led_brightness):0;
 unsigned fade=dxoller_effective_word(5,next.button_led_fade_ms_extended);effective[125]=fade;effective[126]=fade>>8;
 return effective;
}
static TurntableGate gate;
static TurntableDirection direction_gate;
static AnalogTurntable analog;
static TurntableDelay delay;
static DxReverseGap reverse_gap;
static DxFnTap fn1,fn2;
static uint8_t previous_position=127,start_seen=255,reverse_seen=255,res_seen=255;
static int32_t mouse_pending;
static uint16_t tt_pending,bar_pending,bar_previous;
static int8_t rgb_motion;
static int32_t bound(int64_t n){return n>32767?32767:n< -32767?-32767:(int32_t)n;}
extern "C" void rp_dx_scan(int32_t delta,uint32_t now,uint16_t buttons,uint32_t transitions,uint8_t *position,int8_t *direction){
 button_state=buttons;dxoller_lighting_activity(now,buttons,transitions);
 uint8_t start,reverse;dxoller_scratch_counts(&start,&reverse);start=dxoller_effective_word(10,start);reverse=dxoller_effective_word(15,reverse);uint8_t res=dxoller_effective_word(9,dxoller_resolution());
 if(start!=start_seen || reverse!=reverse_seen || res!=res_seen){start_seen=start;reverse_seen=reverse;res_seen=res;gate.reset(0,previous_position,now);direction_gate.reset(previous_position,now);analog.reset(previous_position,now);delay.reset(now,{previous_position,0},0);reverse_gap.reset();}
 auto c=rp_dx_config();if(c[1])delta=delta==INT32_MIN?INT32_MAX:-delta;
 uint8_t filtered=gate.update_milli_split(delta,now,start,reverse,1000,1u<<res);dxoller_preview_step(gate.scaled_steps());
 int32_t accepted=gate.accepted_steps();
 if(accepted)rgb_motion=accepted>0?1:-1;
 if(buttons&~bar_previous)dxoller_bar_press(now);bar_pending|=buttons&~bar_previous;bar_previous=buttons;
 int8_t motion=direction_gate.update_steps(accepted,now,c[34]);motion=reverse_gap.update(motion,now,dxoller_effective_word(2,current_config.sdvx_keys.padding[3]==0xd7?current_config.sdvx_keys.padding[2]:0));
 (void)filtered;uint8_t p=analog.update_steps(gate.scaled_steps(),now,c[34],!gate.reversing());auto output=delay.update(now,{p,motion},0);
 int32_t difference=analog.last_delta();previous_position=output.position;
 uint8_t keyboard[3];dxoller_keyboard_options(keyboard);
 mouse_pending=dxoller_run_mode()==4 && !keyboard[0]?bound((int64_t)mouse_pending+difference):0;
 if(dxoller_run_mode()==2){fn1.update(buttons&(1u<<7),accepted!=0,now);fn2.update(buttons&(1u<<8),accepted!=0,now);}else{fn1.reset();fn2.reset();}
 diagnostics.output_position=output.position;diagnostics.direction=output.direction;
 if(dxoller_digital_tt()){if(output.direction<0){button_state|=1u<<11;tt_pending=1u<<11;}if(output.direction>0){button_state|=1u<<12;tt_pending=1u<<12;}}
 *position=output.position;*direction=output.direction;
}
extern "C" uint8_t rp_dx_ring_level(){return dxoller_ring_enabled()?dxoller_effective_word(7,dxoller_ring_percent()):0;}
extern "C" uint8_t rp_dx_host_flags(){uint8_t h[4];dxoller_hid_options(h);return h[2]|(h[3]<<1);}
extern "C" bool rp_dx_reports(uint16_t buttons,uint32_t){
 // Direction bits come from the same qualified, held sample used by preview.
 const uint16_t physical=buttons&0x7ff;
 bool digital=dxoller_digital_tt();if(!digital)tt_pending=0;
 uint16_t keys=physical|(digital?((button_state&0x1800)|tt_pending):0);button_state=keys;
 uint8_t mode=dxoller_run_mode(),hid[4];dxoller_hid_options(hid);
 uint8_t pos=diagnostics.output_position;
 if(mode==3){uint8_t b[5];dxoller_beatoraja_options(b);hid[0]=b[2];hid[1]=b[3];if(digital && b[3])keys=(keys&~0x1800)|((keys&0x800)<<1)|((keys&0x1000)>>1);}
 if(mode==1 && dxoller_start_swap()){bool e1=keys&(1u<<7),e4=keys&(1u<<10);keys&=~((1u<<7)|(1u<<10));if(e1)keys|=1u<<10;if(e4)keys|=1u<<7;}
 struct __attribute__((packed)){uint8_t x,y;uint16_t buttons;} gamepad={127,127,0};
 uint8_t report[13]={0};
 if(mode==1 || mode==3){uint8_t axis=digital?127:hid[1]?uint8_t(255-pos):pos;gamepad.x=hid[0]?127:axis;gamepad.y=hid[0]?axis:127;gamepad.buttons=(keys&0x7f)|((keys&~0x7f)<<1);uint8_t fn[2];dxoller_fn_keys(fn);report[0]=(physical&(1u<<7))?fn[0]:0;report[1]=(physical&(1u<<8))?fn[1]:0;}
 else {
  uint8_t cfg[139];memcpy(cfg,record.base,139);
  if(mode==2){uint8_t lr2[4];dxoller_lr2_options(lr2);cfg[42]=lr2[0];cfg[43]=lr2[1];
   if (lr2[2]) {
    keys &= ~(1u << 7);
    if (fn1.tap()) keys |= 1u << 7;
   }
   if (lr2[3]) {
    keys &= ~(1u << 8);
    if (fn2.tap()) keys |= 1u << 8;
   }
  }else{uint8_t k[3];dxoller_keyboard_options(k);if(!k[0])keys&=~0x1800;else if(k[2])keys=(keys&~0x1800)|((keys&0x800)<<1)|((keys&0x1000)>>1);}
  beef_keyboard_report(cfg,keys,report);
 }
 bool sent=false;
 if(tud_hid_n_ready(0)){bool done=tud_hid_n_report(0,0,&gamepad,sizeof(gamepad));if(mode==1 || mode==3){sent=done;if(done)tt_pending=0;}}
 if(tud_hid_n_ready(1)){bool done=tud_hid_n_report(1,0,report,13);if(mode==2 || mode==4){sent=done;if(done)tt_pending=0;}}
 if(tud_hid_n_ready(2)){
  int8_t mouse[3]={0};uint8_t k[3];dxoller_keyboard_options(k);
  if(mode==4 && !k[0]){int32_t amount=mouse_pending;int16_t step=amount>127?127:amount< -127?-127:amount;mouse[k[1]?1:0]=k[2]?-step:step;if(tud_hid_n_report(2,0,mouse,3))mouse_pending-=step;}
  else tud_hid_n_report(2,0,mouse,3);
 }
 return sent;
}
extern "C" void rp_dx_rgb(uint32_t now,uint8_t nr,uint8_t nb,void *pr,void *pb){
 auto ring=(beef_rgb_t*)pr;auto bar=(beef_rgb_t*)pb;uint8_t rgb[3];
 for(unsigned i=0;i<nr;++i){dxoller_rgb_render(i,nr,now,i?0:rgb_motion,rgb);uint8_t level=rp_dx_ring_level();ring[i]={uint8_t((uint16_t(rgb[0])*level+50)/100),uint8_t((uint16_t(rgb[1])*level+50)/100),uint8_t((uint16_t(rgb[2])*level+50)/100)};}
 for(unsigned i=0;i<nb;++i){dxoller_bar_render(i,nb,now,button_state|bar_pending,rgb);bar[i]={rgb[0],rgb[1],rgb[2]};}
 rgb_motion=0;bar_pending=0;
}
static void reset_inputs(){tt_pending=0;mouse_pending=0;bar_pending=0;fn1.reset();fn2.reset();button_state&=0x7ff;diagnostics.direction=0;start_seen=reverse_seen=res_seen=255;}
static dx_session session;
static uint8_t request[64],response[64],remaining;
static bool request_pending;
static uint8_t reconnect;
static uint32_t reconnect_since;
static uint8_t switch_pending=255,switch_status;
static bool reboot_pending, reboot_detached;
static uint32_t reboot_since;
static uint8_t sum16(const uint8_t *b){uint8_t s=0;for(unsigned i=0;i<15;++i)s+=b[i];return s;}
extern "C" uint16_t rp_dx_get(uint8_t instance,uint8_t id,uint8_t type,uint8_t *buffer,uint16_t n){
 if(instance!=(enabled?4:3) || id || type!=3 || n<16)return 0;
 uint8_t b[16]={0};memcpy(b,"BEEFUSB1",8);b[8]=1;b[9]=enabled;b[10]=record.boot;b[11]=switch_pending;b[12]=switch_status;b[15]=sum16(b);memcpy(buffer,b,16);return 16;
}
extern "C" bool rp_dx_set(uint8_t instance,uint8_t id,uint8_t type,const uint8_t *b,uint16_t n){
 if(instance==(enabled?4:3) && type==3){
  if(!id && n==16 && !memcmp(b,"BEEFUSB1",8) && b[8]==1 && b[9]<=1 && !b[10] && !b[11] && !b[12] && !b[13] && !b[14] && b[15]==sum16(b) && switch_pending==255){switch_pending=b[9];switch_status=1;}
  return true;
 }
 if(enabled && instance==3){if(type==2 && !id && n==64 && !request_pending && !remaining && !reconnect){memcpy(request,b,64);request_pending=true;}return true;}
 return enabled && instance>=2;
}
extern "C" void rp_dx_task(uint32_t now){
 if(switch_pending!=255 && !reboot_pending){
  // Normal Beefboard stages writes for 750 ms. Finish that bank before
  // switching personality so a recent configurator edit survives reboot.
  if(!enabled && beef_config_store_is_dirty() && !beef_config_store_flush()){switch_status=2;switch_pending=255;return;}
  static Record before;before=record;bool was_dirty=dirty;record.boot=switch_pending;dirty=true;if(flush()){reboot_pending=true;reboot_since=now;}else{record=before;dirty=was_dirty;switch_status=2;switch_pending=255;}}
 if (reboot_pending) {
  if (!reboot_detached && uint32_t(now - reboot_since) >= 80) {
   tud_disconnect();
   reboot_detached = true;
   reboot_since = now;
  }
  if (reboot_detached && uint32_t(now - reboot_since) >= 300) watchdog_reboot(0, 0, 0);
  return;
 }
 if(!enabled)return;
 if(reconnect==1 && !remaining && tud_hid_n_ready(3)){reset_inputs();tud_disconnect();dx_session_reset(&session);reconnect=2;reconnect_since=now;}
 if(reconnect==2){if(uint32_t(now-reconnect_since)>=300){reconnect=0;tud_connect();}return;}
 if(request_pending){
  static Record before;before=record;const config old_config=current_config;const bool was_dirty=dirty;
  uint8_t old=dxoller_run_mode();auto r=dx_readonly_exchange(&session,request,64,"SS900_PHOENIXWAN_V10_20260722",response);
  if(r==DX_UNSUPPORTED)r=dxoller_settings_exchange(&session,request,response);
  remaining=r==DX_OK?1:0;
  if(remaining){uint8_t p[64],h[64];dx_decode(&session,request,64,p);
   memcpy(h,response,64);if(p[1]!=0x15)for(unsigned i=0;i<64;i+=16)AES_ECB_decrypt(&session.cipher,h+i);
   if(h[1]==5){record=before;current_config=old_config;dirty=was_dirty;dxoller_settings_reload();}
   else if(!flush()){record=before;current_config=old_config;dirty=was_dirty;dxoller_settings_reload();memset(h,0,64);h[0]=3;h[1]=5;h[2]=p[2];h[3]=1;h[63]=dx_checksum(h+1,3);memcpy(response,h,64);for(unsigned i=0;i<64;i+=16)AES_ECB_encrypt(&session.cipher,response+i);}
   if(h[1]==5 && p[1]!=5)remaining=3;
   if(h[1]==0x12 && h[0]==3 && h[3]==1 && old!=dxoller_run_mode())reconnect=1;
  }
  request_pending=false;
 }
 if(remaining && tud_hid_n_ready(3) && tud_hid_n_report(3,0,response,64))--remaining;
}
extern "C" void tud_umount_cb(){reset_inputs();dx_session_reset(&session);remaining=0;request_pending=false;if(reconnect!=2)reconnect=0;}
