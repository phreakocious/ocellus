#include <unity.h>
#include "../../flush_clock.h"

// Measured on 8701 in eye 0, 2026-12-07: flush 19.5 / 15.5 / 14.3 ms at 80 / 160 / 240 MHz.
static const uint32_t kMeasured[3] = {19500, 15500, 14300};

void test_nothing_measured_keeps_full_clock() {
  const uint32_t none[3] = {0, 0, 0};
  TEST_ASSERT_EQUAL_UINT16(240, flushClockPick(30000, none));
}

void test_eye0_budget_takes_80() {           // render 5.5 ms of a 33 ms frame leaves ~27.5 ms
  TEST_ASSERT_EQUAL_UINT16(80, flushClockPick(27500, kMeasured));
}

void test_yinyang_budget_takes_160() {       // render 11.4 ms leaves ~21.5 ms: 80 would eat the nap
  TEST_ASSERT_EQUAL_UINT16(160, flushClockPick(21500, kMeasured));
}

void test_tight_budget_keeps_full_clock() {
  TEST_ASSERT_EQUAL_UINT16(240, flushClockPick(20000, kMeasured));
}

void test_overrun_or_uncapped_keeps_full_clock() {
  TEST_ASSERT_EQUAL_UINT16(240, flushClockPick(0, kMeasured));
  TEST_ASSERT_EQUAL_UINT16(240, flushClockPick(-4000, kMeasured));
}

void test_margin_is_inclusive_at_the_edge() {
  TEST_ASSERT_EQUAL_UINT16(80, flushClockPick(19500 + FLUSH_CLOCK_MARGIN_US, kMeasured));
  TEST_ASSERT_EQUAL_UINT16(160, flushClockPick(19500 + FLUSH_CLOCK_MARGIN_US - 1, kMeasured));
}

void test_unmeasured_clocks_scale_from_240() {   // 14300 x1.45 = 20735, x1.10 = 15730
  const uint32_t only240[3] = {0, 0, 14300};
  TEST_ASSERT_EQUAL_UINT16(80, flushClockPick(20735 + FLUSH_CLOCK_MARGIN_US, only240));
  TEST_ASSERT_EQUAL_UINT16(160, flushClockPick(20735 + FLUSH_CLOCK_MARGIN_US - 1, only240));
  TEST_ASSERT_EQUAL_UINT16(240, flushClockPick(15730 + FLUSH_CLOCK_MARGIN_US - 1, only240));
}

void test_a_measured_time_beats_the_scaled_guess() {   // 19.5 ms measured fits where the 20.7 ms guess would not
  const uint32_t measured80[3] = {19500, 0, 14300};
  TEST_ASSERT_EQUAL_UINT16(80, flushClockPick(19500 + FLUSH_CLOCK_MARGIN_US, measured80));
}

void test_index_maps_each_clock() {
  TEST_ASSERT_EQUAL_INT(0, flushClockIndex(80));
  TEST_ASSERT_EQUAL_INT(1, flushClockIndex(160));
  TEST_ASSERT_EQUAL_INT(2, flushClockIndex(240));
}

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_nothing_measured_keeps_full_clock);
  RUN_TEST(test_eye0_budget_takes_80);
  RUN_TEST(test_yinyang_budget_takes_160);
  RUN_TEST(test_tight_budget_keeps_full_clock);
  RUN_TEST(test_overrun_or_uncapped_keeps_full_clock);
  RUN_TEST(test_margin_is_inclusive_at_the_edge);
  RUN_TEST(test_unmeasured_clocks_scale_from_240);
  RUN_TEST(test_a_measured_time_beats_the_scaled_guess);
  RUN_TEST(test_index_maps_each_clock);
  return UNITY_END();
}
