from pathlib import Path
import sys,subprocess,tempfile
repo=Path(__file__).resolve().parents[2];original=(repo/'firmware/tests/rp_dxoller_test.py').resolve()
s=original.read_text(encoding='utf-8');env={'__file__':str(original)};saved=sys.argv;sys.argv=[str(original)];exec(s.split('with tempfile.TemporaryDirectory')[0],env);sys.argv=saved
pre=env['pre'];helpers=env['main'].split('int main(')[0];src=env['src'];r=env['r'];stripped=env['stripped']
main=r"""
int main(int argc,char**argv){
 (void)argv;assert(argc==2);memset(flash_memory,255,sizeof(flash_memory));rp_dx_init((1u<<2)|(1u<<7));handshake();
 uint16_t w[25];words(w);w[9]=0;w[10]=w[15]=0;w[3]=0;w[2]=0;write_words(w);
 uint8_t m[2]={1,2};exchange(0x12,m,2);rp_dx_task(now++);rp_dx_task(now+=300);handshake();
 w[2]=50;uint8_t values[52]={1,2};for(unsigned i=0;i<25;++i){values[2+2*i]=w[i];values[3+2*i]=w[i]>>8;}exchange(0xf,values,52);assert(reply[1]==0xf);
 uint8_t flags[27]={1,2};memset(flags+2,1,25);flags[4]=0;exchange(0x10,flags,27);assert(reply[1]==0x10);
 assert(dxoller_effective_word(2,0)==50);config next=current_config;dxoller_input_config(&next);assert(next.sdvx_keys.padding[2]==50);
 uint8_t position;int8_t direction;rp_dx_scan(0,now++,0,0,&position,&direction);rp_dx_scan(1,now++,0,1,&position,&direction);assert(direction==1);rp_dx_reports(0,now);
 rp_dx_scan(-1,now++,0,2,&position,&direction);assert(direction==0);rp_dx_reports(0,now);assert(reports[1][0]==0);
 w[2]=50;write_words(w);reverse_gap.reset();rp_dx_scan(1,now++,0,3,&position,&direction);assert(direction==1);rp_dx_reports(0,now);rp_dx_scan(-1,now++,0,4,&position,&direction);assert(direction==0);rp_dx_reports(0,now);assert(reports[1][0]==0);
 printf("FIX VERIFIED: mode-local reverse gap is stored/read as 50ms, and LR2 scan holds neutral within the mode-local 50ms gap (global gap=0).\n");
}
"""
with tempfile.TemporaryDirectory(prefix='beef-audit-edge-') as t:
 t=Path(t);objects=[]
 for n,p in [('protocol',src/'dxoller/protocol.c'),('aes',src/'dxoller/vendor/aes.c'),('runtime',src/'beef_runtime.c')]:
  obj=t/(n+'.o');objects.append(str(obj));subprocess.run(['gcc','-std=c11','-O2','-Wall','-Wextra','-Werror','-c',str(p),'-o',str(obj)],check=True)
 p=t/'audit.cpp';p.write_text(pre+'\n'+stripped(r/'at90usb1286/dxoller_settings.cpp')+'\n'+stripped(src/'rp_dxoller/rp_dxoller.cpp')+'\n'+helpers+main,encoding='utf-8');exe=t/'audit.exe'
 subprocess.run(['g++','-std=c++11','-O2','-Wall','-Wextra','-Werror','-Wno-misleading-indentation','-DBEEF_DX_RP2354B=1','-DDXOLLER_COMPAT=1','-I'+str(src),'-I'+str(r/'at90usb1286'),str(p),*objects,'-o',str(exe)],check=True)
 for case in ['1']:subprocess.run([str(exe),case],check=True)
