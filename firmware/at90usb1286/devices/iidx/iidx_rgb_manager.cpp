#include "../../smooth_rainbow.h"
#include "../../dxoller_usb.h"
#include "../../dxoller_settings.h"
#include "../../../src/color_change.h"
#include "../../diagnostics.h"
#include <util/atomic.h>
#include "../beef.h"
#include "../bpm.h"
#include "config.h"
#include "iidx_rgb_manager.h"

enum {
  SPIN_TIMER = 50,
  FAST_SPIN_TIMER = 25,
  REACT_TIMER = 500,
  BREATHING_TIMER = 3000
};

namespace IIDX {
  namespace RgbManager {
    namespace Turntable {
      bool force_update;

      // Add a second-long rest period
      beef_breathing_t breathing_state = {};

      bool set_hsv(const HSV &hsv) {
        return RgbHelper::set_hsv(tt_leds, RgbHelper::num_tt_leds, hsv);
      }

      bool render_breathing(const HSV &hsv) {
        uint32_t now;
        ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { now = milliseconds; }
        const uint16_t time = beef_breathing_update(&breathing_state, now,
                                                   current_config.rainbow_spin_speed);
        const uint16_t theta = time / 8u;
        uint8_t value=quadwave8(theta > 255u ? 255u : theta);
#if DXOLLER_COMPAT
        if(dxoller_mode)value=(uint16_t(value)*hsv.v+127u)/255u;
#endif
        return set_hsv({ hsv.h, hsv.s, value });
      }

      bool set_leds_off() {
        return RgbHelper::set_rgb(tt_leds, RgbHelper::num_tt_leds, CRGB::Black);
      }

      SpinPattern spin_pattern;
      // Render two spinning LEDs
      bool spin(const HSV &hsv, const int8_t tt_report) {
        if (spin_pattern.update(tt_report, current_config.rainbow_spin_speed)) {
          set_leds_off();

          const auto colour = CHSV(hsv.h, 255, 255);
          const auto spin_counter = spin_pattern.get();
          tt_leds[spin_counter] = colour;
          tt_leds[spin_counter + (RgbHelper::num_tt_leds / 2)] = colour;

          return true;
        }
        return false;
      }

      beef_color_shift_t colour_shift_state = {};
      bool colour_shift(const HSV &hsv) {
        uint32_t now;
        ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { now = milliseconds; }
        const auto h = beef_color_shift_update(&colour_shift_state, now,
                                               current_config.rainbow_spin_speed);
        return set_hsv({ h, hsv.s, hsv.v });
      }

      bool render_rainbow(const HSV &hsv, const uint8_t pos) {
        bool update = false;
        const uint16_t hue_change = RgbHelper::num_tt_leds ? 65535u / RgbHelper::num_tt_leds : 0;
        uint16_t hue_offset = 0;
        // Start from the unscaled palette each frame. Scaling the previous
        // output compounds brightness and saturation when the phase is static.
        for (uint8_t i = 0; i < RgbHelper::num_tt_leds; i++) {
          CRGB rgb = CHSV(static_cast<uint8_t>(-pos + (hue_offset >> 8)), 240, 255);
          rgb += (CRGB::White - rgb).scale8(255 - hsv.s);
          rgb.nscale8(hsv.v);
          update |= tt_leds[i] != rgb;
          tt_leds[i] = rgb;
          hue_offset += hue_change;
        }

        return update;
      }

      SmoothRainbow rainbow_react_motion;
      bool render_rainbow_react(const HSV &hsv, const int8_t) {
        uint32_t now; uint8_t position;
        ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { now = milliseconds; position = diagnostics.output_position; }
        const uint16_t phase = rainbow_react_motion.update(now, position,
          current_config.reverse_tt, current_config.rainbow_spin_speed);
        bool changed = false;
        for (uint8_t i = 0; i < RgbHelper::num_tt_leds; ++i) {
          const uint16_t hue = static_cast<uint16_t>((static_cast<uint32_t>(i) * 65536UL) / RgbHelper::num_tt_leds - phase);
          // Interpolate neighboring hue values to retain sub-byte color motion.
          const uint8_t whole = hue >> 8;
          CRGB a, b;
          hsv2rgb_rainbow(CHSV(whole, hsv.s, hsv.v), a);
          hsv2rgb_rainbow(CHSV(static_cast<uint8_t>(whole + 1), hsv.s, hsv.v), b);
          const CRGB rgb = blend(a, b, static_cast<uint8_t>(hue));
          changed |= tt_leds[i] != rgb;
          tt_leds[i] = rgb;
        }
        return changed;
      }

