"""Actual AVR transport + settings adapter + C codec, with USB/EEPROM stubs."""
from pathlib import Path
import subprocess,tempfile,os
root=Path(__file__).resolve().parents[1];src=root/'src/dxoller'
def body(name):
    return '\n'.join(x for x in (root/'at90usb1286'/name).read_text().splitlines()
                     if not x.startswith('#include'))
stubs=(root/'tests/dxoller_usb_stubs.h').read_text()
stubs='\n'.join(x for x in stubs.splitlines() if not x.startswith('static dx_result dxoller_settings_exchange'))
cases=(root/'tests/dxoller_usb_cases.h').read_text().replace('cmd==1 || cmd==2 || cmd==0x15','cmd==1 || cmd==2 || cmd==0x0d || cmd==0x11 || cmd==0x15')
cases=cases.replace('  /* No passthrough to legacy bootloader feature report. */', r'''
  // Original V4.9 connection continues past model identification with these
  // one-read requests. Any duplicated rejection here stalls the next write.
  for(unsigned cmd:{0x13u,0x22u,2u}){
    memset(incoming,0,64);incoming[0]=cmd==2?2:3;incoming[1]=cmd;incoming[2]=0x66;
    incoming[63]=dx_checksum(incoming+1,incoming[0]);
    for(unsigned i=0;i<64;i+=16)AES_ECB_encrypt(&aes,incoming+i);
    unsigned previous=sent;submit();dxoller_usb_task();
    assert(sent==previous+1 && !response_pending && replies_remaining==0);
    for(unsigned i=0;i<64;i+=16)AES_ECB_decrypt(&aes,outgoing+i);
    assert(outgoing[1]==cmd && outgoing[2]==0x66 && saves==0);
    if(cmd==0x13)assert(outgoing[0]==4 && outgoing[3]==0 && outgoing[4]==0);
    if(cmd==0x22)assert(outgoing[0]==14 && !memcmp(outgoing+3,"BEEFAVR1",8));
  }
  /* No passthrough to legacy bootloader feature report. */
''')
cases=cases.replace('  dxoller_usb_reset();assert(!session.established', '''
  memset(incoming,0,64);incoming[0]=9;incoming[1]=0x15;incoming[2]=0x91;
  memcpy(incoming+3,"XXCCVBN",7);incoming[63]=dx_checksum(incoming+1,9);
  unsigned before_sent=sent;
  submit();dxoller_usb_task();
  assert(sent==before_sent+1 && outgoing[0]==50 && outgoing[1]==0x15 && outgoing[2]==0x91);
  assert(outgoing[63]==dx_checksum(outgoing+1,50) && saves==0);
  dxoller_usb_reset();assert(!session.established''')

