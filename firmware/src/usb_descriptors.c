#include <string.h>

#include "pico/unique_id.h"
#include "tusb.h"
#include "beef_config_store.h"
#include "beef_protocol.h"
#if BEEF_DX_RP2354B
#include "rp_dxoller/rp_dxoller.h"
#endif

#define USB_VID_DEFAULT 0xFEED
#define USB_PID_RP2354B 0x0003
#define USB_VID_KONAMI  0x1CCF
#define USB_PID_ENTRY   0x1018
#define USB_PID_PREMIUM 0x8048

#define CFG_CONTROLLER_TYPE 31u

enum {
  CONTROLLER_DEFAULT = 0,
  CONTROLLER_IIDX_ENTRY = 1,
  CONTROLLER_IIDX_PREMIUM = 2
};

static tusb_desc_device_t desc_device = {
  .bLength = sizeof(tusb_desc_device_t),
  .bDescriptorType = TUSB_DESC_DEVICE,
  .bcdUSB = 0x0200,
  .bDeviceClass = 0x00,
  .bDeviceSubClass = 0x00,
  .bDeviceProtocol = 0x00,
  .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
  .idVendor = USB_VID_DEFAULT,
  .idProduct = USB_PID_RP2354B,
  .bcdDevice = 0x0104,
  .iManufacturer = 0x01,
  .iProduct = 0x02,
  .iSerialNumber = 0x03,
  .bNumConfigurations = 0x01
};

static uint8_t controller_type(void) {
  uint8_t type = beef_config_store_data()[CFG_CONTROLLER_TYPE];
  return type <= CONTROLLER_IIDX_PREMIUM ? type : CONTROLLER_DEFAULT;
}

uint8_t const *tud_descriptor_device_cb(void) {
#if BEEF_DX_RP2354B
  if(rp_dx_enabled()){desc_device.idVendor=USB_VID_KONAMI;desc_device.idProduct=USB_PID_PREMIUM;return (uint8_t const*)&desc_device;}
#endif
  switch (controller_type()) {
    case CONTROLLER_IIDX_ENTRY:
      desc_device.idVendor = USB_VID_KONAMI;
      desc_device.idProduct = USB_PID_ENTRY;
      break;
    case CONTROLLER_IIDX_PREMIUM:
      desc_device.idVendor = USB_VID_KONAMI;
      desc_device.idProduct = USB_PID_PREMIUM;
      break;
    default:
      desc_device.idVendor = USB_VID_DEFAULT;
      desc_device.idProduct = USB_PID_RP2354B;
      break;
  }
  return (uint8_t const *)&desc_device;
}

/* Give each light its own logical collection and name, as on AT90.
 * Windows DirectInput omits the joystick with bare ordinal output ranges. */
#define LIGHT_STRING_BASE 0x10
#define BUTTON_LIGHT(n) \
  0x05, 0x0A, 0x09, (n), 0xA1, 0x02, \
    0x05, 0x09, 0x09, (n), 0x79, LIGHT_STRING_BASE + (n), \
    0x75, 0x01, 0x95, 0x01, 0x91, 0x02, 0xC0
#define RGB_CHANNEL(channel, n) \
  0x05, 0x0A, 0x09, (channel), 0xA1, 0x02, \
    0x05, 0x08, 0x09, 0x4B, 0x79, LIGHT_STRING_BASE + (n), \
    0x75, 0x08, 0x95, 0x01, 0x91, 0x02, 0xC0

static char const *const light_names[] = {
  "Button 1", "Button 2", "Button 3", "Button 4", "Button 5", "Button 6",
  "Button 7", "Button 8", "Button 9", "Button 10", "Button 11",
  "Turntable R", "Turntable G", "Turntable B",
  "Centre Bar R", "Centre Bar G", "Centre Bar B"
};

/*
 * IIDX joystick report, matching the AT90 firmware layout:
 *   X, Y, 14 buttons (2 padding bits)
 * Output report:
 *   11 button-light bits + 5 padding bits + TT RGB + center-bar RGB = 8 bytes.
 */
