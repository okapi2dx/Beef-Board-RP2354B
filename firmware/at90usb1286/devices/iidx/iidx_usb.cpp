#include "../analog_button.h"
#include "../axis.h"
#include "../beef.h"
#include "iidx_combo.h"
#include "iidx_usb.h"
#include "iidx_usb_desc.h"
#include "iidx_rgb_manager.h"
#include "../../turntable_delay.h"
#include "../../analog_turntable.h"
#include "../../turntable_gate.h"
#include "../../turntable_direction.h"
#include "../../dxoller_usb.h"
#include "../../dxoller_settings.h"
#include "../../../src/dxoller/reverse_gap.h"
#include "../../../src/dxoller/fn_tap.h"
#include "../../diagnostics.h"
#include "../../button_led_pwm.h"
#include "../../dxoller_delta_accumulator.h"
#include <util/atomic.h>

namespace IIDX {
  struct USB_JoystickReport_Data_t {
    uint8_t  X;
    uint8_t  Y; // Needed for LR2 compatibility
    uint16_t Button; // bit-field representing which buttons have been pressed
  } ATTR_PACKED;

  HidReport<USB_JoystickReport_Data_t, INTERFACE_ID_Joystick, JOYSTICK_IN_EPADDR> joystick_hid_report;
  HidReport<Beef::USB_KeyboardReport_Data_t, INTERFACE_ID_Keyboard, KEYBOARD_IN_EPADDR> keyboard_hid_report;
  UsbHandler usb_handler;
  Debouncer<BUTTONS> buttons_debounce;
  Debouncer<BUTTONS> effectors_debounce;
  TurntableDelay turntable_delay;
  AnalogTurntable analog_turntable;
  TurntableGate turntable_gate;
#if DXOLLER_COMPAT
  struct __attribute__((packed)) DxMouse {int8_t X,Y,Wheel;};
  HidReport<DxMouse,INTERFACE_ID_Mouse,MOUSE_IN_EPADDR> dx_mouse_report;
  DxFnTap dx_fn1,dx_fn2;
  int16_t dx_mouse_pending=0;
  DxReverseGap dx_reverse_gap;
  uint8_t dx_start_seen=255,dx_reverse_seen=255,dx_resolution_seen=255;
#endif
  TurntableDirection turntable_direction;
  uint8_t delayed_position = 0;
  int8_t latest_tt_report = 0;

  uint32_t current_milliseconds() {
    uint32_t now;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { now = milliseconds; }
    return now;
  }

  void process_buttons(const int8_t tt1_report) {
    bool digital=current_config.digital_tt;
#if DXOLLER_COMPAT
    if(dxoller_mode)digital=dxoller_digital_tt();
#endif
    if (digital) {
      switch (tt1_report) {
        case -1:
          button_state |= BUTTON_TT_NEG;
          break;
        case 1:
          button_state |= BUTTON_TT_POS;
          break;
        default:
          break;
      }
    }

    button_state = buttons_debounce.debounce(button_state, MAIN_BUTTONS_ALL);
    button_state = effectors_debounce.debounce(button_state, EFFECTORS_ALL);
  }

