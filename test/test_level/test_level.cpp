#include <cmath>
#include <cstdlib>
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

// The row-span renderer against the plain per-pixel formula it replaced (the version that cost 26 ms
// on the S3), away from the bubble and the label, pixel for pixel. The angles stay off exact quarter
// turns: there the edge line lies exactly on d = +-1 at a pixel boundary, and either rounding is right.
static uint16_t reference(int x, int y, bool edge, float ux, float uy, uint16_t mark) {
  int dx = x - CX, dy = y - CY, r2 = dx * dx + dy * dy;
  if (r2 > VIAL_R * VIAL_R) return BG;
  uint16_t c = mix(LIQ, LIQ_RIM, r2 * 200 / (VIAL_R * VIAL_R));
  if (edge) {
    float d = dx * ux + dy * uy;
    if (d < -1.0f) c = AIR;
    else if (d < 1.0f) return mark;
  }
  if (!edge) for (int R : RINGS) if (r2 >= R * R - R && r2 <= R * R + R) return mix(c, mark, 230);
  if ((dx == 0 || dy == 0) && r2 > 100 && r2 < (VIAL_R - 4) * (VIAL_R - 4)) return mix(c, mark, 70);
  return c;
}
void test_render_matches_the_per_pixel_reference() {
  std::vector<uint16_t> fb(RES * RES);
  for (int view = 0; view < 2; view++)
    for (int a = -173; a <= 180; a += 25) {
      float r = a * D2R, gx, gy, gz;
      if (view) { gx = sinf(r); gy = cosf(r); gz = 0.05f; } else { tilted(4, (float)a, gx, gy, gz); }
      State s; s.edge = view;
      render(fb.data(), s, gx, gy, gz, true);
      float m = sqrtf(gx * gx + gy * gy), ux = gx / m, uy = gy / m;
      int lx = view ? CX - (int)(52 * ux) : CX, ly = view ? CY - (int)(52 * uy) : CY + 68;
      int bad = 0;
      for (int y = 0; y < RES; y++)
        for (int x = 0; x < RES; x++) {
          if (!view && abs(x - CX) <= BUBBLE_R + 3 && abs(y - CY) <= BUBBLE_R + 3) continue;   // bubble (flat, at rest)
          if (abs(x - lx) <= 48 && abs(y - ly) <= 20) continue;                         // label
          uint16_t mark = (view && fabsf(edgeDeg(gx, gy)) < LEVEL_DEG) ? LEVEL_GREEN : LEVEL_AMBER;
          if (fb[y * RES + x] != reference(x, y, view, ux, uy, mark)) bad++;
        }
      TEST_ASSERT_EQUAL_INT(0, bad);
    }
}

void test_one_tap_zeroes_on_the_reading() {
  Zero z;
  TEST_ASSERT_TRUE(zeroTap(z, 0.012f, -0.007f, 1000));
  TEST_ASSERT_EQUAL_FLOAT(0.012f, z.ox); TEST_ASSERT_EQUAL_FLOAT(-0.007f, z.oy);
  TEST_ASSERT_TRUE(zeroAwaitingFlip(z, 1000 + FLIP_MS - 1));
  TEST_ASSERT_FALSE(zeroAwaitingFlip(z, 1000 + FLIP_MS));
}
// A surface tilted 2 degrees and a chip 15 mg off: the flip-average finds the chip, not the surface.
void test_the_flip_average_cancels_the_surface() {
  const float sx = sinf(2 * D2R) * 0.6f, sy = sinf(2 * D2R) * 0.8f, ox = 0.015f, oy = -0.004f;
  Zero z;
  TEST_ASSERT_TRUE(zeroTap(z, sx + ox, sy + oy, 5000));            // facing one way
  TEST_ASSERT_TRUE(zeroTap(z, -sx + ox, -sy + oy, 20000));         // half a turn later, same spot
  TEST_ASSERT_FLOAT_WITHIN(1e-6f, ox, z.ox);
  TEST_ASSERT_FLOAT_WITHIN(1e-6f, oy, z.oy);
  TEST_ASSERT_FALSE(zeroAwaitingFlip(z, 20001));
}
void test_a_late_second_tap_starts_over() {
  Zero z;
  zeroTap(z, 0.02f, 0.0f, 0);
  TEST_ASSERT_TRUE(zeroTap(z, -0.01f, 0.0f, FLIP_MS + 5));
  TEST_ASSERT_EQUAL_FLOAT(-0.01f, z.ox);                            // a fresh first tap, not an average
  TEST_ASSERT_TRUE(zeroAwaitingFlip(z, FLIP_MS + 6));
}
void test_a_nan_reading_is_not_zeroed() {           // it would be saved to NVS and poison every reading after
  Zero z;
  TEST_ASSERT_FALSE(zeroTap(z, NAN, 0.0f, 0));
  TEST_ASSERT_FALSE(zeroTap(z, 0.0f, NAN, 0));
  TEST_ASSERT_EQUAL_FLOAT(0.0f, z.ox);
  TEST_ASSERT_FALSE(zeroAwaitingFlip(z, 1));
}
void test_a_tilted_unit_is_not_zeroed() {
  Zero z;
  zeroTap(z, 0.01f, 0.01f, 0);
  float gx, gy, gz; tilted(8, 30, gx, gy, gz);                      // 8 degrees: nobody's chip is that far off
  TEST_ASSERT_FALSE(zeroTap(z, gx, gy, 100));
  TEST_ASSERT_EQUAL_FLOAT(0.01f, z.ox);                             // unchanged, and still waiting for the flip
  TEST_ASSERT_TRUE(zeroAwaitingFlip(z, 200));
}
// The readout's low-pass: settles on the input, at any frame rate.
void test_readout_filter_settles_at_any_frame_rate() {
  State a, b;
  step(a, 0, 0, 1, 0); step(b, 0, 0, 1, 0);
  for (int i = 0; i < 6; i++)  step(a, 0.05f, 0, 1, 0.1f);
  for (int i = 0; i < 60; i++) step(b, 0.05f, 0, 1, 0.01f);
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, a.fx, b.fx);
  for (int i = 0; i < 30; i++) step(a, 0.05f, 0, 1, 0.1f);
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.05f, a.fx);
  State c; step(c, 0.03f, 0.02f, 0.9f, 0);                         // the first reading seeds it: no slide from 0
  TEST_ASSERT_EQUAL_FLOAT(0.03f, c.fx);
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
  RUN_TEST(test_render_matches_the_per_pixel_reference);
  RUN_TEST(test_one_tap_zeroes_on_the_reading);
  RUN_TEST(test_the_flip_average_cancels_the_surface);
  RUN_TEST(test_a_late_second_tap_starts_over);
  RUN_TEST(test_a_tilted_unit_is_not_zeroed);
  RUN_TEST(test_a_nan_reading_is_not_zeroed);
  RUN_TEST(test_readout_filter_settles_at_any_frame_rate);
  return UNITY_END();
}