      SpinPattern rainbow_spin_pattern(3, 2);
      bool render_rainbow_spin(const HSV &hsv,
                               const int8_t tt_report) {
        if (rainbow_spin_pattern.update(tt_report)) {
          const uint8_t pos = rainbow_spin_pattern.get() * current_config.rainbow_spin_speed;
          return render_rainbow(hsv, pos);
        }
        return false;
      }

      bool react(const int8_t tt_report, const HSV &hsv) {
        static uint8_t h = hsv.h;
        static timer scr_timer;

        switch (tt_report) {
          case 1:
            h = hsv.h;
            timer_arm(&scr_timer, REACT_TIMER);
            break;
          case -1:
            h = hsv.h + 128;
            timer_arm(&scr_timer, REACT_TIMER);
            break;
          default:
            break;
        }

        const uint8_t v = timer_is_active(&scr_timer) ? 255 : 64;

        return set_hsv({ h, hsv.s, v });
      }

      // Illuminate + as blue, - as red in two halves
      void reverse_tt(const bool reverse_tt) {
        auto first_half = CRGB::Blue;
        auto second_half = CRGB::Red;
        if (reverse_tt) {
          first_half = CRGB::Red;
          second_half = CRGB::Blue;
        }

        uint8_t i = 0;
        for (; i < RgbHelper::num_tt_leds / 2; i++) {
          tt_leds[i] = first_half;
        }
        for (; i < RgbHelper::num_tt_leds; i++) {
          tt_leds[i] = second_half;
        }

        timer_arm(&RgbHelper::combo_timer, CONFIG_CHANGE_NOTIFY_TIME);
        force_update = true;
      }

      void display_tt_change(const CRGB &colour,
                             const uint8_t value,
                             const uint8_t range) {
        const uint8_t num_of_leds = value * (RgbHelper::num_tt_leds / range);
        uint8_t i = 0;
        for (; i < num_of_leds; i++) {
          tt_leds[i] = colour;
        }
        for (; i < RgbHelper::num_tt_leds; i++) {
          tt_leds[i] = CRGB::Black;
        }

        timer_arm(&RgbHelper::combo_timer, CONFIG_CHANGE_NOTIFY_TIME);
        force_update = true;
      }

      // Match tt_report with physical turntable movement
      // -1 is clockwise, +1 is counter-clockwise
      int8_t normalise_tt_report(const bool reverse_tt,
                                 const int8_t tt_report) {
        return reverse_tt ? tt_report : -tt_report;
      }

