from pathlib import Path
import sys,subprocess,tempfile
repo=Path(__file__).resolve().parents[2];original=(repo/'firmware/tests/rp_dxoller_test.py').resolve()
s=original.read_text(encoding='utf-8');env={'__file__':str(original)};saved=sys.argv;sys.argv=[str(original)];exec(s.split('with tempfile.TemporaryDirectory')[0],env);sys.argv=saved
pre=env['pre'];helpers=env['main'].split('int main(')[0];src=env['src'];r=env['r'];stripped=env['stripped']
main=r'''
static void mode_to(uint8_t mode){uint8_t p[2]={1,mode};exchange(0x12,p,2);assert(reply[1]==0x12);rp_dx_task(now++);rp_dx_task(now+=300);handshake();}
int main(int argc,char**argv){
 assert(argc==2);memset(flash_memory,255,sizeof(flash_memory));rp_dx_init((1u<<2)|(1u<<7));handshake();
 uint16_t w[25];words(w);w[9]=0;w[10]=w[15]=0;w[3]=0;write_words(w);uint8_t pos;int8_t dir;
 if(argv[1][0]=='1'){
  mode_to(2);rp_dx_scan(0,now++,0,0,&pos,&dir);usb_ready[1]=false;rp_dx_scan(1,now++,0,1,&pos,&dir);assert(tt_pending!=0);
  mode_to(1);rp_dx_scan(0,now++,0,1,&pos,&dir);assert(!dxoller_digital_tt());rp_dx_reports(0,now++);
  unsigned buttons=reports[0][2]|(reports[0][3]<<8);assert(!(buttons&0x3000));
  printf("FIX VERIFIED: analog EAC mode after LR2 clears stale digital scratch bits 0x%04x with no current button/direction.\n",buttons);
 }else if(argv[1][0]=='2'){
  uint8_t p[52]={1,4};exchange(0x19,p,52);assert(reply[1]==0x19);mode_to(4);
  rp_dx_scan(0,now++,0,0,&pos,&dir);rp_dx_scan(200,now++,0,200,&pos,&dir);rp_dx_reports(0,now++);
  int actual=int8_t(reports[2][0]);assert(actual==127);rp_dx_reports(0,now++);assert(int8_t(reports[2][0])==73 && mouse_pending==0);
  printf("FIX VERIFIED: +200 qualified encoder counts produce mouse X=%d then +73, preserving full +200 motion.\n",actual);
 }else{
  words(w);w[6]=42;write_words(w);w[6]=10;uint8_t p[51]={1};for(unsigned i=0;i<25;++i){p[1+2*i]=w[i];p[2+2*i]=w[i]>>8;}
  fail_flash=true;exchange(0xe,p,51);assert(reply[1]==5 && !dirty);unsigned before=programs;
  fail_flash=false;uint8_t poll[7]={'X','X','C','C','V','B','N'};exchange(0x15,poll,7);
  assert(programs==before && !dirty && valid(*slot(newest)) && slot(newest)->base[88]!=10 && current_config.button_led_brightness!=10);
  printf("FIX VERIFIED: failed brightness write is rolled back and preview READ performs no flash write.\n");
 }
}
'''
with tempfile.TemporaryDirectory(prefix='beef-audit-edge-') as t:
 t=Path(t);objects=[]
 for n,p in [('protocol',src/'dxoller/protocol.c'),('aes',src/'dxoller/vendor/aes.c'),('runtime',src/'beef_runtime.c')]:
  obj=t/(n+'.o');objects.append(str(obj));subprocess.run(['gcc','-std=c11','-O2','-Wall','-Wextra','-Werror','-c',str(p),'-o',str(obj)],check=True)
 p=t/'audit.cpp';p.write_text(pre+'\n'+stripped(r/'at90usb1286/dxoller_settings.cpp')+'\n'+stripped(src/'rp_dxoller/rp_dxoller.cpp')+'\n'+helpers+main,encoding='utf-8');exe=t/'audit.exe'
 subprocess.run(['g++','-std=c++11','-O2','-Wall','-Wextra','-Werror','-Wno-misleading-indentation','-DBEEF_DX_RP2354B=1','-DDXOLLER_COMPAT=1','-I'+str(src),'-I'+str(r/'at90usb1286'),str(p),*objects,'-o',str(exe)],check=True)
 for case in ['1','2','3']:subprocess.run([str(exe),case],check=True)
