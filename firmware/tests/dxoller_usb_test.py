"""Compile the actual AVR transport body against deterministic USB stubs."""
from pathlib import Path
import os, subprocess, tempfile
root=Path(__file__).resolve().parents[1]
src=root/'src/dxoller'
body=(root/'at90usb1286/dxoller_usb.cpp').read_text(encoding='utf-8')
body='\n'.join(line for line in body.splitlines() if not line.startswith('#include'))
with tempfile.TemporaryDirectory(prefix='beef-dx-usb-') as tmp:
    tmp=Path(tmp)
    test=tmp/'test.cpp'
    test.write_text('#define DXOLLER_COMPAT 1\n'+
        (root/'tests/dxoller_usb_stubs.h').read_text()+'\nstatic uint8_t dxoller_run_mode(){return 1;}\n'+body+'\n'+
        (root/'tests/dxoller_usb_cases.h').read_text(),encoding='utf-8')
    objects=[]
    for name,path in [('protocol',src/'protocol.c'),('aes',src/'vendor/aes.c')]:
        obj=tmp/(name+'.o');objects.append(str(obj))
        subprocess.run([os.environ.get('CC','gcc'),'-std=c11','-O2','-Wall','-Wextra','-Werror',
                        '-c',str(path),'-o',str(obj)],check=True)
    exe=tmp/('test.exe' if os.name=='nt' else 'test')
    subprocess.run([os.environ.get('CXX','g++'),'-std=c++11','-O2','-Wall','-Wextra','-Werror',
                    '-I'+str(src),str(test),*objects,'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('PASS production DX USB: handshake, identity, backpressure, reset, feature isolation and update rejection')