      bool update(int8_t tt_report,
                  const rgb_light &lights) {
        if (!RgbHelper::num_tt_leds) return false;
        auto update = force_update;
#if DXOLLER_COMPAT
        if(dxoller_mode && dxoller_rgb_changed())update=true;
#endif

        // Ignore turntable effect if notifying a setting change
        if (timer_is_active(&RgbHelper::combo_timer)) {
          force_update = false;
          return update;
        }

#if DXOLLER_COMPAT
        if(dxoller_mode) {
          if(!dxoller_ring_enabled()){update|=set_leds_off();force_update=false;return update;}
          uint8_t options[4];dxoller_hid_options(options);
          if(options[3] && !joystick_out_state.on_standby()){update|=RgbHelper::set_rgb(tt_leds,RgbHelper::num_tt_leds,lights);force_update=false;return update;}
          uint8_t first[3];uint32_t frame_now;
          ATOMIC_BLOCK(ATOMIC_RESTORESTATE){frame_now=milliseconds;}
          if(dxoller_rgb_render(0,RgbHelper::num_tt_leds,frame_now,tt_report,first)) {
            for(uint8_t i=0;i<RgbHelper::num_tt_leds;++i){uint8_t color[3];
              dxoller_rgb_render(i,RgbHelper::num_tt_leds,frame_now,0,color);
              CRGB next(color[0],color[1],color[2]);update|=tt_leds[i]!=next;tt_leds[i]=next;}
            force_update=false;return update;
          }
        }
#endif
        switch(current_config.tt_effect) {
          case TurntableMode::Static:
            update |= set_hsv(current_config.tt_static_hsv);
            break;
          case TurntableMode::Spin:
            tt_report = normalise_tt_report(current_config.reverse_tt,
                                            tt_report);
            update |= spin(current_config.tt_spin_hsv, tt_report);
            break;
          case TurntableMode::Shift:
            update |= colour_shift(current_config.tt_shift_hsv);
            break;
          case TurntableMode::RainbowStatic:
            update |= render_rainbow(current_config.tt_rainbow_static_hsv, 0);
            break;
          case TurntableMode::RainbowReact:
            tt_report = normalise_tt_report(current_config.reverse_tt,
                                            tt_report);
            update |= render_rainbow_react(current_config.tt_rainbow_react_hsv,
                                           tt_report);
            break;
          case TurntableMode::RainbowSpin:
            tt_report = normalise_tt_report(current_config.reverse_tt,
                                            tt_report);
            update |= render_rainbow_spin(current_config.tt_rainbow_spin_hsv,
                                          tt_report);
            break;
          case TurntableMode::React:
            update |= react(tt_report, current_config.tt_react_hsv);
            break;
          case TurntableMode::Breathing:
            update |= render_breathing(current_config.tt_breathing_hsv);
            break;
          case TurntableMode::HID:
            update |= RgbHelper::hid(tt_leds, RgbHelper::num_tt_leds, lights);
            break;
          case TurntableMode::Disable:
            update |= set_leds_off();
            break;
          default:
            break;
        }

        force_update = false;
        return update;
      }
    }

    namespace Bar {
      bool force_update;

      enum class PlayerSide : uint8_t {
        P1,
        P2
      };

      bool set_leds_off() {
        return RgbHelper::set_rgb(bar_leds, RgbHelper::num_bar_leds, CRGB::Black);
      }

      void flip_leds(const PlayerSide side) {
        if (side == PlayerSide::P1) {
          // Flip for P1
          for (uint8_t i = 0; i < RgbHelper::num_bar_leds / 2; i++) {
            const auto tmp = bar_leds[i];
            bar_leds[i] = bar_leds[RgbHelper::num_bar_leds-1-i];
            bar_leds[RgbHelper::num_bar_leds-1-i] = tmp;
          }
        }
      }

      Bpm bpm(LIGHT_BAR_LEDS);
      bool spectrum(const PlayerSide side) {
        static uint8_t last_level;

        bpm.set_max_level(RgbHelper::num_bar_leds);
        const auto level = bpm.update(button_state);

        bool update = false;
        if (last_level != level) {
          update = true;
          set_leds_off();
          fill_rainbow(bar_leds, level, 0, -16);
          flip_leds(side);
        }

        last_level = level;
        return update;
      }

      Ticker tape_led_ticker(50);
      rgb_light tape_leds[LIGHT_BAR_LEDS];
      bool tape_led(const PlayerSide side) {
        auto update = false;
        HID_Task(tape_leds, lights_out_state);

        if (lights_out_state.on_standby()) {
          static uint8_t i = 0;
          const auto ticks = tape_led_ticker.get_ticks();
          update = ticks > 0;
          if (update) {
            set_leds_off();
            i = (i + ticks) % RgbHelper::num_bar_leds;
            bar_leds[RgbHelper::num_bar_leds - 1 - i] = CRGB::White;
          }
        } else {
          for (uint8_t i = 0; i < RgbHelper::num_bar_leds; ++i) {
            const auto rgb = CRGB(tape_leds[uint16_t(i) * LIGHT_BAR_LEDS / RgbHelper::num_bar_leds].r, tape_leds[uint16_t(i) * LIGHT_BAR_LEDS / RgbHelper::num_bar_leds].g, tape_leds[uint16_t(i) * LIGHT_BAR_LEDS / RgbHelper::num_bar_leds].b);
            update |= bar_leds[RgbHelper::num_bar_leds - 1 - i] != rgb;
            bar_leds[RgbHelper::num_bar_leds - 1 - i] = rgb;
          }
        }

        flip_leds(side);
        return update;
      }

