from pathlib import Path
import sys,subprocess,tempfile
repo=Path(__file__).resolve().parents[2];original=(repo/'firmware/tests/rp_dxoller_test.py').resolve()
s=original.read_text(encoding='utf-8');env={'__file__':str(original)};saved=sys.argv;sys.argv=[str(original)];exec(s.split('with tempfile.TemporaryDirectory')[0],env);sys.argv=saved
pre=env['pre'];helpers=env['main'].split('int main(')[0];src=env['src'];r=env['r'];stripped=env['stripped']
main=r"""
static void mode_to(uint8_t mode){uint8_t p[2]={1,mode};exchange(0x12,p,2);assert(reply[1]==0x12);rp_dx_task(now++);rp_dx_task(now+=300);handshake();}
int main(int argc,char**argv){
 assert(argc==2);memset(flash_memory,255,sizeof(flash_memory));rp_dx_init((1u<<2)|(1u<<7));handshake();
 uint16_t w[25];words(w);(void)write_words;
 if(argv[1][0]=='1'){
  uint8_t p[52]={1,1};p[2]=0x29;p[3]=0x28;p[7]=1;p[12]=1;exchange(0x19,p,52);assert(reply[1]==0x19 && dxoller_start_swap());
  rp_dx_reports(1u<<7,now++);assert(reports[1][0]==0x29);unsigned joy=reports[0][2]|(reports[0][3]<<8);assert(joy==(1u<<11));
  rp_dx_reports(1u<<10,now++);assert(reports[1][0]==0);
  printf("FIX VERIFIED: RP E1/E4 swap preserves Fn1 on physical E1, matching AT90.\n");
 }else if(argv[1][0]=='2'){
  mode_to(2);rp_dx_reports(1,now++);assert(reports[1][0]==0x16);
  uint8_t p[52]={1,4};memcpy(p+2,record.base+35,9);p[11]=0;memcpy(p+12,record.base+44,4);p[25]=1;p[2]=4;exchange(0x19,p,52);assert(reply[1]==0x19);
  rp_dx_reports(1,now++);assert(dxoller_run_mode()==2 && reports[1][0]==4);
  printf("PASS existing shared keyboard/LR2 key mapping is preserved.\n");
 }else if(argv[1][0]=='3'){
  w[9]=0;w[10]=w[15]=0;w[3]=0;write_words(w);uint8_t p[52]={1,4};exchange(0x19,p,52);assert(reply[1]==0x19);mode_to(4);
  uint8_t pos;int8_t dir;rp_dx_scan(0,now++,0,0,&pos,&dir);rp_dx_scan(20,now++,0,20,&pos,&dir);usb_ready[2]=false;rp_dx_reports(0,now++);assert(mouse_pending==20);
  mounted=false;tud_umount_cb();mounted=true;usb_ready[2]=true;handshake();rp_dx_scan(0,now++,0,20,&pos,&dir);rp_dx_reports(0,now++);assert(int8_t(reports[2][0])==0);
  printf("FIX VERIFIED: USB unmount clears queued mouse movement before reconnect.\n");
 }else{
  unsigned before=programs;for(unsigned trial=0;trial<32;++trial){uint8_t p[64]={0};p[0]=3;p[1]=0xe;p[2]=trial;p[63]=dx_checksum(p+1,3)^1;for(unsigned i=0;i<64;i+=16)AES_ECB_encrypt(&host,p+i);reports[3].clear();assert(rp_dx_set(3,0,2,p,64));rp_dx_task(now++);assert(!request_pending && !remaining && reports[3].empty());}
  assert(programs==before);handshake();words(w);assert(reply[1]==0xe);
  printf("PASS: 32 malformed encrypted requests make no flash writes and do not prevent a new handshake and settings read.\n");
 }
}
"""
with tempfile.TemporaryDirectory(prefix='beef-audit-edge-') as t:
 t=Path(t);objects=[]
 for n,p in [('protocol',src/'dxoller/protocol.c'),('aes',src/'dxoller/vendor/aes.c'),('runtime',src/'beef_runtime.c')]:
  obj=t/(n+'.o');objects.append(str(obj));subprocess.run(['gcc','-std=c11','-O2','-Wall','-Wextra','-Werror','-c',str(p),'-o',str(obj)],check=True)
 p=t/'audit.cpp';p.write_text(pre+'\n'+stripped(r/'at90usb1286/dxoller_settings.cpp')+'\n'+stripped(src/'rp_dxoller/rp_dxoller.cpp')+'\n'+helpers+main,encoding='utf-8');exe=t/'audit.exe'
 subprocess.run(['g++','-std=c++11','-O2','-Wall','-Wextra','-Werror','-Wno-misleading-indentation','-DBEEF_DX_RP2354B=1','-DDXOLLER_COMPAT=1','-I'+str(src),'-I'+str(r/'at90usb1286'),str(p),*objects,'-o',str(exe)],check=True)
 for case in ['1','2','3','4']:subprocess.run([str(exe),case],check=True)
