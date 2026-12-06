from pathlib import Path
import sys,subprocess,tempfile
repo=Path(__file__).resolve().parents[2];original=(repo/'firmware/tests/rp_dxoller_test.py').resolve()
s=original.read_text(encoding='utf-8');env={'__file__':str(original)};saved=sys.argv;sys.argv=[str(original)];exec(s.split('with tempfile.TemporaryDirectory')[0],env);sys.argv=saved
pre=env['pre'];helpers=env['main'].split('int main(')[0];src=env['src'];r=env['r'];stripped=env['stripped']
main=r"""
int main(int argc,char**argv){
 (void)argv;assert(argc==2);memset(flash_memory,255,sizeof(flash_memory));rp_dx_init((1u<<2)|(1u<<7));handshake();
 uint16_t w[25];words(w);w[0]=w[1]=0;write_words(w);uint8_t pos;int8_t dir;beef_rgb_t ring[24],bar[16];
 rp_dx_scan(0,1000,1,0,&pos,&dir);rp_dx_rgb(1000,24,16,ring,bar);assert(bar[8].r || bar[8].g || bar[8].b);
 rp_dx_scan(0,1168,1,0,&pos,&dir);rp_dx_rgb(1168,24,16,ring,bar);
 rp_dx_scan(0,1170,0,0,&pos,&dir);rp_dx_scan(0,1174,1,0,&pos,&dir);assert(bar_pending&1);
 rp_dx_rgb(1184,24,16,ring,bar);assert(bar[8].r || bar[8].g || bar[8].b);
 // Control: if a frame happens to sample the release, the same next press retriggers.
 rp_dx_scan(0,1198,0,0,&pos,&dir);rp_dx_rgb(1200,24,16,ring,bar);rp_dx_scan(0,1204,1,0,&pos,&dir);rp_dx_rgb(1216,24,16,ring,bar);assert(bar[8].r || bar[8].g || bar[8].b);
 printf("FIX VERIFIED: release+repress between RGB frames restarts the bar effect even without rendering the release.\n");
 // Positive controls for LR2 Fn operation; do not exercise known large-delta failures.
 w[9]=0;w[10]=w[15]=0;w[3]=0;write_words(w);uint8_t mode[2]={1,2};exchange(0x12,mode,2);rp_dx_task(now++);rp_dx_task(now+=300);handshake();
 rp_dx_scan(0,2000,0,0,&pos,&dir);rp_dx_scan(0,2001,1u<<7,0,&pos,&dir);rp_dx_scan(0,2002,0,0,&pos,&dir);rp_dx_reports(0,2002);assert(reports[1][0]==0x29);
 rp_dx_scan(0,2019,0,0,&pos,&dir);rp_dx_reports(0,2019);assert(reports[1][0]==0);
 rp_dx_scan(1,2020,1u<<8,1,&pos,&dir);rp_dx_reports(1u<<8,2020);assert(reports[1][0]==0x52 && reports[1][1]==0 && reports[2][2]==0);
 printf("PASS: LR2 Fn1 tap produces Escape then releases; Fn2 with positive scratch produces only the regular scratch input.\n");

}
"""
with tempfile.TemporaryDirectory(prefix='beef-audit-edge-') as t:
 t=Path(t);objects=[]
 for n,p in [('protocol',src/'dxoller/protocol.c'),('aes',src/'dxoller/vendor/aes.c'),('runtime',src/'beef_runtime.c')]:
  obj=t/(n+'.o');objects.append(str(obj));subprocess.run(['gcc','-std=c11','-O2','-Wall','-Wextra','-Werror','-c',str(p),'-o',str(obj)],check=True)
 p=t/'audit.cpp';p.write_text(pre+'\n'+stripped(r/'at90usb1286/dxoller_settings.cpp')+'\n'+stripped(src/'rp_dxoller/rp_dxoller.cpp')+'\n'+helpers+main,encoding='utf-8');exe=t/'audit.exe'
 subprocess.run(['g++','-std=c++11','-O2','-Wall','-Wextra','-Werror','-Wno-misleading-indentation','-DBEEF_DX_RP2354B=1','-DDXOLLER_COMPAT=1','-I'+str(src),'-I'+str(r/'at90usb1286'),str(p),*objects,'-o',str(exe)],check=True)
 for case in ['1']:subprocess.run([str(exe),case],check=True)
