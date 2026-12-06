"""Test actual AVR settings adapter with an in-memory config_save substitute."""
from pathlib import Path
import subprocess,tempfile,os
root=Path(__file__).resolve().parents[1];src=root/'src/dxoller'
body=(root/'at90usb1286/dxoller_settings.cpp').read_text()
body='\n'.join(line for line in body.splitlines() if not line.startswith('#include'))
with tempfile.TemporaryDirectory(prefix='beef-settings-') as tmp:
    tmp=Path(tmp);objects=[]
    for name,file in [('protocol',src/'protocol.c'),('aes',src/'vendor/aes.c')]:
        obj=tmp/(name+'.o');objects.append(str(obj))
        subprocess.run(['gcc','-O2','-Wall','-Wextra','-Werror','-c',str(file),'-o',str(obj)],check=True)
    test=tmp/'adapter.cpp'
    test.write_text('#define DXOLLER_COMPAT 1\n#include <initializer_list>\n'+
        (root/'tests/dxoller_settings_stubs.h').read_text()+body+'\n'+
        (root/'tests/dxoller_settings_cases.h').read_text())
    exe=tmp/('test.exe' if os.name=='nt' else 'test')
    subprocess.run(['g++','-std=c++11','-O2','-Wall','-Wextra','-Werror','-I'+str(src),str(test),*objects,'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('PASS AVR settings adapter: actual read/write, units, limits, partial preservation, invalid edits, save rejection')
