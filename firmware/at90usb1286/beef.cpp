#include <avr/wdt.h>
#include <avr/power.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>

#include <LUFA/Common/Common.h>
#include <LUFA/Drivers/USB/USB.h>

#include "devices/iidx/iidx_usb.h"
#include "Descriptors.h"
#include "dxoller_usb.h"
#include "dxoller_settings.h"
#include "usb_mode.h"

#include "axis.h"
#include "beef.h"
#include "combo.h"
#include "config.h"
#include "pin.h"
#include "rgb_helper.h"
#include "button_led_envelope.h"
#include "button_led_pwm.h"
#include "diagnostics.h"
#include "../src/button_chatter.h"
#include <util/atomic.h>

ButtonLedEnvelope button_led_envelopes[BUTTONS];
volatile diagnostics_report diagnostics{};
volatile chatter_counts_report chatter_counts{};
static beef_button_chatter_t button_chatter;
static uint16_t sent_edge_sequence;
static bool streaming_diagnostics;

static void snapshot_turntable_rgb() {
  // Snapshot only for an already scheduled diagnostic packet. Updating these
  // bytes every LED frame would make LUFA's changed-report detection send more.
  const bool visible = !current_config.disable_leds && tt_leds && RgbHelper::num_tt_leds;
  diagnostics.tt_rgb[0] = visible ? tt_leds[0].r : 0;
  diagnostics.tt_rgb[1] = visible ? tt_leds[0].g : 0;
  diagnostics.tt_rgb[2] = visible ? tt_leds[0].b : 0;
}

// bit-field storing button state. bits 0-10 map to buttons 1-11
// bits 11 and 12 map to digital tt -/+
uint16_t button_state;
// Ignore button inputs after startup so that we don't send keycodes after holding a boot combo
bool ignore_buttons;
AbstractUsbHandler* usb_handler;
button_pins buttons[] = CONFIG_ALL_HW_PIN;
Command current_command;
volatile bool sleep;

struct __attribute__((packed)) FirmwareMetadata {
  char magic[8];
  uint32_t commit_hash;
  uint8_t major;
  uint8_t minor;
  uint8_t patch;
};

const FirmwareMetadata firmware_metadata PROGMEM = {
  {'B', 'E', 'E', 'F', 'V', 'E', 'R', '1'},
  FW_VER,
  FW_VERSION_MAJOR,
  FW_VERSION_MINOR,
  FW_VERSION_PATCH
};

bool run_bootloader ATTR_NO_INIT;

// Keep the backing buffer as large as `config`, since this HID interface also
// serves the config feature report over endpoint 0. The interrupt endpoint is
// used only for the much smaller diagnostics input report.
HidReport<config, INTERFACE_ID_Config, CONFIG_IN_EPADDR> config_hid_report;

// Active-low inputs in CONFIG_ALL_HW_PIN order. Snapshot each port once.
static inline uint16_t sample_physical_buttons() {
  const uint8_t a=~PINA, b=~PINB, c=~PINC, d=~PIND, e=~PINE;
  return (e&1u) | ((b&64u)>>5) | ((d&16u)>>2) | ((d&4u)<<1)
       | ((d&1u)<<4) | ((d&64u)>>1) | ((b&16u)<<2) | ((c&1u)<<7)
       | ((a&16u)<<4) | ((a&64u)<<3) | ((c&4u)<<8);
}

struct ButtonTransition { uint16_t bits; uint32_t ticks; };
volatile uint32_t button_ticks_100us;
static uint8_t tick_phase;
static volatile uint32_t dropped_samples;
static volatile ButtonTransition transitions[BEEF_BUTTON_QUEUE_SLOTS];
static volatile uint8_t head, tail;
static volatile bool sampling;
static volatile uint16_t last_sample;
static uint16_t consumed;
uint32_t button_sample_us;

