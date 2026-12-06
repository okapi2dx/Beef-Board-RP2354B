static void submit() {
  selected=0;stalled=false;
  USB_ControlRequest={3,0x200,64,9,0x21};
  assert(dxoller_usb_control());assert(!stalled);
}
int main() {
  dxoller_usb_reset();
  USB_ControlRequest={3,0x2200,255,6,0x81};stalled=false;
  assert(!dxoller_usb_control() && !stalled); // standard report descriptor
  USB_ControlRequest={3,0,0,10,0x21};
  assert(!dxoller_usb_control() && !stalled); // HID SET_IDLE stays with LUFA
  uint8_t seed[16]={0}, boot[16]={7,8,12,67,54,87,89,54,32,12,9,0,0,0,0,0};
  AES_ctx aes;AES_init_ctx(&aes,boot);AES_ECB_encrypt(&aes,seed);AES_init_ctx(&aes,seed);
  incoming[0]=42;incoming[1]=1;incoming[2]=0x42;
  for(unsigned i=19;i<43;++i)incoming[i]=i;
  incoming[63]=dx_checksum(incoming+1,42);
  submit();assert(request_pending && !session.established);
  /* Backpressure retains one response, rejects another request. */
  ready=false;dxoller_usb_task();assert(response_pending && session.established && sent==0);
  selected=0;assert(dxoller_usb_control() && stalled);
  ready=true;dxoller_usb_task();assert(sent==1 && !response_pending);
  for(unsigned i=0;i<64;i+=16)AES_ECB_decrypt(&aes,outgoing+i);
  assert(outgoing[0]==2 && outgoing[1]==1 && outgoing[2]==0x42);
  memset(incoming,0,64);incoming[0]=2;incoming[1]=2;incoming[63]=2;
  for(unsigned i=0;i<64;i+=16)AES_ECB_encrypt(&aes,incoming+i);
  submit();dxoller_usb_task();assert(sent==2);
  for(unsigned i=0;i<64;i+=16)AES_ECB_decrypt(&aes,outgoing+i);
  assert(outgoing[1]==2 && memcmp(outgoing+3,"SS900_PHOENIXWAN_V10_20260722",26)==0);
  /* No passthrough to legacy bootloader feature report. */
  selected=0;stalled=false;USB_ControlRequest.wValue=0x0302;
  assert(dxoller_usb_control() && stalled);
  for(unsigned cmd=0;cmd<=255;++cmd) {
    if(cmd==1 || cmd==2 || cmd==0x15)continue;
    memset(incoming,0,64);incoming[0]=2;incoming[1]=cmd;incoming[2]=0x37;
    incoming[63]=dx_checksum(incoming+1,2);
    for(unsigned i=0;i<64;i+=16)AES_ECB_encrypt(&aes,incoming+i);
    submit();dxoller_usb_task();
    unsigned first_sent=sent;
    if(cmd!=5) {
      assert(response_pending && replies_remaining==2);
      ready=false;dxoller_usb_task();assert(sent==first_sent);
      ready=true;dxoller_usb_task();dxoller_usb_task();
      assert(sent==first_sent+2);
    }
    assert(!response_pending && replies_remaining==0);
    for(unsigned i=0;i<64;i+=16)AES_ECB_decrypt(&aes,outgoing+i);
    assert(outgoing[1]==5 && outgoing[2]==0x37 && outgoing[3]==1);
  }
  dxoller_usb_reset();assert(!session.established && !response_pending && !request_pending);
  USB_ControlRequest.wIndex=0;assert(!dxoller_usb_control());
  return 0;
}
