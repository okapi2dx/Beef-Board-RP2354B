#pragma once
#include "Descriptors.h"
#ifndef DXOLLER_COMPAT
#define DXOLLER_COMPAT 0
#endif

/* Separate boot personality: never mix numbered legacy reports with raw DX. */
const USB_Descriptor_HIDReport_Datatype_t PROGMEM DxollerHIDReport[] = {
  HID_RI_USAGE_PAGE(16, 0xFF00), HID_RI_USAGE(8, 1),
  HID_RI_COLLECTION(8, 1),
    HID_RI_LOGICAL_MINIMUM(8, 0), HID_RI_LOGICAL_MAXIMUM(16, 255),
    HID_RI_REPORT_SIZE(8, 8), HID_RI_REPORT_COUNT(8, 64),
    HID_RI_USAGE(8, 1), HID_RI_INPUT(8, HID_IOF_DATA | HID_IOF_VARIABLE),
    HID_RI_USAGE(8, 2), HID_RI_OUTPUT(8, HID_IOF_DATA | HID_IOF_VARIABLE),
  HID_RI_END_COLLECTION(0)
};
#if DXOLLER_COMPAT
extern bool dxoller_mode;
void dxoller_usb_reset();
bool dxoller_usb_control();
void dxoller_usb_task();
bool dxoller_usb_reconnect_task(uint32_t now);
#else
constexpr bool dxoller_mode = false;
inline void dxoller_usb_reset() {}
inline bool dxoller_usb_control() { return false; }
inline void dxoller_usb_task() {}
#endif
