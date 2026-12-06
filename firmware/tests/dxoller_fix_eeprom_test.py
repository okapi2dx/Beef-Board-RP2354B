from pathlib import Path
import subprocess,tempfile
r=Path(__file__).resolve().parents[1];src=r/'src/dxoller'
body='\n'.join(x for x in (r/'at90usb1286/dxoller_settings.cpp').read_text(encoding='utf-8').splitlines() if not x.startswith('#include'))
body=body.replace('static void scratch_byte_save(uint16_t i,uint8_t v) {scratch_memory[i]=v;}', 'static bool fail_resolution;static void scratch_byte_save(uint16_t i,uint8_t v) {if(!fail_resolution || i<20 || i>22)scratch_memory[i]=v;}')
helpers=(r/'tests/dxoller_settings_cases.h').read_text().split('int main()')[0]
main=r'''
int main(){(void)write_words;uint8_t key[16]={0};AES_init_ctx(&session.cipher,key);session.established=1;
 save_resolution(3);assert(dxoller_resolution()==3);fail_resolution=true;request(0x1b,3);packet[3]=9;exchange();
 assert(reply[1]==5 && dxoller_resolution()==3);
 printf("FIX VERIFIED: scratch defaults reports an error while failed EEPROM resolution write leaves resolution=3 instead of default 2.\n");
}
'''
with tempfile.TemporaryDirectory(prefix='beef-audit-eeprom-') as t:
 t=Path(t);objs=[]
 for n,p in [('protocol',src/'protocol.c'),('aes',src/'vendor/aes.c')]:
  o=t/(n+'.o');objs.append(str(o));subprocess.run(['gcc','-O2','-Wall','-Wextra','-Werror','-c',str(p),'-o',str(o)],check=True)
 p=t/'test.cpp';p.write_text('#define DXOLLER_COMPAT 1\n#include <cstdio>\n#include <initializer_list>\n'+(r/'tests/dxoller_settings_stubs.h').read_text()+body+'\n'+helpers+main,encoding='utf-8');exe=t/'test.exe'
 subprocess.run(['g++','-std=c++11','-O2','-Wall','-Wextra','-Werror','-I'+str(src),str(p),*objs,'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
