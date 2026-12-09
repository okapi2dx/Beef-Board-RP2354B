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
static void write_words(const uint16_t w[25]) {
  request(0x0e,53);packet[3]=1;
  for(unsigned i=0;i<25;++i){packet[4+2*i]=w[i]&255;packet[5+2*i]=w[i]>>8;}
  exchange();
}
int main() {
  uint8_t key[16]={0};AES_init_ctx(&session.cipher,key);session.established=1;
  current_config.unrelated=0xa3;current_config.tt_sustain_ms=150;current_config.button_led_brightness=70;
  for(unsigned i=0;i<7;++i){current_config.iidx_keys.button_debounce[i]=i*11;current_config.sdvx_keys.button_release_debounce[i]=i*13;}
  dx_mapped_settings initial=snapshot();uint16_t words[25];dx_settings_words(&initial,words);
  assert(words[0]==8 && words[1]==7 && words[3]==150 && words[6]==70);
  request(0x0e,3);exchange();assert(reply[0]==53 && reply[1]==0x0e && reply[4]==8 && reply[6]==7);
  words[4]=1;write_words(words);assert(reply[1]==5 && saves==0);words[4]=0;
  /* No-op global writes preserve unequal/sub-ms individual debounce settings. */
  write_words(words);assert(reply[1]==0x0e && saves==0);
  words[3]=200;words[6]=30;write_words(words);
  assert(reply[1]==0x0e && saves==1 && current_config.unrelated==0xa3);
  assert(current_config.iidx_keys.button_debounce[3]==33 && current_config.tt_sustain_ms==200);
  words[0]=16;words[1]=0;write_words(words);assert(saves==2);
  for(unsigned i=0;i<7;++i)assert(current_config.sdvx_keys.button_release_debounce[i]==160 && current_config.iidx_keys.button_debounce[i]==0);
  config before=current_config;words[1]=17;write_words(words);
  assert(reply[1]==5 && !memcmp(&before,&current_config,sizeof(before)) && saves==2);
  words[1]=0;words[12]=8;write_words(words);assert(reply[1]==5 && saves==2);words[12]=9;words[11]=3;write_words(words);assert(reply[1]==5 && saves==2);
  words[11]=2;words[3]=199;reject_save=true;write_words(words);assert(reply[1]==5 && saves==2);reject_save=false;
  request(0x16,4);packet[4]=0;exchange();assert(reply[0]==54 && reply[1]==0x16 && reply[4]==0 && reply[16]==0);
  request(0x16,4);packet[4]=1;exchange();assert(reply[4]==16 && reply[6]==16 && reply[10]==255 && reply[12]==255 && reply[16]==100);
  request(0x16,4);packet[4]=2;exchange();assert(reply[1]==5);
  request(0x0d,2);exchange();assert(reply[1]==0x0d && !memcmp(reply+3,"Beefboard-AVR-V1.02",18));
  for(unsigned mode=0;mode<6;++mode) {
    request(0x0f,4);packet[4]=mode;exchange();assert(reply[0]==54 && reply[4]==mode && reply[11]==200);
    request(0x10,4);packet[4]=mode;exchange();assert(reply[0]==29 && reply[4]==mode);
    for(unsigned i=0;i<25;++i)assert(reply[5+i]==1);
  }
  request(0x0f,4);packet[4]=6;exchange();assert(reply[1]==5);
  for(unsigned cmd: {0x12u,0x13u}) {
    request(cmd,4);exchange();assert(reply[0]==4 && reply[1]==cmd && reply[4]==(cmd==0x12?1:0));
    request(cmd,4);packet[3]=1;packet[4]=6;exchange();assert(reply[1]==5);
  }
  for(unsigned cmd:{0x12u,0x13u}){request(cmd,3);exchange();assert(reply[0]==4 && reply[1]==cmd && reply[3]==0);}
  request(0x22,3);exchange();assert(reply[0]==14 && reply[1]==0x22 && !memcmp(reply+3,"BEEFAVR1",8));
  request(0x22,3);packet[3]=1;exchange();assert(reply[1]==5);
  assert(saves==2);
  for(unsigned token=0;token<256;++token) {
    request(0x15,9);packet[2]=token;memcpy(packet+3,"XXCCVBN",7);exchange();
    assert(reply[0]==50 && reply[1]==0x15 && reply[2]==token);
    for(unsigned i=3;i<63;++i)assert(reply[i]==(i==42 || i==43?1:0));
  }
  for(unsigned key=0;key<7;++key) {
    button_state=1u<<key;
    request(0x15,9);memcpy(packet+3,"XXCCVBN",7);exchange();
    for(unsigned offset=3;offset<63;++offset)
      assert(reply[offset]==(offset==5+key || offset==42 || offset==43?1:0));
  }
  button_state=0x7ff;
  request(0x15,9);memcpy(packet+3,"XXCCVBN",7);exchange();
  for(unsigned offset=3;offset<63;++offset)
    assert(reply[offset]==((offset>=3 && offset<14) || offset==42 || offset==43?1:0));
  button_state=0;
  assert(saves==2); // heartbeat cannot save or reset configuration
  request(0x15,9);memcpy(packet+3,"XXCCVBX",7);packet[63]=dx_checksum(packet+1,packet[0]);
  memset(reply,0x94,64);
  assert(dxoller_settings_exchange(&session,packet,reply)==DX_BAD_ARGUMENT && reply[0]==0x94);
  // Update/reset paths cannot be made valid by a successful heartbeat.
  for(unsigned cmd: {0x0au,0x04u,0x1du,0x1eu}) {
    request(cmd,3);packet[3]=1;exchange();assert(reply[1]==5 && saves==2);
  }
  // Reverse interval persists in reserved bytes; preserve multiplier bytes.
  current_config.sdvx_keys.padding[0]=0xe8;current_config.sdvx_keys.padding[1]=3;
  current_config.sdvx_keys.padding[2]=99;current_config.sdvx_keys.padding[3]=0;
  dx_mapped_settings gap_before=snapshot();assert(gap_before.reverse_gap_ms==0);
  dx_settings_words(&gap_before,words);words[2]=8;write_words(words);
  assert(reply[1]==0x0e && saves==3);
  assert(current_config.sdvx_keys.padding[0]==0xe8 && current_config.sdvx_keys.padding[1]==3);
  assert(current_config.sdvx_keys.padding[2]==8 && current_config.sdvx_keys.padding[3]==0xd7);
  request(0x0e,3);exchange();assert(reply[8]==8 && reply[13]==0);
  write_words(words);assert(saves==3);
  words[2]=256;write_words(words);assert(reply[1]==5 && saves==3);
  words[2]=0;write_words(words);assert(reply[1]==0x0e && saves==4);
  dx_mapped_settings counts_before=snapshot();dx_settings_words(&counts_before,words);
  words[10]=6;words[15]=4;write_words(words);
  assert(reply[1]==0x0e && saves==4); // separate EEPROM; legacy config untouched
  scratch_loaded=false;dx_mapped_settings reloaded=snapshot();
  assert(reloaded.start_counts==6 && reloaded.reverse_counts==4);
  request(0x0e,3);exchange();assert(reply[24]==6 && reply[34]==4);
  words[10]=51;write_words(words);assert(reply[1]==5 && saves==4);
  scratch_memory[4]^=1;scratch_loaded=false;
  reloaded=snapshot();assert(reloaded.start_counts==current_config.tt_deadzone);
  assert(reloaded.reverse_counts==current_config.tt_deadzone);
  dx_mapped_settings ring_before=snapshot();dx_settings_words(&ring_before,words);
  assert(words[7]==100);words[7]=50;write_words(words);
  assert(reply[1]==0x0e && saves==4 && dxoller_rgb_changed());
  assert(!dxoller_rgb_changed());rgb_loaded=false;assert(dxoller_ring_percent()==50);
  request(0x0e,3);exchange();assert(reply[18]==50 && reply[19]==0);
  words[7]=101;write_words(words);assert(reply[1]==5 && dxoller_ring_percent()==50);
  words[7]=0;write_words(words);assert(reply[1]==0x0e && dxoller_ring_percent()==0);
  words[7]=100;write_words(words);assert(reply[1]==0x0e && dxoller_ring_percent()==100);
  scratch_memory[10]^=1;rgb_loaded=false;assert(dxoller_ring_percent()==100);
  float color_values[6]={120,1,0.5f,240,1,1};
  for(unsigned bank=0;bank<5;++bank){
    request(0x1a,28);packet[3]=1;packet[4]=bank;memcpy(packet+5,color_values,24);exchange();assert(reply[1]==0x1a);
    palette_loaded=false;request(0x1a,4);packet[4]=bank;exchange();assert(reply[0]==27);
    assert(!memcmp(reply+4,color_values,24));
  }
  dx_mapped_settings lighting=snapshot();dx_settings_words(&lighting,words);
  words[5]=500;words[13]=4;write_words(words);assert(reply[1]==0x0e);
  assert(current_config.button_led_fade_ms_extended==500);
  palette_loaded=false;assert(snapshot().ring_style==4);
  uint8_t rgb[3];assert(dxoller_rgb_render(0,24,1000,0,rgb));
  assert(rgb[1]>=126 && rgb[0]==0 && rgb[2]==0);
  assert(dxoller_rgb_render(23,24,1000,0,rgb));assert(rgb[2]==255 && rgb[0]==0 && rgb[1]==0);
  words[13]=5;write_words(words);assert(reply[1]==5);
  words[13]=0;words[5]=1001;write_words(words);assert(reply[1]==5);
  color_values[0]=361;request(0x1a,28);packet[3]=1;memcpy(packet+5,color_values,24);exchange();assert(reply[1]==5);
  dx_mapped_settings resolved=snapshot();dx_settings_words(&resolved,words);
  words[9]=2;write_words(words);assert(reply[1]==0x0e && dxoller_resolution()==2);
  words[9]=4;write_words(words);assert(reply[1]==5);
  button_state=1u<<10;diagnostics.raw_position=123;diagnostics.output_position=45;diagnostics.direction=-1;dxoller_preview_step(45);
  request(0x15,9);memcpy(packet+3,"XXCCVBN",7);exchange();assert(reply[13]==1 && reply[25]==45 && reply[26]==1 && reply[27]==45 && reply[28]==0 && reply[29]==45);
  uint8_t preview_options[4];dxoller_hid_options(preview_options);
  for(unsigned axis=0;axis<2;++axis)for(unsigned reverse=0;reverse<2;++reverse){
    hid_options[0]=axis;hid_options[1]=reverse;
    for(unsigned position=0;position<256;++position){
      diagnostics.raw_position=123;diagnostics.output_position=position;dxoller_preview_position=position;
      request(0x15,9);memcpy(packet+3,"XXCCVBN",7);exchange();
      const unsigned expected=reverse?65535u-position:position;
      assert((unsigned(reply[28])*256u+reply[29])==expected);
      assert(reply[25]==position);
    }
  }
  dxoller_preview_position=65530;dxoller_preview_step(10);assert(dxoller_preview_position==4);
  dxoller_preview_step(-5);assert(dxoller_preview_position==65535);
  dxoller_preview_step(-70000);assert(dxoller_preview_position==uint16_t(65535L-70000L));
  memcpy(hid_options,preview_options,4);diagnostics.output_position=45;dxoller_preview_position=45;
  request(0x19,54);packet[3]=1;packet[4]=4;
  for(unsigned i=0;i<14;++i)packet[5+i]=i==9?0:i+4;
  packet[28]=1;
  exchange();assert(reply[1]==0x19 && current_config.iidx_keys.key_codes[7]==11 && current_config.iidx_keys.key_codes[0]==4);
  request(0x19,4);packet[4]=4;exchange();assert(reply[0]==53);
  for(unsigned i=0;i<14;++i)assert(reply[4+i]==(i==9?0:i+4));
  request(0x12,4);packet[3]=1;packet[4]=4;exchange();assert(reply[1]==0x12 && current_config.iidx_input_mode==InputMode::Keyboard && current_config.digital_tt);
  request(0x12,4);packet[3]=1;packet[4]=1;exchange();assert(reply[1]==0x12 && current_config.iidx_input_mode==InputMode::Joystick && !current_config.digital_tt);
  dx_mapped_settings global_snapshot=snapshot();dx_settings_words(&global_snapshot,words);words[3]=37;words[13]=1;
  request(0x0f,54);packet[3]=1;packet[4]=1;memcpy(packet+5,words,50);exchange();assert(reply[1]==0x0f);
  request(0x10,29);packet[3]=1;packet[4]=1;memset(packet+5,1,25);packet[8]=0;packet[18]=0;exchange();assert(reply[1]==0x10);
  assert(dxoller_effective_word(3,200)==37 && dxoller_effective_word(6,70)==70);
  assert(dxoller_effective_word(13,4)==1);profiles_loaded=false;assert(dxoller_effective_word(3,200)==37);
  config effective=current_config;dxoller_input_config(&effective);assert(effective.tt_sustain_ms==37 && current_config.tt_sustain_ms!=37);
  current_config.iidx_input_mode=InputMode::Keyboard;assert(dxoller_effective_word(3,200)==200);
  request(0x1c,6);packet[3]=1;packet[4]=1;packet[5]=0;packet[6]=1;exchange();assert(reply[1]==0x1c && dxoller_buttons_enabled() && !dxoller_ring_enabled());
  dxoller_lighting_activity(60001,0,0);assert(!dxoller_buttons_enabled());
  dxoller_lighting_activity(60002,1,0);assert(dxoller_buttons_enabled() && !dxoller_ring_enabled());
  request(0x1c,6);packet[3]=1;packet[4]=0;packet[5]=1;packet[6]=0;exchange();assert(dxoller_ring_enabled() && !dxoller_buttons_enabled());
  request(0x1c,3);exchange();assert(reply[3]==0 && reply[4]==1 && reply[5]==0);
  request(0x11,3);packet[3]=9;exchange();assert(reply[1]==0x11 && current_config.tt_sustain_ms==50);
  float bar_values[6]={0,1,1,240,1,1};
  request(0x21,27);packet[3]=1;memcpy(packet+4,bar_values,24);exchange();assert(reply[1]==0x21);
  bar_loaded=false;request(0x21,4);exchange();assert(reply[1]==0x21 && !memcmp(reply+4,bar_values,24));
  dxoller_bar_render(8,16,61000,0,rgb);dxoller_bar_render(8,16,61001,1,rgb);assert(rgb[0] || rgb[1] || rgb[2]);
  dxoller_bar_render(8,16,61502,0,rgb);assert(!rgb[0] && !rgb[1] && !rgb[2]);
  dxoller_bar_render(8,16,61503,0x1800,rgb);assert(!rgb[0] && !rgb[1] && !rgb[2]);
  request(0x19,54);packet[3]=1;packet[4]=1;packet[7]=1;packet[8]=2;packet[10]=1;packet[11]=1;exchange();assert(reply[1]==0x19);
  uint8_t hid_opts[4];dxoller_hid_options(hid_opts);assert(hid_opts[0]==1 && hid_opts[1]==1 && hid_opts[3]==1);
  request(0x19,54);packet[3]=1;packet[4]=4;packet[28]=0;packet[29]=1;packet[30]=1;exchange();assert(reply[1]==0x19);
  uint8_t keyboard_opts[3];dxoller_keyboard_options(keyboard_opts);assert(!keyboard_opts[0] && keyboard_opts[1] && keyboard_opts[2]);
  request(0x19,54);packet[3]=1;packet[4]=2;packet[5]=4;packet[6]=5;packet[12]=1;packet[13]=1;exchange();assert(reply[1]==0x19);
  uint8_t lr2_opts[4];dxoller_lr2_options(lr2_opts);assert(lr2_opts[0]==4 && lr2_opts[1]==5 && lr2_opts[2] && lr2_opts[3]);
  request(0x19,54);packet[3]=1;packet[4]=3;packet[5]=4;packet[6]=5;packet[7]=1;packet[8]=1;packet[14]=0;exchange();assert(reply[1]==0x19);
  uint8_t bea_opts[5];dxoller_beatoraja_options(bea_opts);assert(bea_opts[2] && bea_opts[3] && !bea_opts[4]);
  request(0x12,4);packet[3]=1;packet[4]=3;exchange();assert(reply[1]==0x12 && dxoller_run_mode()==3 && current_config.digital_tt);
  request(0x15,9);memcpy(packet+3,"XXCCVBN",7);exchange();assert(reply[27]==127 && reply[28]==255 && reply[29]==210);
  request(0x13,4);packet[3]=1;packet[4]=1;exchange();assert(reply[1]==0x13 && dxoller_role()==1);
  request(0x22,3);exchange();assert(reply[0]==14 && reply[14]==1);
  request(0x11,3);packet[3]=0xff;exchange();assert(reply[1]==0x11 && dxoller_role()==0 && dxoller_ring_percent()==100);
  return 0;
}