  bool UsbHandler::create_hid_report(USB_ClassInfo_HID_Device_t* const hid_interface_info,
                                     uint8_t* const report_id,
                                     void* report_data,
                                     uint16_t* const report_size) {
    switch (hid_interface_info->Config.ReportINEndpoint.Address) {
      case JOYSTICK_IN_EPADDR: {
        auto joystick_report = (USB_JoystickReport_Data_t*)report_data;
        *report_size = sizeof(*joystick_report);

#if DXOLLER_COMPAT
        if(dxoller_mode && current_config.iidx_input_mode!=InputMode::Joystick) {
          memset(joystick_report,0,sizeof(*joystick_report));joystick_report->X=joystick_report->Y=127;return true;
        }
#endif
        bool digital=current_config.digital_tt;
#if DXOLLER_COMPAT
        if(dxoller_mode)digital=dxoller_digital_tt();
#endif
        auto report_buttons = remap_buttons(button_state, current_config.button_mapping);
#if DXOLLER_COMPAT
        if(dxoller_mode && dxoller_run_mode()==1 && dxoller_start_swap()){
          const bool e1=report_buttons&(1u<<7),e4=report_buttons&(1u<<10);
          report_buttons&=~uint16_t((1u<<7)|(1u<<10));
          if(e1)report_buttons|=1u<<10;
          if(e4)report_buttons|=1u<<7;
        }
        if(dxoller_mode && dxoller_run_mode()==3 && digital){
          uint8_t options[5];dxoller_beatoraja_options(options);
          if(options[3]){const uint16_t scratch=report_buttons&0x1800;
            report_buttons=(report_buttons&~uint16_t(0x1800))|((scratch&0x0800)<<1)|((scratch&0x1000)>>1);}
        }
#endif
        // Infinitas only reads buttons 1-7, 9-12,
        // so shift bits 8 and up once
        const uint16_t gamepad_buttons = report_buttons & ~B8_LOGICAL_MASK;
        const uint8_t upper = gamepad_buttons >> 7;
        const uint8_t lower = report_buttons & 0x7F;
        joystick_report->X = digital ? 127 : delayed_position;
        joystick_report->Y = 127;
#if DXOLLER_COMPAT
        if(dxoller_mode){uint8_t options[4];dxoller_hid_options(options);
          if(dxoller_run_mode()==3){uint8_t beatoraja[5];dxoller_beatoraja_options(beatoraja);options[0]=beatoraja[2];options[1]=beatoraja[3];}
          uint8_t axis=digital?127:options[1]?uint8_t(255-joystick_report->X):joystick_report->X;
          joystick_report->X=options[0]?127:axis;joystick_report->Y=options[0]?axis:127;}
#endif
        joystick_report->Button = (upper << 8) | lower;
        if (report_buttons & B8_LOGICAL_MASK) joystick_report->Button |= uint16_t(1) << 7;

        return true;
      }
      case KEYBOARD_IN_EPADDR: {
        auto keyboard_report = (Beef::USB_KeyboardReport_Data_t*)report_data;
        *report_size = sizeof(*keyboard_report);

#if DXOLLER_COMPAT
        if(dxoller_mode && current_config.iidx_input_mode!=InputMode::Keyboard) {
          memset(keyboard_report,0,sizeof(*keyboard_report));uint8_t fn[2];dxoller_fn_keys(fn);
          keyboard_report->KeyCode[0]=(button_state&(1u<<7))?fn[0]:0;
          keyboard_report->KeyCode[1]=(button_state&(1u<<8))?fn[1]:0;return true;
        }
#endif
        uint16_t keys=button_state;
#if DXOLLER_COMPAT
        if(dxoller_mode && dxoller_run_mode()==4){uint8_t options[3];dxoller_keyboard_options(options);
          if(!options[0])keys&=~uint16_t(0x1800);
          else if(options[2]){const uint16_t scratch=keys&0x1800;
            keys=(keys&~uint16_t(0x1800))|((scratch&0x0800)<<1)|((scratch&0x1000)>>1);}
        }
#endif
        const uint8_t *key_codes=current_config.iidx_keys.key_codes;
#if DXOLLER_COMPAT
        uint8_t adjusted_keys[13];
        if(dxoller_mode && dxoller_run_mode()==2){memcpy(adjusted_keys,key_codes,13);uint8_t lr2[4];dxoller_lr2_options(lr2);
          adjusted_keys[7]=lr2[0];adjusted_keys[8]=lr2[1];
          if (lr2[2]) {
            keys &= ~uint16_t(1u << 7);
            if (dx_fn1.tap()) keys |= 1u << 7;
          }
          if (lr2[3]) {
            keys &= ~uint16_t(1u << 8);
            if (dx_fn2.tap()) keys |= 1u << 8;
          }
          key_codes=adjusted_keys;}
#endif
        process_keyboard(keyboard_report,
                         key_codes,
                         sizeof(current_config.iidx_keys.key_codes),
                         keys);

        return false;
      }
#if DXOLLER_COMPAT
      case MOUSE_IN_EPADDR: {
        auto mouse=static_cast<DxMouse*>(report_data);*report_size=sizeof(*mouse);mouse->X=mouse->Y=mouse->Wheel=0;
        uint8_t options[3];dxoller_keyboard_options(options);
        if(dxoller_mode && dxoller_run_mode()==4 && current_config.iidx_input_mode==InputMode::Keyboard && !options[0]){
          int16_t amount=dx_mouse_pending;int8_t delta=amount>127?127:amount< -127?-127:amount;
          dx_mouse_pending-=delta;if(options[2])delta=-delta;
          if(options[1])mouse->Y=delta;else mouse->X=delta;
        }else dx_mouse_pending=0;
        return true;
      }
#endif
      default:
        Endpoint_StallTransaction();
        return false;
    }
  }