cases=cases.replace('  return 0;', r"""
  auto handshake=[&](){
    USB_DeviceState=DEVICE_STATE_Configured;ready=true;
    memset(incoming,0,64);incoming[0]=42;incoming[1]=1;incoming[2]=0x42;
    incoming[63]=dx_checksum(incoming+1,42);submit();dxoller_usb_task();
    assert(session.established && !response_pending);
  };
  handshake();
  // The native defaults request must have a single ACK, followed by a clean
  // settings read and commit barrier. No duplicate errors may remain queued.
  for(unsigned cmd:{0x1bu,0x0eu,0x11u}){
    memset(incoming,0,64);incoming[0]=cmd==0x11?2:3;incoming[1]=cmd;incoming[2]=0x4a;
    if(cmd==0x1b)incoming[3]=0xff;
    incoming[63]=dx_checksum(incoming+1,incoming[0]);for(unsigned i=0;i<64;i+=16)AES_ECB_encrypt(&aes,incoming+i);
    unsigned before=sent;submit();dxoller_usb_task();
    assert(sent==before+1 && !response_pending && !replies_remaining && !reconnect_state);
    for(unsigned i=0;i<64;i+=16)AES_ECB_decrypt(&aes,outgoing+i);
    assert(outgoing[1]==cmd && outgoing[2]==0x4a);
    if(cmd==0x0e)assert(outgoing[0]==53 && outgoing[10]==50 && outgoing[14]==200);
  }
  for(unsigned mode:{2u,3u,1u,4u,2u,1u}){
    handshake();dxoller_mode=true;
    memset(incoming,0,64);incoming[0]=4;incoming[1]=0x12;incoming[2]=0x42;incoming[3]=1;incoming[4]=mode;
    incoming[63]=dx_checksum(incoming+1,4);for(unsigned i=0;i<64;i+=16)AES_ECB_encrypt(&aes,incoming+i);
    submit();ready=false;dxoller_usb_task();assert(response_pending && reconnect_state==1);
    const unsigned before_detach=detach_count,before_attach=attach_count;
    dxoller_usb_reconnect_task(0xfffffff0u);assert(detach_count==before_detach);
    ready=true;dxoller_usb_task();assert(!response_pending);
    for(unsigned i=0;i<64;i+=16)AES_ECB_decrypt(&aes,outgoing+i);
    assert(outgoing[1]==0x12 && outgoing[3]==1);
    ready=false;dxoller_usb_reconnect_task(0xfffffff0u);assert(detach_count==before_detach);
    ready=true;dxoller_usb_reconnect_task(0xfffffff0u);
    assert(detach_count==before_detach+1 && reconnect_state==2 && !session.established);
    assert(dxoller_run_mode()==mode && dxoller_mode);
    assert(!dxoller_usb_reconnect_task(uint32_t(0xfffffff0u+299u)) && attach_count==before_attach);
    assert(dxoller_usb_reconnect_task(uint32_t(0xfffffff0u+300u)) && attach_count==before_attach+1 && reconnect_state==0);
    handshake();
    // Choosing the already selected mode must not disconnect a healthy session.
    memset(incoming,0,64);incoming[0]=4;incoming[1]=0x12;incoming[3]=1;incoming[4]=mode;
    incoming[63]=dx_checksum(incoming+1,4);for(unsigned i=0;i<64;i+=16)AES_ECB_encrypt(&aes,incoming+i);
    submit();dxoller_usb_task();assert(reconnect_state==0);
  }
  // A rejected mode write must leave USB attached.
  handshake();reject_save=true;
  memset(incoming,0,64);incoming[0]=4;incoming[1]=0x12;incoming[3]=1;incoming[4]=2;
  incoming[63]=dx_checksum(incoming+1,4);for(unsigned i=0;i<64;i+=16)AES_ECB_encrypt(&aes,incoming+i);
  submit();dxoller_usb_task();assert(!reconnect_state);dxoller_usb_task();dxoller_usb_task();reject_save=false;
  reconnect_state=1;dxoller_usb_reset();assert(!reconnect_state);
  return 0;
""")

with tempfile.TemporaryDirectory(prefix='beef-stack-') as tmp:
    tmp=Path(tmp);objects=[]
    for name,path in [('protocol',src/'protocol.c'),('aes',src/'vendor/aes.c')]:
        obj=tmp/(name+'.o');objects.append(str(obj))
        subprocess.run(['gcc','-O2','-Wall','-Wextra','-Werror','-c',str(path),'-o',str(obj)],check=True)
    test=tmp/'stack.cpp'
    test.write_text('#define DXOLLER_COMPAT 1\n#include <initializer_list>\n'+stubs+'\n'+
        (root/'tests/dxoller_settings_stubs.h').read_text()+'\n'+
        body('dxoller_settings.cpp')+'\n'+body('dxoller_usb.cpp')+'\n'+cases)
    exe=tmp/('test.exe' if os.name=='nt' else 'test')
    subprocess.run(['g++','-std=c++11','-O2','-Wall','-Wextra','-Werror','-I'+str(src),str(test),*objects,'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('PASS actual full AVR stack: queue, codec, adapter, native V4.9 post-model startup sequence, queue, heartbeat, mode reconnect after ACK, same-mode/rejected writes, timer wrap')

