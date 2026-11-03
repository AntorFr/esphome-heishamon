// Host-side tests of the room compensation maths (no ESPHome needed):
//   c++ -std=c++17 -I components/heishamon tests/test_room_compensation.cpp -o /tmp/t && /tmp/t
#include "room_compensation.h"

#include <cmath>
#include <cstdio>

using esphome::heishamon::RoomCompensator;

static int failures = 0;

static void check(bool ok, const char *what) {
  if (!ok) {
    std::printf("FAIL: %s\n", what);
    failures++;
  }
}

static bool near(float a, float b, float tolerance = 0.01f) { return std::fabs(a - b) <= tolerance; }

int main() {
  {
    RoomCompensator c;
    check(near(c.update(19.0f, 20.0f, 0.0f), 2.0f), "first sample is proportional only");
    check(c.quantize(2.0f, 0) == 2, "2.0 rounds to a 2 K shift");
  }
  {
    RoomCompensator c;
    check(near(c.update(15.0f, 20.0f, 0.0f), 5.0f), "output clamped to +max_shift");
    check(near(c.update(25.0f, 20.0f, 0.0f), -5.0f), "output clamped to -max_shift");
  }
  {
    RoomCompensator c;
    check(c.quantize(0.6f, 0) == 0, "0.6 stays inside the band around 0");
    check(c.quantize(0.75f, 0) == 1, "0.75 leaves the band and moves to 1");
    check(c.quantize(0.35f, 1) == 1, "0.35 stays inside the band around 1");
    check(c.quantize(0.25f, 1) == 0, "0.25 leaves the band and falls back to 0");
    check(c.quantize(9.0f, 0) == 5, "quantize clamps to +max_shift");
    check(c.quantize(0.0f, 7) == 0, "an out-of-range current shift is not held");
  }
  {
    // A steady 0.5 K error for one integral time doubles the proportional action
    RoomCompensator c;
    float out = 0.0f;
    for (int i = 0; i < 24; i++)
      out = c.update(19.5f, 20.0f, 600.0f);
    check(near(out, 2.0f), "integral repeats the proportional action after integral_time");
  }
  {
    // Saturated for a day, then the room overshoots: no wound-up integral to unwind
    RoomCompensator c;
    for (int i = 0; i < 144; i++)
      c.update(17.0f, 20.0f, 600.0f);
    check(near(c.integral(), 0.0f), "no integration while saturated in the error direction");
    check(near(c.update(20.5f, 20.0f, 0.0f), -1.0f), "output reacts at once once the error flips");
  }
  {
    // A small error for a very long time saturates instead of growing without bound
    RoomCompensator c;
    float out = 0.0f;
    for (int i = 0; i < 2000; i++)
      out = c.update(19.9f, 20.0f, 600.0f);
    check(near(out, 5.0f), "long small error ends saturated");
    float limit = 5.0f * c.params.integral_time / c.params.gain;
    check(c.integral() <= limit + 0.01f, "integral bounded to the full range");
  }
  {
    RoomCompensator a, b;
    a.update(19.5f, 20.0f, 600.0f);
    b.update(19.5f, 20.0f, 1.0e6f);
    check(near(a.integral(), b.integral()), "long gaps are capped to max_step");
    RoomCompensator n;
    n.update(19.5f, 20.0f, -50.0f);
    check(near(n.integral(), 0.0f), "negative dt integrates nothing");
    a.reset();
    check(near(a.integral(), 0.0f), "reset clears the integral");
  }

  if (failures == 0)
    std::printf("All room compensation tests passed\n");
  return failures == 0 ? 0 : 1;
}
