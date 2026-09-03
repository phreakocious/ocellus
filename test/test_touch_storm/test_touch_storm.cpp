#include <unity.h>
#include "../../touch.h"

// Drive the guard for `windows` one-second windows at a constant edge rate.
// Returns the window index (1-based) that tripped it, or 0 if it never did.
static uint32_t run(uint32_t hz, uint32_t windows) {
  TouchStormGuard g;
  uint32_t count = 0, t = 5000;             // start away from 0 so millis()==0 is not special
  touchStormStep(g, t, count);              // priming call: seeds the window, never trips
  for (uint32_t w = 1; w <= windows; w++) {
    t += 1000; count += hz;
    if (touchStormStep(g, t, count)) return w;
  }
  return 0;
}

// The direction that must never fire. MEASURED on 5AB0168701: a real finger peaked at 35027
// edges/s across a 7s burst of deliberate swiping. Held here for far longer than any human touch.
void test_a_real_finger_never_trips() {
  TEST_ASSERT_EQUAL_UINT32(0, run(35027, 60));
}

// The direction that must fire. MEASURED on 5AB0168801: 817600-924105 edges/s, permanent.
// Trips on the third over-bar window and not before -- one and two must not be enough.
void test_the_measured_fault_trips_on_the_third_window() {
  TEST_ASSERT_EQUAL_UINT32(TOUCH_STORM_WINDOWS, run(817600, 10));
  TEST_ASSERT_EQUAL_UINT32(0, run(817600, TOUCH_STORM_WINDOWS - 1));
}

// The threshold itself, so it is a tested number and not a comment. Both sides, adjacent values.
void test_the_bar_is_exclusive_and_is_where_it_says_it_is() {
  TEST_ASSERT_EQUAL_UINT32(0, run(TOUCH_STORM_HZ, 60));            // at the bar: not over it
  TEST_ASSERT_EQUAL_UINT32(TOUCH_STORM_WINDOWS, run(TOUCH_STORM_HZ + 1, 10));
}

// A burst that clears must reset the run, or a long enough session of ordinary use would
// eventually accumulate three scattered over-bar windows and detach a healthy panel.
void test_a_gap_below_the_bar_resets_the_run() {
  TouchStormGuard g;
  uint32_t count = 0, t = 5000;
  touchStormStep(g, t, count);
  const uint32_t hot = TOUCH_STORM_HZ * 4, cold = 100;
  for (uint32_t cycle = 0; cycle < 20; cycle++) {
    for (int i = 0; i < (int)TOUCH_STORM_WINDOWS - 1; i++) {      // two hot windows...
      t += 1000; count += hot;
      TEST_ASSERT_FALSE(touchStormStep(g, t, count));
    }
    t += 1000; count += cold;                                     // ...then one quiet one
    TEST_ASSERT_FALSE(touchStormStep(g, t, count));
  }
}

// The rate is per second, not per call: polling faster must not inflate it into a false trip.
void test_short_windows_do_not_count() {
  TouchStormGuard g;
  uint32_t count = 0, t = 5000;
  touchStormStep(g, t, count);
  for (uint32_t i = 0; i < 500; i++) {        // 10ms apart, the real touchPoll() cadence
    t += 10; count += TOUCH_STORM_HZ * 4 / 100;
    if (t - 5000 < 1000) TEST_ASSERT_FALSE(touchStormStep(g, t, count));
    else touchStormStep(g, t, count);
  }
}

// peakHz must carry the tripping rate out to the [tap] line; 0 would print DET@0 and say nothing.
void test_peak_reports_the_tripping_rate() {
  TouchStormGuard g;
  uint32_t count = 0, t = 5000;
  touchStormStep(g, t, count);
  for (uint32_t w = 0; w < TOUCH_STORM_WINDOWS; w++) { t += 1000; count += 850000; touchStormStep(g, t, count); }
  TEST_ASSERT_EQUAL_UINT32(850000, g.peakHz);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_a_real_finger_never_trips);
  RUN_TEST(test_the_measured_fault_trips_on_the_third_window);
  RUN_TEST(test_the_bar_is_exclusive_and_is_where_it_says_it_is);
  RUN_TEST(test_a_gap_below_the_bar_resets_the_run);
  RUN_TEST(test_short_windows_do_not_count);
  RUN_TEST(test_peak_reports_the_tripping_rate);
  return UNITY_END();
}
