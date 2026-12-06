static dx_session session;
static uint8_t packet[64],reply[64];
static void exchange() {
  bool plaintext=packet[1]==0x15;
  packet[63]=dx_checksum(packet+1,packet[0]);
  if(!plaintext)for(unsigned i=0;i<64;i+=16)AES_ECB_encrypt(&session.cipher,packet+i);
  assert(dxoller_settings_exchange(&session,packet,reply)==DX_OK);
  if(!plaintext)for(unsigned i=0;i<64;i+=16)AES_ECB_decrypt(&session.cipher,reply+i);
  assert(reply[63]==dx_checksum(reply+1,reply[0]));
}
static void request(uint8_t cmd,uint8_t len) {memset(packet,0,64);packet[0]=len;packet[1]=cmd;packet[2]=0x33;}
int main(int argc,char**argv){
 assert(argc==2);uint8_t key[16]={0};AES_init_ctx(&session.cipher,key);session.established=1;
 switch(argv[1][0]){
 case '1': // Legacy digital joystick configuration; choose the already displayed EAC mode.
  current_config.iidx_input_mode=InputMode::Joystick;current_config.digital_tt=1;
  request(0x12,4);packet[3]=1;packet[4]=1;exchange();assert(reply[1]==0x12 && !current_config.digital_tt);break;
 case '2': // Reset active beatoraja from digital back to its advertised analog default.
  request(0x19,54);packet[3]=1;packet[4]=3;packet[14]=0;exchange();assert(reply[1]==0x19);
  request(0x12,4);packet[3]=1;packet[4]=3;exchange();assert(current_config.digital_tt);
  request(0x11,3);packet[3]=4;exchange();assert(reply[1]==0x11);
  uint8_t options[5];dxoller_beatoraja_options(options);assert(options[4]==1 && !current_config.digital_tt);break;
 case '3': // A failed config save must not be acknowledged as a successful mode change.
  current_config.iidx_input_mode=InputMode::Keyboard;current_config.digital_tt=0;reject_save=true;
  request(0x12,4);packet[3]=1;packet[4]=2;exchange();assert(reply[1]==5);break;
 case '4': // Category reset must not report success if the legacy configuration could not save.
  current_config.button_led_fade_ms_extended=789;reject_save=true;
  request(0x11,3);packet[3]=8;exchange();assert(reply[1]==5);break;
 case '5': // All-reset must propagate the first failed child reset.
  current_config.button_led_fade_ms_extended=789;reject_save=true;
  request(0x11,3);packet[3]=0xff;exchange();assert(reply[1]==5);break;
 }
}