ISR(TIMER1_COMPA_vect) {
  // Keep the compare schedule on the free-running counter even after a long LED transfer.
  uint16_t next_compare = OCR1A;
  do {
    next_compare += 25;
    ++button_ticks_100us;
    if (++tick_phase == 10) {
      tick_phase = 0;
      ++milliseconds;
    }
  } while ((int16_t)(next_compare - TCNT1) <= 1);
  OCR1A = next_compare;
  if (!sampling || sleep) return;
  const uint16_t bits = sample_physical_buttons();
  if (bits == last_sample) return;
  const uint8_t next = (head + 1u) & (BEEF_BUTTON_QUEUE_SLOTS - 1u);
  // Drop oldest on overload so the final release always reaches the host.
  if (next == tail) {
    tail = (tail + 1u) & (BEEF_BUTTON_QUEUE_SLOTS - 1u);
    ++dropped_samples;
  }
  transitions[head].bits = bits;
  transitions[head].ticks = button_ticks_100us;
  head = next;
  last_sample = bits;
}

void application_jump_check() {
  // Check if the reset source was from the watchdog
  // and if we received a command/button combo to reset to bootloader
  const bool enter_bootloader = (MCUSR & (1 << WDRF)) && run_bootloader;
  // A watchdog reset leaves the watchdog enabled at its shortest timeout.
  // Disable it before the C runtime initializes RAM and global objects.
  MCUSR &= ~(1 << WDRF);
  wdt_disable();
  if (enter_bootloader) {

    run_bootloader = false;
    jump_to_bootloader();
  }
}

void reboot() {
  USB_Detach();
  wdt_enable(WDTO_500MS);
  while (true);
}

void reboot_to_bootloader() {
  clear_all_lights();
  run_bootloader = true;
  reboot();
}

void check_for_dfu() {
  if (is_only_pressed(BUTTON_1 | BUTTON_2)) {
    reboot_to_bootloader();
  }
}

void handle_command() {
  switch (current_command) {
    case Command::None:
      return;
    case Command::Bootloader:
      reboot_to_bootloader();
      break;
    case Command::ResetConfig:
      reset_config(&current_config);
      config_save(current_config);
      // TODO: find out why device re-enumeration doesn't work
      reboot();
      break;
    case Command::Restart:
      reboot();
      break;
  }
}

int main() {
  setup_hardware();

#if DXOLLER_COMPAT
  // Select storage before loading/migrating settings and before RGB/USB init.
  const uint16_t boot_buttons=sample_physical_buttons();
  dxoller_mode=usb_mode_saved();
  if(boot_buttons==(BUTTON_3|BUTTON_8))dxoller_mode=true;
  if(boot_buttons==(BUTTON_4|BUTTON_8))dxoller_mode=false;
#endif
  config_init(&current_config);
  turntable_encoder_begin();
  RgbHelper::init(current_config);
  usb_init(current_config);
  consumed = sample_physical_buttons();
  beef_button_chatter_init(&button_chatter, consumed);
  last_sample = consumed;
  sampling = true;

  timer_arm(&joystick_out_state.hid_expiry_timer, 0);
  timer_arm(&lights_out_state.hid_expiry_timer, 0);

  while (true) {
#if DXOLLER_COMPAT
    {uint32_t now;ATOMIC_BLOCK(ATOMIC_RESTORESTATE){now=milliseconds;}usb_mode_task(now);}
#endif
#if DXOLLER_COMPAT
    if(dxoller_mode){uint32_t now;ATOMIC_BLOCK(ATOMIC_RESTORESTATE){now=milliseconds;}
      if(dxoller_usb_reconnect_task(now))sleep=false;}
#endif
    if (sleep) {
      continue;
    }

    handle_command();
    set_hid_standby_lighting();
    // Sample physical inputs before servicing USB. This prevents a host-side
    // transfer from delaying the first observation of a short button press.
    process_buttons();
    if (!dxoller_mode) process_combos();
    // Generate turntable/axis state before servicing the HID IN endpoint so
    // digital TT buttons are included in the report sent during this loop.
    usb_handler->update(current_config);
    usb_handler->usb_task(current_config);
    // Non-blocking interrupt-IN diagnostics for the desktop monitor.
    if (dxoller_mode) dxoller_usb_task();
    else {
      streaming_diagnostics = true;
      HID_Device_USBTask(&config_hid_report.HID_Interface);
      streaming_diagnostics = false;
    }
  }
}

