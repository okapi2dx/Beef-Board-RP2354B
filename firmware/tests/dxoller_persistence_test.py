"""Save through production protocol, restart process, reload EEPROM bytes and verify settings."""
from pathlib import Path
import subprocess,tempfile
r=Path(__file__).resolve().parents[1];src=r/'src/dxoller'
body='\n'.join(x for x in (r/'at90usb1286/dxoller_settings.cpp').read_text().splitlines() if not x.startswith('#include'))
helpers=(r/'tests/dxoller_settings_cases.h').read_text().split('int main()')[0]
main=r'''
int main(int argc,char**argv){
 assert(argc==3);uint8_t key[16]={0};AES_init_ctx(&session.cipher,key);session.established=1;
 const float colors[6]={120,1,0.5f,240,1,1};
 if(argv[1][0]=='w'){
  current_config.unrelated=0xa3;uint16_t words[25];dx_mapped_settings initial=snapshot();dx_settings_words(&initial,words);
  words[2]=8;words[3]=50;words[5]=345;words[7]=37;words[9]=3;words[10]=8;words[15]=9;words[13]=4;write_words(words);assert(reply[1]==0x0e);
  request(0x19,54);packet[3]=1;packet[4]=4;for(uint8_t i=0;i<14;++i)packet[5+i]=i==9?0:4+i;
  packet[28]=0;packet[29]=1;packet[30]=1;exchange();assert(reply[1]==0x19);
  request(0x12,4);packet[3]=1;packet[4]=4;exchange();assert(reply[1]==0x12);
  request(0x1a,28);packet[3]=1;packet[4]=4;memcpy(packet+5,colors,24);exchange();assert(reply[1]==0x1a);
  request(0x21,27);packet[3]=1;memcpy(packet+4,colors,24);exchange();assert(reply[1]==0x21);
  request(0x13,4);packet[3]=1;packet[4]=1;exchange();assert(reply[1]==0x13);
  request(0x1c,6);packet[3]=1;packet[4]=2;packet[5]=0;packet[6]=1;exchange();assert(reply[1]==0x1c);
  words[3]=82;request(0x0f,54);packet[3]=1;packet[4]=4;memcpy(packet+5,words,50);exchange();assert(reply[1]==0x0f);
  request(0x10,29);packet[3]=1;packet[4]=4;memset(packet+5,1,25);packet[8]=0;exchange();assert(reply[1]==0x10);
  FILE*f=fopen(argv[2],"wb");assert(f);assert(fwrite(scratch_memory,1,sizeof(scratch_memory),f)==sizeof(scratch_memory));assert(fwrite(&current_config,1,sizeof(current_config),f)==sizeof(current_config));fclose(f);
 }else{
  FILE*f=fopen(argv[2],"rb");assert(f);assert(fread(scratch_memory,1,sizeof(scratch_memory),f)==sizeof(scratch_memory));assert(fread(&current_config,1,sizeof(current_config),f)==sizeof(current_config));fclose(f);
  assert(!saves && current_config.unrelated==0xa3);
  dx_mapped_settings saved=snapshot();assert(saved.reverse_gap_ms==8 && saved.hold_ms==50 && saved.fade_ms==345 && saved.ring_percent==37 && saved.resolution==3 && saved.start_counts==8 && saved.reverse_counts==9 && saved.ring_style==4);
  assert(dxoller_run_mode()==4 && dxoller_role()==1 && dxoller_buttons_enabled() && !dxoller_ring_enabled());
  uint8_t options[3];dxoller_keyboard_options(options);assert(!options[0] && options[1] && options[2]);
  assert(current_config.iidx_keys.key_codes[0]==4 && current_config.iidx_keys.key_codes[7]==11 && current_config.iidx_keys.key_codes[12]==14 && current_config.iidx_keys.key_codes[9]==16);
  assert(dxoller_effective_word(3,50)==82);config effective=current_config;dxoller_input_config(&effective);assert(effective.tt_sustain_ms==82 && current_config.tt_sustain_ms==50);
  request(0x1a,4);packet[4]=4;exchange();assert(reply[1]==0x1a && !memcmp(reply+4,colors,24));
  request(0x21,4);exchange();assert(reply[1]==0x21 && !memcmp(reply+4,colors,24));
  assert(!saves);
 }
}
'''
with tempfile.TemporaryDirectory(prefix='beef-persist-') as directory:
 t=Path(directory);objects=[]
 for n,p in [('protocol',src/'protocol.c'),('aes',src/'vendor/aes.c')]:
  o=t/(n+'.o');objects.append(str(o));subprocess.run(['gcc','-O2','-c',str(p),'-o',str(o)],check=True)
 p=t/'test.cpp';p.write_text('#define DXOLLER_COMPAT 1\n#include <stdio.h>\n#include <initializer_list>\n'+(r/'tests/dxoller_settings_stubs.h').read_text()+body+'\n'+helpers+main)
 exe=t/'test.exe';subprocess.run(['g++','-std=c++11','-O2','-Wall','-Wextra','-Werror','-I'+str(src),str(p),*objects,'-o',str(exe)],check=True)
 for phase in ['write','read']:subprocess.run([str(exe),phase,str(t/'eeprom.bin')],check=True)
print('PASS cold process restart: EEPROM globals, per-mode inheritance, keys, mouse options, ring/bar palettes, role and lighting flags')