      bool sync_turntable() {
        if (!RgbHelper::num_tt_leds) return set_leds_off();
        bool update = false;
        for (uint8_t i = 0; i < RgbHelper::num_bar_leds; i++) {
          const uint8_t tt_index = (static_cast<uint16_t>(i) * RgbHelper::num_tt_leds) / RgbHelper::num_bar_leds;
          update |= bar_leds[i] != tt_leds[tt_index];
          bar_leds[i] = tt_leds[tt_index];
        }
        return update;
      }

      bool update(const rgb_light &lights) {
        if (!RgbHelper::num_bar_leds) return false;
        auto update = force_update;
#if DXOLLER_COMPAT
        if(dxoller_mode && dxoller_rgb_changed())update=true;
#endif

#if DXOLLER_COMPAT
        if(dxoller_mode){uint32_t frame_now;ATOMIC_BLOCK(ATOMIC_RESTORESTATE){frame_now=milliseconds;}
          for(uint8_t i=0;i<RgbHelper::num_bar_leds;++i){uint8_t rgb[3];dxoller_bar_render(i,RgbHelper::num_bar_leds,frame_now,button_state,rgb);
            CRGB next(rgb[0],rgb[1],rgb[2]);update|=bar_leds[i]!=next;bar_leds[i]=next;}
          force_update=false;return update;
        }
#endif
        if (current_config.link_bar_effect) {
          update |= sync_turntable();
          force_update = false;
          return update;
        }

        switch(current_config.bar_effect) {
          case BarMode::Static:
            update |= RgbHelper::set_hsv(bar_leds, RgbHelper::num_bar_leds, current_config.bar_static_hsv);
            break;
          case BarMode::KeySpectrumP1:
            update |= spectrum(PlayerSide::P1);
            break;
          case BarMode::KeySpectrumP2:
            update |= spectrum(PlayerSide::P2);
            break;
          case BarMode::HID:
            update |= RgbHelper::hid(bar_leds, RgbHelper::num_bar_leds, lights);
            break;
          case BarMode::TapeLedP1:
            update |= tape_led(PlayerSide::P1);
            break;
          case BarMode::TapeLedP2:
            update |= tape_led(PlayerSide::P2);
            break;
          case BarMode::Disable:
            update |= set_leds_off();
            break;
          default:
            break;
        }

        force_update = false;
        return update;
      }
    }

    void init(const config &cfg) {
      (void)cfg;
      const uint16_t count = RgbHelper::num_tt_leds ? RgbHelper::num_tt_leds : 1;
      const uint16_t slow = SPIN_TIMER * 24u / count;
      const uint16_t fast = FAST_SPIN_TIMER * 24u / count;
      Turntable::spin_pattern.init(slow > 255 ? 255 : slow ? slow : 1,
                                   fast > 255 ? 255 : fast ? fast : 1,
                                   (count + 1u) / 2u);
    }

    void update(const int8_t tt_report,
                const hid_lights &led_state_from_hid_report) {
      if (!RgbHelper::ready_to_present()) {
        return;
      }

      if (Turntable::update(tt_report,
                            led_state_from_hid_report.tt_lights)) {
        RgbHelper::show_tt();
      }

#if LIGHT_BAR_LEDS > 0
      if (Bar::update(led_state_from_hid_report.bar_lights)) {
        RgbHelper::show_bar();
      }
#endif
    }
  }
}