// this refers to the hardware timer peripheral
// unrelated to the timer class in timer.h
void hardware_timer1_init() {
  TCCR1B = 0;
  TCCR1A = 0;
  TCNT1 = 0;
  OCR1A = 25; // 100 us at 16 MHz / 64
  TIFR1 = _BV(OCF1A);

  // enable the compare match interrupt
  TIMSK1 |= (1 << OCIE1A);

  // start the timer with a prescaler of 64
  TCCR1B |= (1 << CS10) | (1 << CS11);
}

void adc_init() {
  // Set reference voltage to AVcc and left-adjust result
  ADMUX = (1 << REFS0) | (1 << ADLAR);
  // Enable ADC and set prescaler to 128 for 125KHz sample rate (16MHz / 128 = 125KHz)
  ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1) | (1 << ADPS0);
}

// configure board hardware and chip peripherals
void setup_hardware() {
  // disable watchdog if enabled by bootloader/fuses
  MCUSR &= ~(1 << WDRF);
  wdt_disable();

  // disable clock division
  clock_prescale_set(clock_div_1);

  // hardware init
  hardware_timer1_init();
  adc_init();

  // tt_x DATA lines wired to F0/F1
  // tt_y DATA lines wired to F2/F3
  // encoder_x and encoder_y will be automatically set up by the ADC
  DDRF  &= 0b11110000;
  PORTF |= 0b00001111;

  for (auto &button : buttons) {
    CONFIG_DDR_INPUT(button.INPUT_PORT.DDR, button.input_pin);
    CONFIG_DDR_LED(button.LED_PORT.DDR, button.led_pin);

    CONFIG_PORT_INPUT(button.INPUT_PORT.PORT, button.input_pin);
    CONFIG_PORT_LED(button.LED_PORT.PORT, button.led_pin);
  }

  button_led_pwm_init();
  GlobalInterruptEnable();

  process_buttons(); // To check for boot combos

  // check if we need to jump to bootloader
  check_for_dfu();
  ignore_buttons = true;
  run_bootloader = false;
}

void usb_init(config &config) {
#if DXOLLER_COMPAT
  if (!dxoller_mode)
#endif
  switch (button_state) {
    case BUTTON_1 | BUTTON_8:
      set_controller_type(config, ControllerType::Default);
      set_input_mode(config, InputMode::Joystick);
      break;
    case BUTTON_2 | BUTTON_8:
      set_controller_type(config, ControllerType::Default);
      set_input_mode(config, InputMode::Keyboard);
      break;
    case BUTTON_1 | BUTTON_9:
      set_controller_type(config, ControllerType::IIDXEntry);
      set_input_mode(config, InputMode::Joystick);
      break;
    case BUTTON_2 | BUTTON_9:
      set_controller_type(config, ControllerType::IIDXEntry);
      set_input_mode(config, InputMode::Keyboard);
      break;
    default:
      break;
  }

  init_controller_io(config);
  USB_Init();
}

void init_controller_io(const config &config) {
  switch (config.controller_type) {
    case ControllerType::Default:
    case ControllerType::IIDXEntry:
    case ControllerType::IIDXPremium:
      IIDX::usb_init(config);
      break;
  }
}

#if DXOLLER_COMPAT
void EVENT_USB_Device_Disconnect() { dxoller_usb_reset(); }
#endif

void EVENT_USB_Device_Suspend() {
  dxoller_usb_reset();
  sleep = true;
  tail = head;
  last_sample = 0xffff; // force a fresh snapshot after wake
  clear_all_lights();
}

void EVENT_USB_Device_WakeUp() {
  sleep = false;
}

// event handler for USB config change event
void EVENT_USB_Device_ConfigurationChanged() {
  dxoller_usb_reset();
  // setup HID report endpoints
  Endpoint_ConfigureEndpoint(JOYSTICK_IN_EPADDR, EP_TYPE_INTERRUPT, HID_EPSIZE, 1);
  Endpoint_ConfigureEndpoint(JOYSTICK_OUT_EPADDR, EP_TYPE_INTERRUPT, HID_EPSIZE, 1);
  Endpoint_ConfigureEndpoint(KEYBOARD_IN_EPADDR, EP_TYPE_INTERRUPT, HID_EPSIZE, 1);
  Endpoint_ConfigureEndpoint(MOUSE_IN_EPADDR, EP_TYPE_INTERRUPT, HID_EPSIZE, 1);
  Endpoint_ConfigureEndpoint(LIGHTS_OUT_EPADDR, EP_TYPE_INTERRUPT, HID_EPSIZE, 1);
  Endpoint_ConfigureEndpoint(CONFIG_IN_EPADDR, EP_TYPE_INTERRUPT, HID_EPSIZE, 1);

  // We don't use StartOfFrame events to poll as it's too slow and results in lots of jitter from inputs
}