  void UsbHandler::usb_task(const config &config) {
#if DXOLLER_COMPAT
    if(dxoller_mode) {
      HID_Device_USBTask(&joystick_hid_report.HID_Interface);
      HID_Device_USBTask(&keyboard_hid_report.HID_Interface);
      HID_Device_USBTask(&dx_mouse_report.HID_Interface);
    } else
#endif
    switch (config.iidx_input_mode) {
      case InputMode::Joystick:
        HID_Device_USBTask(&joystick_hid_report.HID_Interface);
        break;
      case InputMode::Keyboard:
        HID_Device_USBTask(&keyboard_hid_report.HID_Interface);
        break;
    }
    // WS2812 output can block the CPU longer than one USB poll interval.
    // Queue the current input report before spending time on LED output.
    RgbManager::update(latest_tt_report, led_data);
  }

  void UsbHandler::update(const config &original_config) {
#if DXOLLER_COMPAT
    ::config effective_config=original_config;
    if(dxoller_mode){dxoller_input_config(&effective_config);
      buttons_debounce.configure(effective_config.iidx_keys.button_debounce,effective_config.sdvx_keys.button_release_debounce,7);}
    const auto &config=effective_config;
#else
    const auto &config=original_config;
#endif
    HID_Task(led_data, joystick_out_state);

    tt_x.poll();
    const auto now = current_milliseconds();
#if DXOLLER_COMPAT
    if(dxoller_mode)dxoller_lighting_activity(now,button_state,tt_x.transitions());
#endif
    uint8_t filtered;
#if DXOLLER_COMPAT
    if(dxoller_mode) {
      uint8_t start,reverse;dxoller_scratch_counts(&start,&reverse);start=dxoller_effective_word(10,start);reverse=dxoller_effective_word(15,reverse);
      const uint8_t resolution=dxoller_effective_word(9,dxoller_resolution());
      if(start!=dx_start_seen || reverse!=dx_reverse_seen || resolution!=dx_resolution_seen) {
        dx_start_seen=start;dx_reverse_seen=reverse;dx_resolution_seen=resolution;
        turntable_gate.reset(tt_x.get(),delayed_position,now);
        turntable_direction.reset(delayed_position,now);
        analog_turntable.reset(delayed_position,now);
        turntable_delay.reset(now,{delayed_position,0},config.tt_delay_ms & 127);
        dx_reverse_gap.reset();
      }
      // DX resolution owns the scale; legacy sensitivity must not attenuate it again.
      filtered=turntable_gate.update_milli_split(tt_x.last_step(),now,start,reverse,1000,1u<<resolution);
      dxoller_preview_step(turntable_gate.scaled_steps());
    } else
#endif
    filtered = turntable_gate.update_milli(tt_x.last_step(), now, config.tt_deadzone, turntable_multiplier(config));
    const auto accepted_steps = turntable_gate.accepted_steps();
    // Hardware color shortcuts follow actual motion, without extending it through the hold period.
    button_x.direction = accepted_steps > 0 ? 1 : accepted_steps < 0 ? -1 : 0;
    // Digital and analog reports share the same encoder-qualified movement.
    // Config v48 stores hold bit 8 in the delay byte.
    const uint16_t hold_ms = config.tt_sustain_ms + ((config.tt_delay_ms & 128) ? 256 : 0);
    auto tt1_report = turntable_direction.update_steps(accepted_steps, now, hold_ms);
#if DXOLLER_COMPAT
    if(dxoller_mode) tt1_report=dx_reverse_gap.update(tt1_report,now,
      config.sdvx_keys.padding[3]==0xd7?config.sdvx_keys.padding[2]:0);
#endif
    // DXOLLER's mouse and wheel need signed movement before the HID axis wraps
    // at 256. The legacy Beefboard axis path keeps its existing filtering.
#if DXOLLER_COMPAT
    const auto analog_position = dxoller_mode
      ? analog_turntable.update_steps(turntable_gate.scaled_steps(),now,
          hold_ms,!turntable_gate.reversing())
      : analog_turntable.update(filtered,now,1,hold_ms,
          tt_x.transitions(),!turntable_gate.reversing());
#else
    const auto analog_position = analog_turntable.update(filtered, now,
      1, hold_ms, tt_x.transitions(), !turntable_gate.reversing());
#endif
    const auto delayed = turntable_delay.update(now,
      {analog_position, tt1_report}, config.tt_delay_ms & 127);
    delayed_position = delayed.position;
#if DXOLLER_COMPAT
    if(dxoller_mode){uint8_t options[3];dxoller_keyboard_options(options);
      const int32_t delta=analog_turntable.last_delta();
      if(dxoller_run_mode()==4 && config.iidx_input_mode==InputMode::Keyboard && !options[0]){
        dx_mouse_pending=dxoller_accumulate_delta(dx_mouse_pending,delta);
      }else dx_mouse_pending=0;
    }
#endif
    process_buttons(delayed.direction);
#if DXOLLER_COMPAT
    if(dxoller_mode && dxoller_run_mode()==2){dx_fn1.update(button_state&(1u<<7),accepted_steps!=0,now);dx_fn2.update(button_state&(1u<<8),accepted_steps!=0,now);}
    else {dx_fn1.reset();dx_fn2.reset();}
#endif
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    diagnostics.buttons = button_state;
    diagnostics.sensor_ab = ((PINF & 0x01) << 1) | ((PINF >> 1) & 0x01);
    diagnostics.raw_position = tt_x.get();
    diagnostics.filtered_position = filtered;
    diagnostics.output_position = delayed_position;
    diagnostics.direction = delayed.direction;
    diagnostics.transitions = tt_x.transitions();
    diagnostics.last_transition_ms = tt_x.last_interval();
    // LED preview is generated locally by the app; reserved report bytes remain zero.
    }

