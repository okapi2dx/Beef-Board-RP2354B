#include "axis.h"
#include "config.h"
#include <util/atomic.h>

#include "encoder_capture.h"
#if DXOLLER_COMPAT
extern bool dxoller_mode;
#endif
static EncoderCapture captured_x;
static volatile bool capture_enabled;
static uint8_t encoder_ab(){uint8_t pins=PINF;return ((pins&1u)<<1)|((pins>>1)&1u);}
void turntable_encoder_begin(){
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE){captured_x.begin(encoder_ab());capture_enabled=true;}
}
void turntable_encoder_sample(){if(capture_enabled)captured_x.sample(encoder_ab());}

int8_t tt_transitions[4][4];
AnalogAxis analog_x(PINF5);
AnalogAxis analog_y(PINF4);
QeAxis tt_x(&PINF, PINF0, PINF1);
QeAxis tt_y(&PINF, PINF2, PINF3);

AnalogAxis::AnalogAxis(uint8_t pin) : pin(pin){}

void AnalogAxis::poll() {
  // Select ADC channel
  ADMUX = (ADMUX & 0xF8) | (pin & 0x07);
  // Start conversion
  ADCSRA |= (1 << ADSC);
  // Wait for conversion to finish
  while (ADCSRA & (1 << ADSC));
  // Read 8-bits of ADC value
  position = ADCH;
}

uint8_t AnalogAxis::get() const {
  return position;
}

QeAxis::QeAxis(volatile uint8_t* PIN, uint8_t a_pin, uint8_t b_pin) : PIN(PIN), a_pin(a_pin), b_pin(b_pin){}

void QeAxis::poll() {
  if (this == &tt_x && capture_enabled) {
    int16_t steps;uint16_t edges;uint32_t now;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE){
      // Sample once more before draining; timer and main share one decoder.
      captured_x.sample(encoder_ab());steps=captured_x.pending;edges=captured_x.edges;
      captured_x.pending=0;captured_x.edges=0;now=milliseconds;
    }
    encoder_step=current_config.reverse_tt?-int32_t(steps):int32_t(steps);
#if DXOLLER_COMPAT
    if (dxoller_mode) captured_position += encoder_step;
    else
#endif
      if (encoder_step) position.update_milli(encoder_step, turntable_multiplier(current_config));
    if(edges){transition_count+=edges;uint32_t elapsed=now-last_transition_time;
      transition_interval=elapsed/edges>65535u?65535u:elapsed/edges;last_transition_time=now;}
    return;
  }
  // tt logic
  // example where tt_x wired to F0/F1:
  // curr is binary number ab
  // where a is the signal of F0
  // and b is the signal of F1
  // therefore when F0 == 1 and F1 == 0, then curr == 0b10
  const uint8_t a = (*PIN >> a_pin) & 1;
  const uint8_t b = (*PIN >> b_pin) & 1;
  const uint8_t curr = (a << 1) | b;

  const auto direction = tt_transitions[prev][curr];
  encoder_step = direction;
  if (direction) {
    uint32_t now;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { now = milliseconds; }
    const uint32_t elapsed = now - last_transition_time;
    transition_interval = elapsed > 65535 ? 65535 : elapsed;
    last_transition_time = now;
    transition_count++;
  }
  position.update_milli(direction, turntable_multiplier(current_config));
  prev = curr;
}

uint8_t QeAxis::get() const {
#if DXOLLER_COMPAT
  if(dxoller_mode && this==&tt_x)return captured_position;
#endif
  return position.get();
}