void EVENT_USB_Device_ControlRequest() {
#if DXOLLER_COMPAT
  if(usb_mode_control())return;
#endif
  if (dxoller_mode && dxoller_usb_control()) return;
  HID_Device_ProcessControlRequest(&config_hid_report.HID_Interface);
}

bool CALLBACK_HID_Device_CreateHIDReport(USB_ClassInfo_HID_Device_t* const HIDInterfaceInfo,
                                         uint8_t* const ReportID,
                                         const uint8_t ReportType,
                                         void* ReportData,
                                         uint16_t* const ReportSize) {
  switch (ReportType) {
    case HID_REPORT_ITEM_In:
      if (HIDInterfaceInfo == &config_hid_report.HID_Interface) {
        static uint32_t last_counts_ms = 0;
        static bool send_diag_after_counts = false;
        uint32_t now_ms;
        ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { now_ms = milliseconds; }
        if (streaming_diagnostics && !send_diag_after_counts && (uint32_t)(now_ms - last_counts_ms) >= 20u) {
          last_counts_ms = now_ms;
          send_diag_after_counts = true;
          *ReportID = HID_REPORTID_ChatterCounts;
          ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
            memcpy(ReportData, (const void*)&chatter_counts, sizeof(chatter_counts));
          }
          *ReportSize = sizeof(chatter_counts);
          return true;
        }
        *ReportID = HID_REPORTID_DiagnosticsStream;
        if (send_diag_after_counts) snapshot_turntable_rgb();
        ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
          memcpy(ReportData, (const void*)&diagnostics, sizeof(diagnostics));
        }
        auto* packet = static_cast<diagnostics_report*>(ReportData);
        uint16_t raw_buttons;
        const uint16_t base = streaming_diagnostics ? sent_edge_sequence : button_chatter.event_sequence;
        packet->edge_sequence = beef_button_chatter_report(&button_chatter, base,
                                                            &raw_buttons, packet->edge_events);
        packet->raw_buttons = raw_buttons | (packet->raw_buttons & 0xf800u);
        bool const new_edges = streaming_diagnostics && packet->edge_sequence != sent_edge_sequence;
        if (streaming_diagnostics) sent_edge_sequence = packet->edge_sequence;
        *ReportSize = sizeof(diagnostics);
        bool const force_send = send_diag_after_counts || new_edges;
        send_diag_after_counts = false;
        return force_send;
      }
      return usb_handler->create_hid_report(HIDInterfaceInfo,
                                            ReportID,
                                            ReportData,
                                            ReportSize);
    case HID_REPORT_ITEM_Feature:
      switch (*ReportID) {
        case HID_REPORTID_Config:
          memcpy(ReportData, &current_config, sizeof(current_config));
          *ReportSize = sizeof(current_config);
          return false;
        case HID_REPORTID_Command:
          return false;
        case HID_REPORTID_FirmwareVersion: {
          const uint32_t firmware_version = pgm_read_dword(&firmware_metadata.commit_hash);
          memcpy(ReportData, &firmware_version, sizeof(firmware_version));
          auto* firmware_info = static_cast<uint8_t*>(ReportData);
          firmware_info[4] = pgm_read_byte(&firmware_metadata.major);
          firmware_info[5] = pgm_read_byte(&firmware_metadata.minor);
          firmware_info[6] = pgm_read_byte(&firmware_metadata.patch);
          *ReportSize = sizeof(firmware_version) + 3;
          return false;
        }
        case HID_REPORTID_Diagnostics: {
          // Preserve the legacy feature-report layout; RGB is stream-only.
          ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { memcpy(ReportData, (const void*)&diagnostics, DIAGNOSTICS_LEGACY_SIZE); }
          auto* packet = static_cast<diagnostics_report*>(ReportData);
          uint16_t raw_buttons;
          beef_button_chatter_report(&button_chatter, button_chatter.event_sequence,
                                     &raw_buttons, packet->edge_events);
          packet->raw_buttons = raw_buttons | (packet->raw_buttons & 0xf800u);
          *ReportSize = DIAGNOSTICS_LEGACY_SIZE;
          return false;
        }
        default:
          // We're handling a feature report, should only be coming from HID_Device_ProcessControlRequest()
          Endpoint_StallTransaction();
          return false;
      }
    default:
      Endpoint_StallTransaction();
      return false;
  }
}

