#include <unity.h>
#include <cstdint>
#include "../../lab_clock.h"

// 0.45x exactly over many 33 ms frames: the remainder carries, so no 14-vs-14.85 drift.
void test_rate_is_exact_at_frame_steps() {
  LabClock c;
  uint32_t now = 1000;
  TEST_ASSERT_EQUAL_UINT32(0, c.step(now));            // first step only anchors
  for (int i = 0; i < 1000; i++) { now += 33; c.step(now); }
  TEST_ASSERT_EQUAL_UINT32(33000u * 9 / 20, c.t);      // 14850
}

// The bug this exists for: now*9/20 overflowed at ~5.5 days and fell back to 0. Here the clock
// keeps climbing by 0.45x of each step straight through the 5.5-day point and the 49.7-day
// millis() wrap, so a deadline set on it is reached on time.
void test_continuous_across_overflow_and_wrap() {
  const uint32_t starts[] = { 477218588u - 500, 0xFFFFFFFFu - 500 };   // now*9 overflow; millis() wrap
  for (uint32_t start : starts) {
    LabClock c;
    c.t = 0xFFFFFFFFu - 200;                           // the lab clock's own wrap lands mid-run too
    uint32_t now = start, t0 = c.step(now), prev = t0;
    uint32_t deadline = t0 + 300;                      // ~667 ms of wall time ahead
    bool hit = false;
    for (int i = 0; i < 100; i++) {
      now += 10;
      uint32_t t = c.step(now);
      TEST_ASSERT_TRUE(t - prev == 4 || t - prev == 5);   // 4.5 lab ms per 10 ms, never a jump
      prev = t;
      if ((int32_t)(t - deadline) >= 0) hit = true;
    }
    TEST_ASSERT_EQUAL_UINT32(450, prev - t0);          // 1000 ms -> 450 lab ms, exactly
    TEST_ASSERT_TRUE(hit);
  }
}

// Another mode ran for an hour: the scene resumes (one capped step), it does not fast-forward.
void test_gap_is_capped() {
  LabClock c;
  uint32_t now = 5000;
  c.step(now);
  now += 3600000u;
  TEST_ASSERT_EQUAL_UINT32(LabClock::STEP_CAP_MS * 9 / 20, c.step(now));   // 112
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_rate_is_exact_at_frame_steps);
  RUN_TEST(test_continuous_across_overflow_and_wrap);
  RUN_TEST(test_gap_is_capped);
  return UNITY_END();
}
