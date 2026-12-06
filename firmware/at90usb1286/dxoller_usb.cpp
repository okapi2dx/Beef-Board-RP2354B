#include "dxoller_usb.h"
#if DXOLLER_COMPAT
#include "../src/dxoller/protocol.h"
#include "dxoller_settings.h"

bool dxoller_mode;
static dx_session session;
static uint8_t request[64], response[64];
/* Control requests run from LUFA's USB ISR; the main loop services the queue. */
static volatile bool request_pending, response_pending;
static uint8_t replies_remaining;
// 1 waits for the acknowledged IN bank to be consumed; 2 is detached.
static volatile uint8_t reconnect_state;
static uint32_t reconnect_since;
bool dxoller_usb_reconnect_task(uint32_t now) {
  if(reconnect_state==1 && !request_pending && !response_pending){
    Endpoint_SelectEndpoint(CONFIG_IN_EPADDR);
    if(Endpoint_IsINReady()){
      reconnect_state=2;reconnect_since=now;
      USB_Detach();USB_DeviceState=DEVICE_STATE_Unattached;dxoller_usb_reset();
    }
  }else if(reconnect_state==2 && uint32_t(now-reconnect_since)>=300u){
    reconnect_state=0;USB_DeviceState=DEVICE_STATE_Powered;USB_Attach();return true;
  }
  return false;
}

void dxoller_usb_reset() {
  if(reconnect_state!=2)reconnect_state=0;
  dx_session_reset(&session);
  request_pending = response_pending = false;
  replies_remaining = 0;
  memset(request, 0, sizeof(request));
  memset(response, 0, sizeof(response));
}

bool dxoller_usb_control() {
  if (USB_ControlRequest.wIndex != INTERFACE_ID_Config) return false;
  /* Standard GET_DESCRIPTOR requests must reach LUFA enumeration handling.
   * Idle/protocol class requests also remain with LUFA's HID handler. */
  if ((USB_ControlRequest.bmRequestType & 0x60) != REQTYPE_CLASS) return false;
  if (USB_ControlRequest.bRequest != HID_REQ_SetReport &&
      USB_ControlRequest.bRequest != 1 /* HID GET_REPORT */) return false;
  /* This personality intentionally rejects every legacy feature command,
   * especially the Beef bootloader/reset command IDs on the same MI03.
   */
  if (USB_ControlRequest.bRequest == HID_REQ_SetReport &&
      USB_ControlRequest.bmRequestType == (REQDIR_HOSTTODEVICE | REQTYPE_CLASS | REQREC_INTERFACE) &&
      USB_ControlRequest.wValue == 0x0200 && USB_ControlRequest.wLength == 64 &&
      !request_pending && !response_pending) {
    Endpoint_ClearSETUP();
    if (Endpoint_Read_Control_Stream_LE(request, sizeof(request)) != ENDPOINT_RWCSTREAM_NoError) {
      Endpoint_StallTransaction();
      return true;
    }
    Endpoint_ClearIN();
    request_pending = true;
    return true;
  }
  Endpoint_StallTransaction();
  return true;
}

void dxoller_usb_task() {
  if (USB_DeviceState != DEVICE_STATE_Configured) return;
  if (request_pending) {
    /* Prototype: synchronous crypto once per request, outside USB control
     * handler. Input latency under repeated requests is not yet qualified.
     */
    dx_result result = dx_readonly_exchange(&session, request, 64,
      "SS900_PHOENIXWAN_V10_20260722", response);
    replies_remaining = 1;
    if (result == DX_UNSUPPORTED) {
      const uint8_t previous_mode=dxoller_run_mode();
      result = dxoller_settings_exchange(&session, request, response);
      if (result == DX_OK) {
        uint8_t header[16], command[16];
        memcpy(header,response,sizeof(header));
        memcpy(command,request,sizeof(command));
        AES_ECB_decrypt(&session.cipher,header);
        AES_ECB_decrypt(&session.cipher,command);
        // Native Classic resets after a mode change. Re-enumerate this fixed
        // composite personality after the ACK, retaining DX boot selection.
        if(header[1]==0x12 && header[0]==3 && header[3]==1 &&
           command[0]==4 && command[3]==1 && command[4]!=previous_mode)
          reconnect_state=1;
        /* V4.7 exchange (0x3e730) consumes three reports when command 5
         * rejects a request. One rejection followed by silence costs two
         * 500 ms timeouts. Supply exactly that bounded rejection burst;
         * never pretend an unsupported read/write succeeded. Command 5
         * itself matches on the first read, so must not leave duplicates. */
        if(header[0]==3 && header[1]==5 && header[3]==1 && command[1]!=5)
          replies_remaining = 3;
      }
    }
    response_pending = result == DX_OK;
    request_pending = false;
  }
  if (!response_pending) return;
  Endpoint_SelectEndpoint(CONFIG_IN_EPADDR);
  if (!Endpoint_IsINReady()) return;
  Endpoint_Write_Stream_LE(response, sizeof(response), nullptr);
  Endpoint_ClearIN();
  response_pending = --replies_remaining != 0;
}
#endif