void CALLBACK_HID_Device_ProcessHIDReport(USB_ClassInfo_HID_Device_t* const HIDInterfaceInfo,
                                          const uint8_t ReportID,
                                          const uint8_t ReportType,
                                          const void* ReportData,
                                          const uint16_t ReportSize) {
  if (ReportType != HID_REPORT_ITEM_Feature) {
    return;
  }

  switch (ReportID) {
    case HID_REPORTID_Config: {
      if (ReportSize != sizeof(current_config)) {
        Endpoint_StallTransaction();
        return;
      }

      config new_config{};
      memcpy(&new_config, ReportData, sizeof(new_config));
      config_save(new_config);
      break;
    }
    case HID_REPORTID_Command: {
      if (ReportSize != 1) {
        Endpoint_StallTransaction();
        return;
      }
      // Handle command outside of interrupt
      current_command = *static_cast<const Command*>(ReportData);
      break;
    }
    case HID_REPORTID_FirmwareVersion:
    case HID_REPORTID_Diagnostics:
      break;
    default:
      Endpoint_StallTransaction();
      break;
  }
}

void set_led(volatile uint8_t* PORT,
             const uint8_t button_number,
             const uint8_t led_pin,
             const uint16_t led_state) {
  const uint8_t mask = 1 << led_pin;
  const uint8_t state = (led_state >> button_number) & 1;

  *PORT = (*PORT & ~mask) | // Clear led_pin bit
    (-state & mask);        // state will either be 0 or -1 (underflows to 255)
}

void set_hid_standby_lighting() {
  reactive_led = joystick_out_state.on_standby();
}

void process_buttons() {
  uint32_t ticks;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    ticks = button_ticks_100us;
    if (!sampling) consumed = sample_physical_buttons(); // boot combos
    else if (tail != head) {
      consumed = transitions[tail].bits;
      ticks = transitions[tail].ticks;
      tail = (tail + 1u) & (BEEF_BUTTON_QUEUE_SLOTS - 1u);
    }
  }
  button_state = consumed;
  button_sample_us = ticks * 100UL;
  if (button_state != button_chatter.raw) {
    uint16_t const changed = button_state ^ button_chatter.raw;
    for (uint8_t i = 0; i < BUTTONS; ++i) {
      if (changed & (1u << i))
        beef_record_raw_edge(&button_chatter, i, button_state & (1u << i), button_sample_us);
    }
    diagnostics.edge_sequence = button_chatter.event_sequence;
  }
  // Bits 11..15 carry the rolling queue overflow count on both boards.
  uint32_t loss_count;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { loss_count = dropped_samples; }
  // Use the reserved diagnostic words for a version marker and 32-bit loss count.
  diagnostics.chatter_edges[3] = 0x4242u;
  diagnostics.chatter_edges[4] = 0x0102u;
  diagnostics.chatter_edges[5] = (uint16_t)loss_count;
  diagnostics.chatter_edges[6] = (uint16_t)(loss_count >> 16);
  diagnostics.raw_buttons = button_state | (uint16_t(loss_count & 31u) << 11);

  // Ignore button inputs after startup
  ignore_buttons = ignore_buttons && button_state;
  // If we are still ignoring button inputs, clear button_state
  // Otherwise, retain
  button_state *= !ignore_buttons;
}

void process_button(const volatile uint8_t* PIN,
                    const uint8_t button_number,
                    const uint8_t input_pin) {
  const bool pressed = ~*PIN & (1 << input_pin);
  button_state |= pressed << button_number;
}