    uint16_t lighting_buttons=led_data.buttons;
#if DXOLLER_COMPAT
    if(dxoller_mode){uint8_t options[4];dxoller_hid_options(options);if(!options[2])lighting_buttons=button_state;}
#endif
    update_button_lighting(lighting_buttons);
    latest_tt_report = tt1_report;
  }

  void UsbHandler::config_update(const config &new_config) {
    if (turntable_multiplier(new_config) != turntable_multiplier(current_config) ||
        new_config.reverse_tt != current_config.reverse_tt ||
        new_config.tt_ratio != current_config.tt_ratio ||
        new_config.tt_deadzone != current_config.tt_deadzone ||
        new_config.tt_sustain_ms != current_config.tt_sustain_ms ||
        new_config.tt_delay_ms != current_config.tt_delay_ms ||
        new_config.digital_tt != current_config.digital_tt
#if DXOLLER_COMPAT
        || new_config.sdvx_keys.padding[2] != current_config.sdvx_keys.padding[2] ||
        new_config.sdvx_keys.padding[3] != current_config.sdvx_keys.padding[3]
#endif
        ) {
      const auto now = current_milliseconds();
      turntable_gate.reset(tt_x.get(), delayed_position, now);
      analog_turntable.reset(delayed_position, now);
      turntable_direction.reset(delayed_position, now);
#if DXOLLER_COMPAT
      dx_reverse_gap.reset();
#endif
      turntable_delay.reset(now, {delayed_position, 0}, new_config.tt_delay_ms & 127);
    }
    if (new_config.tt_effect != current_config.tt_effect) {
      RgbManager::Turntable::set_leds_off();
      RgbManager::Turntable::force_update = true;
    }
    if (new_config.bar_effect != current_config.bar_effect) {
      RgbManager::Bar::set_leds_off();
      RgbManager::Bar::force_update = true;
    }
    update_tt_transitions(new_config.reverse_tt);
    buttons_debounce.configure(new_config.iidx_keys.button_debounce,
                          new_config.sdvx_keys.button_release_debounce, 7);
    effectors_debounce.configure(new_config.iidx_effectors_debounce);
  }

  void usb_init(const config &config) {
    usb_desc_init(config.controller_type);

    ::usb_handler = &usb_handler;
    get_button_combo_callback = get_button_combo;

    button_x.init(1, true, delayed_position);
    delayed_position = tt_x.get();
#if DXOLLER_COMPAT
    dx_mouse_pending=0;
#endif
    turntable_gate.reset(tt_x.get(), delayed_position, current_milliseconds());
    analog_turntable.reset(delayed_position, current_milliseconds());
    turntable_delay.reset(current_milliseconds(), {delayed_position, 0}, config.tt_delay_ms & 127);
    buttons_debounce.init(config.iidx_keys.button_debounce,
                          config.sdvx_keys.button_release_debounce, 7);
    effectors_debounce.init(config.iidx_effectors_debounce);

    update_tt_transitions(config.reverse_tt);

    RgbManager::init(config);
  }
}