static uint8_t const desc_gamepad_report[] = {
  0x05, 0x01,       /* Usage Page (Generic Desktop) */
  0x09, 0x04,       /* Usage (Joystick) */
  0xA1, 0x01,       /* Collection (Application) */

    0x09, 0x01,     /* Usage (Pointer) */
    0xA1, 0x00,     /* Collection (Physical) */
      0x09, 0x30,   /* X */
      0x09, 0x31,   /* Y */
      0x15, 0x00,
      0x26, 0xFF, 0x00,
      0x35, 0xFF,
      0x45, 0x01,
      0x75, 0x08,
      0x95, 0x02,
      0x81, 0x02,
    0xC0,

    0x05, 0x09,     /* Button page */
    0x19, 0x01,
    0x29, 0x0E,
    0x15, 0x00,
    0x25, 0x01,
    0x75, 0x01,
    0x95, 0x0E,
    0x81, 0x02,
    0x75, 0x02,
    0x95, 0x01,
    0x81, 0x03,

    BUTTON_LIGHT(1), BUTTON_LIGHT(2), BUTTON_LIGHT(3), BUTTON_LIGHT(4),
    BUTTON_LIGHT(5), BUTTON_LIGHT(6), BUTTON_LIGHT(7), BUTTON_LIGHT(8),
    BUTTON_LIGHT(9), BUTTON_LIGHT(10), BUTTON_LIGHT(11),
    0x75, 0x05, 0x95, 0x01, 0x91, 0x01, /* Five padding bits */

    0x15, 0x00, 0x26, 0xFF, 0x00, /* RGB values 0..255 */
    RGB_CHANNEL(1, 12), RGB_CHANNEL(2, 13), RGB_CHANNEL(3, 14),
    RGB_CHANNEL(1, 15), RGB_CHANNEL(2, 16), RGB_CHANNEL(3, 17),
  0xC0
};

/* AT90-compatible 13-key array on a separate interface. */
static uint8_t const desc_keyboard_report[] = {
  0x05, 0x01,
  0x09, 0x06,
  0xA1, 0x01,
    0x05, 0x07,
    0x19, 0x00,
    0x29, 0xFF,
    0x15, 0x00,
    0x26, 0xFF, 0x00,
    0x95, 0x0D,
    0x75, 0x08,
    0x81, 0x00,
  0xC0
};

/* Beef Configurator vendor interface. */
static uint8_t const desc_config_report[] = {
  0x06, 0xEB, 0xFF,
  0x09, 0x01,
  0x15, 0x00,
  0x26, 0xFF, 0x00,
  0xA1, 0x01,
    0x85, 0x01, 0x09, 0x01, 0x75, 0x08, 0x96, 0x8B, 0x00, 0xB1, 0x02,
    0x85, 0x02, 0x09, 0x02, 0x75, 0x08, 0x95, 0x01,       0xB1, 0x02,
    0x85, 0x03, 0x09, 0x03, 0x75, 0x08, 0x95, 0x07,       0xB1, 0x02,
    0x85, 0x04, 0x09, 0x04, 0x75, 0x08, 0x95, 0x3C,       0xB1, 0x02,
    0x85, 0x05, 0x09, 0x05, 0x75, 0x08, 0x95, 0x3C,       0x81, 0x02,
    0x85, 0x06, 0x09, 0x06, 0x75, 0x08, 0x95, 0x0B,       0xB1, 0x02,
    0x85, 0x07, 0x09, 0x07, 0x75, 0x08, 0x95, 0x1C,       0x81, 0x02,
  0xC0
};

#if BEEF_DX_RP2354B
static const uint8_t desc_dx_report[]={0x06,0x00,0xff,0x09,1,0xa1,1,0x15,0,0x26,0xff,0,0x75,8,0x95,64,0x09,1,0x81,2,0x09,2,0x91,2,0xc0};
static const uint8_t desc_mode_report[]={0x06,0xeb,0xff,0x09,2,0xa1,1,0x15,0,0x26,0xff,0,0x75,8,0x95,16,0x09,3,0xb1,2,0xc0};
static const uint8_t desc_mouse_report[]={0x05,1,0x09,2,0xa1,1,0x09,1,0xa1,0,0x09,0x30,0x09,0x31,0x09,0x38,0x15,0x81,0x25,0x7f,0x75,8,0x95,3,0x81,6,0xc0,0xc0};
#endif

uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance) {
#if BEEF_DX_RP2354B
  if(rp_dx_enabled()){switch(instance){case 0:return desc_gamepad_report;case 1:return desc_keyboard_report;case 2:return desc_mouse_report;case 3:return desc_dx_report;case 4:return desc_mode_report;default:return NULL;}}
  if(instance==3)return desc_mode_report;
#endif
  switch (instance) {
    case BEEF_HID_INSTANCE_GAMEPAD:
      return desc_gamepad_report;
    case BEEF_HID_INSTANCE_KEYBOARD:
      return desc_keyboard_report;
    case BEEF_HID_INSTANCE_CONFIG:
      return desc_config_report;
    default:
      return NULL;
  }
}

enum {
  ITF_NUM_GAMEPAD,
  ITF_NUM_KEYBOARD,
  ITF_NUM_CONFIG,
#if BEEF_DX_RP2354B
  ITF_NUM_MODE,
#endif
  ITF_NUM_TOTAL
};