void update_tt_transitions(bool reverse_tt) {
  const int8_t direction = reverse_tt ? -1 : 1;
  const int8_t opposite_direction = -direction;
  const int8_t tt_transitions_values[4][4] = {
      {0, direction, opposite_direction, 0},
      {opposite_direction, 0, 0, direction},
      {direction, 0, 0, opposite_direction},
      {0, opposite_direction, direction, 0}
  };
  memcpy(tt_transitions, tt_transitions_values, sizeof(tt_transitions));
}

void process_keyboard(Beef::USB_KeyboardReport_Data_t* const hid_key_codes,
                      const uint8_t* const key_codes,
                      const uint8_t n,
                      const uint16_t buttons) {
  uint8_t used_key_codes = 0;
  for (uint8_t i = 0; i < n; i++) {
    if (buttons & (uint16_t(1) << i)) {
      hid_key_codes->KeyCode[used_key_codes++] = key_codes[i];
    }
  }
}

uint16_t remap_buttons(const uint16_t buttons, const uint8_t* mapping) {
  constexpr uint16_t physical_mask = (uint16_t(1) << BUTTONS) - 1;
  uint16_t remapped = buttons & ~physical_mask;
  for (uint8_t physical = 0; physical < BUTTONS; ++physical) {
    if (buttons & (uint16_t(1) << physical)) {
      const uint8_t logical = mapping[physical];
      if (logical < BUTTONS) {
        remapped |= uint16_t(1) << logical;
      } else if (logical == B8_REMAP_VALUE) {
        remapped |= B8_LOGICAL_MASK;
      }
    }
  }
  return remapped;
}

void update_button_lighting(uint16_t led_state) {
  if (reactive_led) {
    led_state = button_state;
  }

  if (
#if DXOLLER_COMPAT
      (dxoller_mode && !dxoller_buttons_enabled()) ||
#endif
      current_config.disable_leds ||
      // Temporarily black out button LEDs to notify a setting change
      timer_is_active(&combo_lights_timer)) {
    for (auto &led : button_led_envelopes) led.reset();
    button_led_pwm_clear();
    return;
  }

  uint32_t now;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { now = milliseconds; }
  uint16_t fade=current_config.button_led_fade_ms_extended;uint8_t brightness=current_config.button_led_brightness;
#if DXOLLER_COMPAT
  if(dxoller_mode){fade=dxoller_effective_word(5,fade);brightness=dxoller_effective_word(6,brightness);}
#endif
  for (uint8_t i = 0; i < BUTTONS; i++) {
    bool on = (led_state >> i) & 1;
    on ^= current_config.button_led_invert;
    button_led_pwm_set(i, button_led_envelopes[i].update(on, now,
      fade, brightness));
  }
}

void clear_all_lights() {
  reactive_led = false;
  for (auto &led : button_led_envelopes) led.reset();
  button_led_pwm_clear();
  FastLED.clear(true);
}

bool is_only_pressed(uint16_t button_bits, uint16_t ignore) {
  return (button_state & ~ignore) == button_bits;
}

bool is_pressed(uint16_t button_bits, uint16_t ignore) {
  return (button_state & ~ignore) & button_bits;
}

void jump_to_bootloader() {
  GlobalInterruptDisable();
  USB_Detach();
  USB_CLK_Freeze();
  // clear registers
  UCSR1B = 0;
  _delay_ms(5);
  EIMSK = 0;
  PCICR = 0;
  SPCR = 0;
  ACSR = 0;
  EECR = 0;
  ADCSRA = 0;
  TIMSK0 = 0;
  TIMSK1 = 0;
  TIMSK2 = 0;
  TIMSK3 = 0;
  TWCR = 0;
  DDRA = 0;
  DDRB = 0;
  DDRC = 0;
  DDRD = 0;
  DDRE = 0;
  DDRF = 0;
  PORTA = 0;
  PORTB = 0;
  PORTC = 0;
  PORTD = 0;
  PORTE = 0;
  PORTF = 0;
  // JMP uses byte addresses in AVR assembler: 128 KiB minus 8 KiB.
  asm volatile("jmp 0x1E000");
}
