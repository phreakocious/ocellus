#include <unity.h>
#include "../../frame_pace.h"

static const uint32_t kDelay = 33;   // maxFps 30

void test_on_time_start_keeps_the_grid() {
  TEST_ASSERT_EQUAL_UINT32(1033, nextFrameDeadline(1000, 1000, kDelay));
}

void test_late_start_within_jitter_keeps_the_grid() {   // the bug: now + 33 lost the late millisecond
  TEST_ASSERT_EQUAL_UINT32(1033, nextFrameDeadline(1001, 1000, kDelay));
  TEST_ASSERT_EQUAL_UINT32(1033, nextFrameDeadline(1000 + FRAME_JITTER_MS - 1, 1000, kDelay));
}

void test_overrun_past_jitter_reanchors_on_now() {     // mode entry, a slide load: no catch-up burst
  TEST_ASSERT_EQUAL_UINT32(1000 + FRAME_JITTER_MS + kDelay, nextFrameDeadline(1000 + FRAME_JITTER_MS, 1000, kDelay));
  TEST_ASSERT_EQUAL_UINT32(1250 + kDelay, nextFrameDeadline(1250, 1000, kDelay));
}

void test_uncapped_runs_from_now() {
  TEST_ASSERT_EQUAL_UINT32(1001, nextFrameDeadline(1001, 1000, 0));
}

void test_millis_wrap() {
  TEST_ASSERT_EQUAL_UINT32(0xFFFFFFF0u + kDelay, nextFrameDeadline(0xFFFFFFF1u, 0xFFFFFFF0u, kDelay));
  TEST_ASSERT_EQUAL_UINT32(kDelay - 1, nextFrameDeadline(1, 0xFFFFFFFFu, kDelay));   // 2 ms late across the wrap
}

void test_jittered_starts_hold_the_rate() {   // 300 frames, each 0, 1 or 2 ms late: the grid never slips
  uint32_t deadline = 5000;
  for (uint32_t i = 0; i < 300; i++) deadline = nextFrameDeadline(deadline + i % 3, deadline, kDelay);
  TEST_ASSERT_EQUAL_UINT32(5000 + 300 * kDelay, deadline);
}

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_on_time_start_keeps_the_grid);
  RUN_TEST(test_late_start_within_jitter_keeps_the_grid);
  RUN_TEST(test_overrun_past_jitter_reanchors_on_now);
  RUN_TEST(test_uncapped_runs_from_now);
  RUN_TEST(test_millis_wrap);
  RUN_TEST(test_jittered_starts_hold_the_rate);
  return UNITY_END();
}
