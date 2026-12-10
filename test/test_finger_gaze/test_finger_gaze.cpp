#include <cmath>
#include <unity.h>
#include "../../finger_gaze.h"

static void hold(FingerGaze& g, int fx, int fy, uint32_t& t, uint32_t ms, uint32_t frame, float& cx, float& cy) {
  for (uint32_t end = t + ms; t < end; t += frame) fingerGazeStep(g, true, fx, fy, t, cx, cy);
}

void test_gaze_settles_on_the_finger() {
  FingerGaze g; float cx = 120, cy = 120; uint32_t t = 1000;
  hold(g, 160, 90, t, 400, 32, cx, cy);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 160, cx);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 90, cy);
}

// A finger at the rim pulls the gaze only as far as the wander's own reach.
void test_gaze_stops_at_the_wander_reach() {
  FingerGaze g; float cx = 120, cy = 120; uint32_t t = 0;
  hold(g, 239, 120, t, 600, 32, cx, cy);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 120 + FINGER_GAZE_R, cx);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 120, cy);
  hold(g, 0, 0, t, 600, 32, cx, cy);
  float r = sqrtf((cx - 120) * (cx - 120) + (cy - 120) * (cy - 120));
  TEST_ASSERT_FLOAT_WITHIN(0.5f, FINGER_GAZE_R, r);
}

// Not a snap: the first frame of a touch moves the gaze only part of the way.
void test_gaze_moves_smoothly_not_in_one_jump() {
  FingerGaze g; float cx = 120, cy = 120; uint32_t t = 0;
  fingerGazeStep(g, true, 200, 120, t, cx, cy);
  TEST_ASSERT_EQUAL_FLOAT(120, cx);                  // the touch's first frame has no elapsed time
  fingerGazeStep(g, true, 200, 120, t + 32, cx, cy);
  TEST_ASSERT_TRUE(cx > 120 && cx < 200);
}

void test_same_time_same_place_at_any_frame_rate() {
  FingerGaze c; float cx = 120, cy = 120;   // 16 ms frames against 48 ms frames, compared at t = 96 ms
  for (uint32_t t = 0; t <= 96; t += 16) fingerGazeStep(c, true, 60, 180, t, cx, cy);
  FingerGaze d; float dx = 120, dy = 120;
  for (uint32_t t = 0; t <= 96; t += 48) fingerGazeStep(d, true, 60, 180, t, dx, dy);
  TEST_ASSERT_FLOAT_WITHIN(0.05f, cx, dx);
  TEST_ASSERT_FLOAT_WITHIN(0.05f, cy, dy);
}

void test_release_is_reported_once() {
  FingerGaze g; float cx = 120, cy = 120;
  TEST_ASSERT_EQUAL(FG_IDLE, fingerGazeStep(g, false, 0, 0, 0, cx, cy));
  TEST_ASSERT_EQUAL(FG_FOLLOW, fingerGazeStep(g, true, 100, 100, 10, cx, cy));
  TEST_ASSERT_EQUAL(FG_RELEASED, fingerGazeStep(g, false, 0, 0, 42, cx, cy));
  TEST_ASSERT_EQUAL(FG_IDLE, fingerGazeStep(g, false, 0, 0, 74, cx, cy));
}

// A down bit that never clears is a wedged bus: after 30 s the wander takes the gaze back, and it
// stays back until the bit clears.
void test_a_stuck_finger_lets_go_after_thirty_seconds() {
  FingerGaze g; float cx = 120, cy = 120; uint32_t t = 0;
  hold(g, 200, 200, t, FINGER_GAZE_STUCK_MS, 100, cx, cy);
  TEST_ASSERT_EQUAL(FG_IDLE, fingerGazeStep(g, true, 200, 200, t, cx, cy));
  float x = cx;
  TEST_ASSERT_EQUAL(FG_IDLE, fingerGazeStep(g, true, 10, 10, t + 100, cx, cy));
  TEST_ASSERT_EQUAL_FLOAT(x, cx);                     // no longer moved by the finger
  TEST_ASSERT_EQUAL(FG_IDLE, fingerGazeStep(g, false, 0, 0, t + 200, cx, cy));
  TEST_ASSERT_EQUAL(FG_FOLLOW, fingerGazeStep(g, true, 200, 200, t + 300, cx, cy));   // a real touch after
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_gaze_settles_on_the_finger);
  RUN_TEST(test_gaze_stops_at_the_wander_reach);
  RUN_TEST(test_gaze_moves_smoothly_not_in_one_jump);
  RUN_TEST(test_same_time_same_place_at_any_frame_rate);
  RUN_TEST(test_release_is_reported_once);
  RUN_TEST(test_a_stuck_finger_lets_go_after_thirty_seconds);
  return UNITY_END();
}
