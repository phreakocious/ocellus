#include <cmath>
#include <vector>
#include <unity.h>
#include "../../hourglass.h"

using namespace hourglass;

static void run(State& s, float gy, float seconds, float fps, uint32_t& t) {
  int n = (int)lroundf(seconds * fps);
  for (int i = 0; i < n; i++) { t += (uint32_t)lroundf(1000.0f / fps); step(s, gy, 1.0f / fps, t); }
}

void test_a_full_run_takes_its_duration_then_glows() {
  State s; uint32_t t = 1000;
  step(s, 1.0f, 0, t); tap(s);                     // upright, refill: 3 min
  TEST_ASSERT_EQUAL_UINT32(180, remainingS(s));
  run(s, 1.0f, 90, 31, t);
  TEST_ASSERT_UINT32_WITHIN(1, 90, remainingS(s));
  TEST_ASSERT_TRUE(s.flowing);
  run(s, 1.0f, 91, 31, t);
  TEST_ASSERT_TRUE(s.done);
  TEST_ASSERT_FALSE(s.flowing);
  uint32_t first = s.doneMs;
  run(s, 1.0f, 2, 31, t);
  TEST_ASSERT_EQUAL_UINT32(first, s.doneMs);         // the end is announced once
  run(s, 1.0f, 7, 31, t);
  TEST_ASSERT_FALSE(s.done);                         // the glow ends after 8 s
}

// A real hourglass turned over after a minute of three runs back the minute that fell.
void test_turning_it_over_runs_back_what_fell() {
  State s; uint32_t t = 0;
  step(s, 1.0f, 0, t); tap(s);
  run(s, 1.0f, 60, 31, t);
  step(s, -1.0f, 0, t);
  TEST_ASSERT_UINT32_WITHIN(1, 60, remainingS(s));
  run(s, -1.0f, 61, 31, t);
  TEST_ASSERT_TRUE(s.done);
  TEST_ASSERT_FLOAT_WITHIN(1e-3f, 1.0f, s.u);        // all of it back in the screen-top bulb
}

// Run out, then turned straight back over inside the 8 s glow: the glow ends and the time counts again.
void test_turning_it_over_ends_the_glow() {
  State s; uint32_t t = 0;
  step(s, 1.0f, 0, t); tap(s);
  run(s, 1.0f, 181, 31, t);
  TEST_ASSERT_TRUE(s.done);
  run(s, -1.0f, 2, 31, t);
  TEST_ASSERT_FALSE(s.done);
  TEST_ASSERT_TRUE(s.flowing);
  TEST_ASSERT_UINT32_WITHIN(1, 178, remainingS(s));
}

void test_on_its_side_or_flat_the_sand_stops() {
  State s; uint32_t t = 0;
  step(s, 1.0f, 0, t); tap(s);
  run(s, 1.0f, 30, 31, t);
  uint32_t r = remainingS(s);
  run(s, 0.2f, 60, 31, t);                            // on its side
  TEST_ASSERT_EQUAL_UINT32(r, remainingS(s));
  TEST_ASSERT_FALSE(s.flowing);
  run(s, 0.0f, 60, 31, t);                            // flat on a table
  TEST_ASSERT_EQUAL_UINT32(r, remainingS(s));
  TEST_ASSERT_EQUAL_INT8(1, s.down);                  // remembers which way was down
}

void test_one_tap_restarts_and_more_taps_choose_the_length() {
  State s; uint32_t t = 0;
  step(s, 1.0f, 0, t);
  tap(s); TEST_ASSERT_EQUAL_UINT32(180, remainingS(s));   // from empty: the same length, refilled
  tap(s); TEST_ASSERT_EQUAL_UINT32(300, remainingS(s));   // on a full bulb: the next length
  tap(s); TEST_ASSERT_EQUAL_UINT32(600, remainingS(s));
  run(s, 1.0f, 10, 31, t);
  tap(s); TEST_ASSERT_EQUAL_UINT32(600, remainingS(s));   // mid-run: a restart, same length
  tap(s); TEST_ASSERT_EQUAL_UINT32(1500, remainingS(s));
  tap(s); TEST_ASSERT_EQUAL_UINT32(60, remainingS(s));    // 25 min wraps to 1 min
}

