#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "protocol.h"
enum { INTERFACE_ID_Config=3, HID_REQ_SetReport=9, REQDIR_HOSTTODEVICE=0,
  REQTYPE_CLASS=0x20, REQREC_INTERFACE=1, ENDPOINT_RWCSTREAM_NoError=0,
  DEVICE_STATE_Unattached=0, DEVICE_STATE_Powered=1, DEVICE_STATE_Configured=4, CONFIG_IN_EPADDR=0x86 };
static struct { uint16_t wIndex,wValue,wLength; uint8_t bRequest,bmRequestType; } USB_ControlRequest;
static int USB_DeviceState=DEVICE_STATE_Configured;
static bool stalled, ready=true;
static uint8_t incoming[64], outgoing[64], selected;
static unsigned sent;
static void Endpoint_ClearSETUP() {}
static int Endpoint_Read_Control_Stream_LE(void *p, unsigned n) { memcpy(p,incoming,n);return 0; }
static void Endpoint_StallTransaction() {stalled=true;}
static void Endpoint_ClearIN() {if(selected==CONFIG_IN_EPADDR)++sent;}
static void Endpoint_SelectEndpoint(uint8_t ep) {selected=ep;}
static bool Endpoint_IsINReady() {return ready;}
static void Endpoint_Write_Stream_LE(const void *p, unsigned n, void *) {assert(n==64);memcpy(outgoing,p,n);}

static dx_result dxoller_settings_exchange(dx_session *s,const uint8_t p[64],uint8_t r[64]) {return dx_settings_exchange(s,p,64,nullptr,r);}

static unsigned detach_count,attach_count;
static void USB_Detach(){++detach_count;}
static void USB_Attach(){++attach_count;}

void dxoller_usb_reset();
