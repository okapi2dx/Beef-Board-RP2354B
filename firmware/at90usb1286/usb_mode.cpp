#include "usb_mode.h"
#if DXOLLER_COMPAT
#include <avr/eeprom.h>
#include "beef.h"
#include "dxoller_usb.h"

// Independent of normal config, DX settings (512..1343) and DX base (1536+).
static const uint16_t mode_address=1400;
static_assert(mode_address>=512+832 && mode_address+3<=1536,"Mode preference overlaps settings");
static bool loaded,saved;
static volatile uint8_t pending=255,status;
static bool reboot_wait;
static uint32_t reboot_since;
static const uint8_t magic[8]={'B','E','E','F','U','S','B','1'};
static uint8_t sum(const uint8_t *p){uint8_t n=0;for(uint8_t i=0;i<15;++i)n+=p[i];return n;}
bool usb_mode_saved(){
  if(!loaded){loaded=true;
    const uint8_t v=eeprom_read_byte((const uint8_t*)(mode_address+1));
    saved=eeprom_read_byte((const uint8_t*)mode_address)==0xbc && v<=1 &&
      eeprom_read_byte((const uint8_t*)(mode_address+2))==uint8_t(v^0xa7) && v;
  }
  return saved;
}
bool usb_mode_control(){
  if(USB_ControlRequest.wIndex!=INTERFACE_ID_Lights ||
     USB_ControlRequest.wValue!=0x0300 || USB_ControlRequest.wLength!=16)return false;
  const bool get=USB_ControlRequest.bRequest==1 && USB_ControlRequest.bmRequestType==0xa1;
  const bool set=USB_ControlRequest.bRequest==9 && USB_ControlRequest.bmRequestType==0x21;
  if(!get && !set)return false;
  uint8_t data[16]={};
  if(get){
    memcpy(data,magic,8);data[8]=1;data[9]=dxoller_mode;data[10]=saved;
    data[11]=pending;data[12]=status;data[15]=sum(data);
    Endpoint_ClearSETUP();Endpoint_Write_Control_Stream_LE(data,16);Endpoint_ClearOUT();
  }else{
    Endpoint_ClearSETUP();
    if(Endpoint_Read_Control_Stream_LE(data,16)!=ENDPOINT_RWCSTREAM_NoError ||
       memcmp(data,magic,8) || data[8]!=1 || data[9]>1 || pending!=255 ||
       data[10] || data[11] || data[12] || data[13] || data[14] || data[15]!=sum(data)){
      Endpoint_StallTransaction();return true;
    }
    pending=data[9];status=1;Endpoint_ClearIN();
  }
  return true;
}
void usb_mode_task(uint32_t now){
  if(reboot_wait){if(uint32_t(now-reboot_since)>=80u)reboot();return;}
  if(pending>1)return;
  const uint8_t target=pending;
  eeprom_update_byte((uint8_t*)mode_address,0);
  eeprom_update_byte((uint8_t*)(mode_address+1),target);
  eeprom_update_byte((uint8_t*)(mode_address+2),target^0xa7);
  eeprom_update_byte((uint8_t*)mode_address,0xbc);
  loaded=false;usb_mode_saved();
  if(eeprom_read_byte((const uint8_t*)mode_address)!=0xbc ||
     eeprom_read_byte((const uint8_t*)(mode_address+1))!=target ||
     eeprom_read_byte((const uint8_t*)(mode_address+2))!=uint8_t(target^0xa7) || saved!=bool(target)){status=2;pending=255;return;}
  if(dxoller_mode!=bool(target)){reboot_wait=true;reboot_since=now;}
  else{status=0;pending=255;}
}
#endif
