#include "../encoder_position.h"
#include <assert.h>
#include <stdio.h>

int main() {
  EncoderPosition normal;
  for (int count = 1; count <= 256; ++count) {
    normal.update_milli(1, 1000);
    assert(normal.get() == count % 256);
  }

  EncoderPosition half;
  for (int count = 1; count <= 20; ++count) {
    half.update_milli(1, 500);
    assert(half.get() == count / 2);
  }

  EncoderPosition double_speed;
  double_speed.update_milli(1, 2000);
  assert(double_speed.get() == 2);
  double_speed.update_milli(-1, 2000);
  assert(double_speed.get() == 0);
  double_speed.update_milli(-1, 2000);
  assert(double_speed.get() == 254);

  EncoderPosition legacy;
  legacy.update(1, 6);
  assert(legacy.get() == 1);
  legacy.update(1, 3);
  assert(legacy.get() == 1);
  legacy.update(1, 3);
  assert(legacy.get() == 2);
  legacy.update(-1, 10);
  assert(legacy.get() == 0);

  puts("PASS: turntable gain, fractional movement, reversal and position wrap");
}