#define CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_HID_INOUT_DESC_LEN + ((ITF_NUM_TOTAL-1) * TUD_HID_DESC_LEN))
#define EPNUM_GAMEPAD_OUT 0x01
#define EPNUM_GAMEPAD_IN  0x81
#define EPNUM_KEYBOARD_IN 0x82
#define EPNUM_CONFIG_IN   0x83

static uint8_t const desc_configuration[] = {
  TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, CONFIG_TOTAL_LEN, 0x00, 100),

  TUD_HID_INOUT_DESCRIPTOR(ITF_NUM_GAMEPAD, 0, HID_ITF_PROTOCOL_NONE,
                           sizeof(desc_gamepad_report),
                           EPNUM_GAMEPAD_OUT, EPNUM_GAMEPAD_IN, 64, 1),

  TUD_HID_DESCRIPTOR(ITF_NUM_KEYBOARD, 0, HID_ITF_PROTOCOL_NONE,
                     sizeof(desc_keyboard_report), EPNUM_KEYBOARD_IN, 64, 1),

  TUD_HID_DESCRIPTOR(ITF_NUM_CONFIG, 0, HID_ITF_PROTOCOL_NONE,
                     sizeof(desc_config_report), EPNUM_CONFIG_IN, 64, 1)
#if BEEF_DX_RP2354B
  ,TUD_HID_DESCRIPTOR(ITF_NUM_MODE,0,HID_ITF_PROTOCOL_NONE,sizeof(desc_mode_report),0x85,64,1)
#endif
};
#if BEEF_DX_RP2354B
static const uint8_t desc_dx_configuration[]={
 TUD_CONFIG_DESCRIPTOR(1,5,0,TUD_CONFIG_DESC_LEN+TUD_HID_INOUT_DESC_LEN+4*TUD_HID_DESC_LEN,0,100),
 TUD_HID_INOUT_DESCRIPTOR(0,0,HID_ITF_PROTOCOL_NONE,sizeof(desc_gamepad_report),0x01,0x81,64,1),
 TUD_HID_DESCRIPTOR(1,0,HID_ITF_PROTOCOL_NONE,sizeof(desc_keyboard_report),0x82,64,1),
 TUD_HID_DESCRIPTOR(2,0,HID_ITF_PROTOCOL_NONE,sizeof(desc_mouse_report),0x83,64,1),
 TUD_HID_DESCRIPTOR(3,0,HID_ITF_PROTOCOL_NONE,sizeof(desc_dx_report),0x84,64,1),
 TUD_HID_DESCRIPTOR(4,0,HID_ITF_PROTOCOL_NONE,sizeof(desc_mode_report),0x85,64,1)
};
#endif

uint8_t const *tud_descriptor_configuration_cb(uint8_t index) {
  (void)index;
#if BEEF_DX_RP2354B
  if(rp_dx_enabled())return desc_dx_configuration;
#endif
  return desc_configuration;
}

enum {
  STRID_LANGID = 0,
  STRID_MANUFACTURER,
  STRID_PRODUCT,
  STRID_SERIAL
};

static char const *manufacturer_string(void) {
  return controller_type() == CONTROLLER_DEFAULT ? "Beef Board" : "Konami Amusement";
}

static char const *product_string(void) {
#if BEEF_DX_RP2354B
  if(rp_dx_enabled())return "beatmania IIDX controller premium model";
#endif
  switch (controller_type()) {
    case CONTROLLER_IIDX_ENTRY:
      return "beatmania IIDX controller entry model";
    case CONTROLLER_IIDX_PREMIUM:
      return "beatmania IIDX controller premium model";
    default:
      return "BEEF BOARD RP2354B";
  }
}

static uint16_t desc_str[64];
static char serial[2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1];

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
  (void)langid;
  size_t count;

  if (index == STRID_LANGID) {
    desc_str[1] = 0x0409;
    count = 1;
  } else if (index == STRID_SERIAL) {
    pico_get_unique_board_id_string(serial, sizeof(serial));
    count = strlen(serial);
    if (count > 63) count = 63;
    for (size_t i = 0; i < count; ++i) desc_str[1 + i] = (uint8_t)serial[i];
  } else {
    char const *str = NULL;
    if (index == STRID_MANUFACTURER) str = manufacturer_string();
    if (index == STRID_PRODUCT) str = product_string();
    if (index > LIGHT_STRING_BASE &&
        index <= LIGHT_STRING_BASE + sizeof(light_names) / sizeof(light_names[0])) {
      str = light_names[index - LIGHT_STRING_BASE - 1];
    }
    if (!str) return NULL;

    count = strlen(str);
    if (count > 63) count = 63;
    for (size_t i = 0; i < count; ++i) {
      desc_str[1 + i] = (uint8_t)str[i];
    }
  }

  desc_str[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * count + 2));
  return desc_str;
}
