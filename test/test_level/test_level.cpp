#include <cmath>
#include <vector>
#include <unity.h>
#include "../../level.h"

using namespace level;

static const float D2R = 0.0174532925f;

// Gravity for a board tilted `deg` off flat, its low side toward screen direction `dirDeg` (0 = right, 90 = down).
static void tilted(float deg, float dirDeg, float& gx, float& gy, float& gz) {
  gx = sinf(deg * D2R) * cosf(dirDeg * D2R);
  gy = sinf(deg * D2R) * sinf(dirDeg * D2R);
  gz = cosf(deg * D2R);
}

void test_tilt_reads_degrees() {
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, tiltDeg(0, 0, 1));
  float gx, gy, gz;
  tilted(10, 30, gx, gy, gz);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 10.0f, tiltDeg(gx, gy, gz));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 10.0f, tiltDeg(gx, gy, -gz));   // face-down reads the same tilt
}

// The bubble floats UPHILL: low side to the right puts it left, low side down puts it up.
void test_bubble_rests_uphill_at_eight_px_per_degree() {
  float gx, gy, gz, tx, ty;
  tilted(2, 0, gx, gy, gz); target(gx, gy, gz, tx, ty);
  TEST_ASSERT_FLOAT_WITHIN(0.05f, -16.0f, tx);
  TEST_ASSERT_FLOAT_WITHIN(0.05f, 0.0f, ty);
  tilted(5, 90, gx, gy, gz); target(gx, gy, gz, tx, ty);
  TEST_ASSERT_FLOAT_WITHIN(0.05f, 0.0f, tx);
  TEST_ASSERT_FLOAT_WITHIN(0.05f, -40.0f, ty);
}

void test_bubble_parks_on_the_wall_past_the_scale() {
  float gx, gy, gz, tx, ty;
  tilted(30, 45, gx, gy, gz); target(gx, gy, gz, tx, ty);
  TEST_ASSERT_FLOAT_WITHIN(0.05f, MAX_OFF, sqrtf(tx * tx + ty * ty));
  TEST_ASSERT_TRUE(MAX_OFF + BUBBLE_R < VIAL_R);   // the bubble's far edge stays inside the liquid
}

// Critically damped: from rest, the bubble reaches the target within 1 s of 31 fps frames and never passes it.
void test_bubble_settles_without_overshoot() {
  State s;
  float gx, gy, gz, tx, ty;
  tilted(6, 0, gx, gy, gz); target(gx, gy, gz, tx, ty);   // tx = -48
  float far = 0;
  for (int f = 0; f < 31; f++) { step(s, gx, gy, gz, 0.032f); if (-s.x > far) far = -s.x; }
  TEST_ASSERT_FLOAT_WITHIN(0.5f, tx, s.x);
  TEST_ASSERT_TRUE(far <= -tx + 0.05f);
}

// The same second of motion lands in the same place at 15, 31 and 60 fps.
void test_motion_is_frame_rate_independent() {
  float gx, gy, gz; tilted(4, 120, gx, gy, gz);
  State a, b, c;
  for (int f = 0; f < 6; f++)  step(a, gx, gy, gz, 1.0f / 6 * 0.5f);
  for (int f = 0; f < 15; f++) step(b, gx, gy, gz, 1.0f / 15 * 0.5f);
  for (int f = 0; f < 30; f++) step(c, gx, gy, gz, 1.0f / 30 * 0.5f);
  TEST_ASSERT_FLOAT_WITHIN(0.3f, c.x, a.x); TEST_ASSERT_FLOAT_WITHIN(0.3f, c.y, a.y);
  TEST_ASSERT_FLOAT_WITHIN(0.3f, c.x, b.x); TEST_ASSERT_FLOAT_WITHIN(0.3f, c.y, b.y);
}

void test_stalled_frame_does_not_fling_the_bubble() {
  float gx, gy, gz; tilted(6, 0, gx, gy, gz);
  State s; step(s, gx, gy, gz, 5.0f);               // a 5 s gap counts as 0.1 s
  TEST_ASSERT_TRUE(fabsf(s.x) < 20.0f);
}

void test_edge_view_has_hysteresis() {
  State s;
  step(s, 0, 1, 0.50f, 0.03f); TEST_ASSERT_FALSE(s.edge);   // between the thresholds: stays flat
  step(s, 0, 1, 0.44f, 0.03f); TEST_ASSERT_TRUE(s.edge);
  step(s, 0, 1, 0.50f, 0.03f); TEST_ASSERT_TRUE(s.edge);    // between the thresholds: stays on edge
  step(s, 0, 1, 0.56f, 0.03f); TEST_ASSERT_FALSE(s.edge);
}

void test_edge_angle_folds_onto_the_nearest_quarter_turn() {
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, edgeDeg(0, 1));                        // gravity screen-down
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 10.0f, fabsf(edgeDeg(sinf(10 * D2R), cosf(10 * D2R))));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, fabsf(edgeDeg(1, 0)));                 // a quarter turn reads level
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, fabsf(edgeDeg(0, -1)));                // upside down reads level
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 40.0f, fabsf(edgeDeg(sinf(50 * D2R), cosf(50 * D2R))));
}

// The frame: black outside the vial, the 1-degree ring amber off level and green on it.
void test_render_marks_level_in_green() {
  std::vector<uint16_t> fb(RES * RES, 0x1234);
  State s;
  render(fb.data(), s, 0, 0, 1, true);
  TEST_ASSERT_EQUAL_HEX16(BG, fb[0]);
  float gx, gy, gz; tilted(3, 0, gx, gy, gz);
  render(fb.data(), s, gx, gy, gz, true);
  int ring = CY * RES + CX - 80;                    // 10-degree ring, due left: clear of the bubble and the label
  TEST_ASSERT_EQUAL_HEX16(mix(mix(LIQ, LIQ_RIM, 80 * 80 * 200 / (VIAL_R * VIAL_R)), LEVEL_AMBER, 230), fb[ring]);
  render(fb.data(), s, 0, 0, 1, true);
  TEST_ASSERT_EQUAL_HEX16(mix(mix(LIQ, LIQ_RIM, 80 * 80 * 200 / (VIAL_R * VIAL_R)), LEVEL_GREEN, 230), fb[ring]);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_tilt_reads_degrees);
  RUN_TEST(test_bubble_rests_uphill_at_eight_px_per_degree);
  RUN_TEST(test_bubble_parks_on_the_wall_past_the_scale);
  RUN_TEST(test_bubble_settles_without_overshoot);
  RUN_TEST(test_motion_is_frame_rate_independent);
  RUN_TEST(test_stalled_frame_does_not_fling_the_bubble);
  RUN_TEST(test_edge_view_has_hysteresis);
  RUN_TEST(test_edge_angle_folds_onto_the_nearest_quarter_turn);
  RUN_TEST(test_render_marks_level_in_green);
  return UNITY_END();
}
