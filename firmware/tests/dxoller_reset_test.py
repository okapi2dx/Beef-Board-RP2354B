"""Exercise native V4.9 reset command (0x1b) against production AVR settings in memory."""
from pathlib import Path
import subprocess,tempfile
r=Path(__file__).resolve().parents[1];src=r/'src/dxoller'
body='\n'.join(x for x in (r/'at90usb1286/dxoller_settings.cpp').read_text().splitlines() if not x.startswith('#include'))
body=body.replace('static void scratch_byte_save(uint16_t i,uint8_t v) {scratch_memory[i]=v;}', 'static unsigned changed; static bool reject_scratch; static void scratch_byte_save(uint16_t i,uint8_t v) {if(scratch_memory[i]!=v){++changed;if(!reject_scratch)scratch_memory[i]=v;}}')
helpers=(r/'tests/dxoller_settings_cases.h').read_text().split('int main()')[0]
main=r'''
int main(int argc,char**argv){
 (void)write_words;assert(argc==2);unsigned group=atoi(argv[1]);uint8_t key[16]={0};AES_init_ctx(&session.cipher,key);session.established=1;
 current_config.unrelated=0xa3;
 current_config.button_led_fade_ms_extended=789;current_config.tt_sustain_ms=123;current_config.button_led_brightness=37;
 memset(current_config.iidx_keys.button_debounce,40,7);memset(current_config.sdvx_keys.button_release_debounce,20,7);
 assert(save_scratch(12,13));assert(save_ring_percent(37));save_resolution(3);save_style(4);
 load_profiles();mode_words[1][3]=88;mode_global[1][3]=0;save_profile(1);
 const config before=current_config;uint8_t memory_before[832];memcpy(memory_before,scratch_memory,832);
 if(group==1000){request(0x11,2);exchange();assert(reply[0]==2 && reply[1]==0x11 && reply[2]==0x33);assert(!memcmp(&before,&current_config,sizeof(before)) && !memcmp(memory_before,scratch_memory,832));return 0;}
 if(group==1001 || group==1002){reject_save=true;request(0x1b,3);packet[3]=group==1001?8:255;exchange();assert(reply[1]==5);return 0;}
 if(group==1003){reject_scratch=true;request(0x1b,3);packet[3]=2;exchange();assert(reply[1]==5);return 0;}
 if(group==1004 || group==1005){request(0x1b,group==1004?2:4);packet[3]=255;exchange();assert(reply[1]==5);assert(!memcmp(&before,&current_config,sizeof(before)) && !memcmp(memory_before,scratch_memory,832));return 0;}
 changed=0;request(0x1b,3);packet[3]=group;exchange();
 if(group==7 || group==0 || group==11){assert(reply[1]==5);assert(!memcmp(&before,&current_config,sizeof(before)) && !memcmp(memory_before,scratch_memory,832));return 0;}
 assert(reply[0]==2 && reply[1]==0x1b && reply[2]==0x33);
 assert(current_config.unrelated==0xa3);
 if(group==8 || group==255){assert(current_config.iidx_keys.button_debounce[0]==100 && current_config.sdvx_keys.button_release_debounce[0]==30 && current_config.button_led_fade_ms_extended==200);}
 if(group==9 || group==255){assert(current_config.tt_sustain_ms==50 && dxoller_resolution()==2);uint8_t a,b;dxoller_scratch_counts(&a,&b);assert(a==6 && b==4);}
 if(group==10 || group==255){assert(current_config.button_led_brightness==100 && dxoller_ring_percent()==100);assert(snapshot().ring_style==0);}
 if(group==2 || group==255){assert(mode_global[1][3]==1);profiles_loaded=false;load_profiles();assert(mode_global[1][3]==1);}
 if(group!=255 && group!=2){assert(mode_global[1][3]==0 && mode_words[1][3]==88);}
 if(group==255){assert(changed<100);lighting_loaded=role_loaded=false;assert(dxoller_buttons_enabled() && dxoller_ring_enabled() && dxoller_role()==0);}
 if(group<=6)assert(changed<20);
}
'''
with tempfile.TemporaryDirectory(prefix='beef-reset-') as directory:
 t=Path(directory);objects=[]
 for name,path in [('protocol',src/'protocol.c'),('aes',src/'vendor/aes.c')]:
  obj=t/(name+'.o');objects.append(str(obj));subprocess.run(['gcc','-O2','-Wall','-Wextra','-Werror','-c',str(path),'-o',str(obj)],check=True)
 p=t/'reset.cpp';p.write_text('#define DXOLLER_COMPAT 1\n#include <cstdlib>\n#include <initializer_list>\n'+(r/'tests/dxoller_settings_stubs.h').read_text()+body+'\n'+helpers+main,encoding='utf-8')
 exe=t/'reset.exe';subprocess.run(['g++','-std=c++11','-O2','-Wall','-Wextra','-Werror','-I'+str(src),str(p),*objects,'-o',str(exe)],check=True)
 for group in [8,9,10,1,2,3,4,5,6,255,7,0,11,1000,1001,1002,1003,1004,1005]:
  result=subprocess.run([str(exe),str(group)],capture_output=True,text=True)
  print('reset',group,'PASS' if not result.returncode else 'FAIL',result.stderr.strip(),flush=True)
  assert result.returncode==0
print('PASS native 0x1b defaults: categories, all reset, cold profile reload, bounded EEPROM writes, unrelated data preserved, excluded groups, commit and save failures')