void test_the_same_minute_at_any_frame_rate() {
  State a, b; uint32_t t1 = 0, t2 = 0;
  step(a, 1.0f, 0, t1); tap(a); step(b, 1.0f, 0, t2); tap(b);
  run(a, 1.0f, 60, 31, t1); run(b, 1.0f, 60, 10, t2);
  TEST_ASSERT_FLOAT_WITHIN(1e-3f, a.u, b.u);
}

void test_a_stalled_frame_counts_half_a_second() {
  State s; step(s, 1.0f, 0, 0); tap(s);
  step(s, 1.0f, 30.0f, 30000);
  TEST_ASSERT_UINT32_WITHIN(1, 180, remainingS(s));
}

void test_sand_piles_taller_at_the_narrow_neck() {
  TEST_ASSERT_EQUAL_INT(0, sandRows(0.0f, true));
  TEST_ASSERT_EQUAL_INT(BULB_H, sandRows(1.0f, false));
  int prev = 0;
  for (int i = 1; i <= 10; i++) { int r = sandRows(i / 10.0f, true); TEST_ASSERT_TRUE(r >= prev); prev = r; }
  TEST_ASSERT_TRUE(sandRows(0.3f, true) > sandRows(0.3f, false));   // the same sand stands higher where the glass is narrow
}

static int countSand(const std::vector<uint16_t>& fb, int x0, int x1, int y0, int y1) {
  int n = 0;
  for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) n += fb[y * RES + x] == SAND;
  return n;
}
void test_render_shows_the_stream_and_turns_the_label() {
  std::vector<uint16_t> fb(RES * RES);
  State s; step(s, 1.0f, 0, 0); tap(s); step(s, 1.0f, 0.03f, 30);
  render(fb.data(), s, 30, 1);
  TEST_ASSERT_TRUE(countSand(fb, CX, CX, CY + 5, CY + 40) > 30);     // the falling stream below the neck
  TEST_ASSERT_TRUE(countSand(fb, CX - 30, CX + 30, CY - 60, CY - 10) > 500);   // the top bulb is full
  auto inkIn = [&](int x0, int x1) {                // label pixels in any of its colours (running, idle, done)
    int n = 0;
    for (int y = CY - 16; y < CY + 16; y++)
      for (int x = x0; x <= x1; x++) { uint16_t c = fb[y * RES + x]; n += c == INK || c == DIM || c == GLOW; }
    return n;
  };
  TEST_ASSERT_TRUE(inkIn(CX + 30, 230) > 50);  TEST_ASSERT_EQUAL_INT(0, inkIn(10, CX - 30));
  step(s, -1.0f, 0.03f, 60);                          // held the other way up: the label turns over
  render(fb.data(), s, 60, 1);
  TEST_ASSERT_TRUE(inkIn(10, CX - 30) > 50);   TEST_ASSERT_EQUAL_INT(0, inkIn(CX + 30, 230));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_a_full_run_takes_its_duration_then_glows);
  RUN_TEST(test_turning_it_over_runs_back_what_fell);
  RUN_TEST(test_turning_it_over_ends_the_glow);
  RUN_TEST(test_on_its_side_or_flat_the_sand_stops);
  RUN_TEST(test_one_tap_restarts_and_more_taps_choose_the_length);
  RUN_TEST(test_the_same_minute_at_any_frame_rate);
  RUN_TEST(test_a_stalled_frame_counts_half_a_second);
  RUN_TEST(test_sand_piles_taller_at_the_narrow_neck);
  RUN_TEST(test_render_shows_the_stream_and_turns_the_label);
  return UNITY_END();
}
