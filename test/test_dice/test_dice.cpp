#include <cmath>
#include <initializer_list>
#include <vector>
#include <unity.h>
#include "../../dice.h"

using namespace dice;

static void runTo(State& s, float until, float dt) { while (s.t < until && rolling(s)) step(s, dt); }
static bool square(float a) { float q = a / QUARTER; return fabsf(q - roundf(q)) < 1e-4f; }

void test_roll_lands_on_the_result_square_to_the_screen() {
  for (uint32_t r1 = 0; r1 < 12; r1++) {
    State s; roll(s, r1, 0x9E3779B9u * (r1 + 1));
    runTo(s, 10.0f, 1.0f / 31);
    TEST_ASSERT_FALSE(rolling(s));
    TEST_ASSERT_EQUAL_UINT8(1 + r1 % 6, s.face);
    TEST_ASSERT_TRUE(square(s.angle));
  }
}

// The die shows its result a quarter turn early, then only settles: the face never changes at rest.
void test_result_shows_before_the_die_settles() {
  for (uint32_t r2 = 1; r2 < 30; r2 += 7) {
    State s; roll(s, 3, r2 * 104729);
    float lastChange = 0; uint8_t last = s.face;
    while (rolling(s)) { step(s, 1.0f / 60); if (s.face != last) { last = s.face; lastChange = s.t; } }
    TEST_ASSERT_EQUAL_UINT8(s.result, s.face);
    TEST_ASSERT_TRUE(lastChange < ROLL_S * 0.6f);   // ease-out: the last quarter turn is the slow settle
  }
}

void test_the_tumble_changes_face_at_every_quarter_turn_but_the_last() {
  for (uint32_t r2 = 1; r2 < 40; r2 += 3) {
    State s; s.face = 2; roll(s, 4, r2 * 7919);
    int changes = 0; uint8_t last = s.face;
    while (rolling(s)) { step(s, 1.0f / 31); if (s.face != last) { changes++; last = s.face; } }
    TEST_ASSERT_INT_WITHIN(1, s.turns - 1, changes);   // the result may equal the face before it
    TEST_ASSERT_TRUE(s.turns >= MIN_TURNS && s.turns <= MAX_TURNS);
  }
}

void test_roll_is_a_function_of_time_not_frames() {
  State a, b; roll(a, 1, 777); roll(b, 1, 777);
  for (int i = 0; i < 8; i++) step(a, 1.0f / 15);    // both at t = 8/15 s
  for (int i = 0; i < 32; i++) step(b, 1.0f / 60);
  TEST_ASSERT_FLOAT_WITHIN(1e-3f, a.angle, b.angle);
  TEST_ASSERT_EQUAL_UINT8(a.face, b.face);
  runTo(a, 10, 1.0f / 15); runTo(b, 10, 1.0f / 60);
  TEST_ASSERT_EQUAL_UINT8(a.face, b.face);
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, a.angle, b.angle);
}

void test_a_stalled_frame_cannot_skip_the_tumble() {
  State s; roll(s, 0, 4242);
  step(s, 5.0f);                                  // counts as 0.1 s
  TEST_ASSERT_TRUE(rolling(s));
}

void test_a_roll_mid_roll_still_lands_square() {
  State s; roll(s, 2, 1111);
  runTo(s, 0.37f, 1.0f / 31);
  roll(s, 5, 2222);
  runTo(s, 10, 1.0f / 31);
  TEST_ASSERT_TRUE(square(s.angle));
  TEST_ASSERT_EQUAL_UINT8(6, s.face);
}

void test_next_face_is_any_other_face_never_the_same() {
  State s; s.seq = 99;
  int seen[7] = {0};
  for (int i = 0; i < 3000; i++) { uint8_t f = nextFace(s, 4); TEST_ASSERT_NOT_EQUAL(4, f); TEST_ASSERT_TRUE(f >= 1 && f <= 6); seen[f]++; }
  for (int f : {1, 2, 3, 5, 6}) TEST_ASSERT_INT_WITHIN(150, 600, seen[f]);
}

void test_lift_is_zero_at_rest_and_bounded() {
  State s; TEST_ASSERT_EQUAL_FLOAT(0, lift(s));
  roll(s, 0, 5);
  float hi = 0;
  while (rolling(s)) { step(s, 1.0f / 60); hi = std::max(hi, lift(s)); }
  TEST_ASSERT_TRUE(hi > 0.05f && hi <= 0.2f);
  TEST_ASSERT_EQUAL_FLOAT(0, lift(s));
}

// A square from x 10.5 to 20.5: the edge pixels are half covered, the inside full.
void test_fill_blends_edge_pixels_by_coverage() {
  std::vector<uint16_t> fb(RES * RES, 0);
  float xs[4] = {10.5f, 20.5f, 20.5f, 10.5f}, ys[4] = {30, 30, 40, 40};
  const uint16_t W = 0xFFFF;
  fillConvex(fb.data(), xs, ys, 4, W, true);
  for (int x = 11; x <= 19; x++) TEST_ASSERT_EQUAL_HEX16(W, fb[35 * RES + x]);   // the run every sub-row covers
  TEST_ASSERT_EQUAL_HEX16(mix(0, W, 128), fb[35 * RES + 10]);
  TEST_ASSERT_EQUAL_HEX16(mix(0, W, 128), fb[35 * RES + 20]);
  TEST_ASSERT_EQUAL_HEX16(0, fb[35 * RES + 9]);
  TEST_ASSERT_EQUAL_HEX16(0, fb[35 * RES + 21]);
  TEST_ASSERT_EQUAL_HEX16(0, fb[29 * RES + 15]);
  TEST_ASSERT_EQUAL_HEX16(W, fb[30 * RES + 15]);
  TEST_ASSERT_EQUAL_HEX16(W, fb[39 * RES + 15]);
  TEST_ASSERT_EQUAL_HEX16(0, fb[40 * RES + 15]);
}

// The 32-bit run fill: odd and even ends, one pixel, and clamping at the screen edge.
void test_fill_run_writes_exactly_its_span() {
  for (int a = 0; a < 4; a++)
    for (int b = a; b < a + 6; b++) {
      std::vector<uint16_t> row(RES, 0);
      fillRun(row.data(), a + 100, b + 100, 0xABCD);
      for (int x = 0; x < RES; x++) TEST_ASSERT_EQUAL_HEX16(x >= a + 100 && x <= b + 100 ? 0xABCD : 0, row[x]);
    }
  std::vector<uint16_t> row(RES, 0);
  fillRun(row.data(), -5, 3, 1); fillRun(row.data(), 236, 300, 2);
  TEST_ASSERT_EQUAL_HEX16(1, row[0]); TEST_ASSERT_EQUAL_HEX16(1, row[3]); TEST_ASSERT_EQUAL_HEX16(0, row[4]);
  TEST_ASSERT_EQUAL_HEX16(0, row[235]); TEST_ASSERT_EQUAL_HEX16(2, row[236]); TEST_ASSERT_EQUAL_HEX16(2, row[239]);
}

void test_render_at_rest() {
  std::vector<uint16_t> fb(RES * RES, 0x1234);
  State s; s.face = 1; s.rolled = true;
  render(fb.data(), s);
  TEST_ASSERT_EQUAL_HEX16(BG, fb[0]);
  TEST_ASSERT_EQUAL_HEX16(ONE, fb[CY * RES + CX]);              // the lone 1 is red
  TEST_ASSERT_EQUAL_HEX16(FELT, fb[(CY + 108) * RES + CX]);     // felt below the die and its shadow
  TEST_ASSERT_EQUAL_HEX16(BODY, fb[(CY - 40) * RES + CX]);
  s.face = 2; render(fb.data(), s);
  TEST_ASSERT_EQUAL_HEX16(BODY, fb[CY * RES + CX]);             // no centre pip on a 2
  TEST_ASSERT_EQUAL_HEX16(PIP, fb[(CY + 34) * RES + CX + 34]);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_roll_lands_on_the_result_square_to_the_screen);
  RUN_TEST(test_result_shows_before_the_die_settles);
  RUN_TEST(test_the_tumble_changes_face_at_every_quarter_turn_but_the_last);
  RUN_TEST(test_roll_is_a_function_of_time_not_frames);
  RUN_TEST(test_a_stalled_frame_cannot_skip_the_tumble);
  RUN_TEST(test_a_roll_mid_roll_still_lands_square);
  RUN_TEST(test_next_face_is_any_other_face_never_the_same);
  RUN_TEST(test_lift_is_zero_at_rest_and_bounded);
  RUN_TEST(test_fill_blends_edge_pixels_by_coverage);
  RUN_TEST(test_fill_run_writes_exactly_its_span);
  RUN_TEST(test_render_at_rest);
  return UNITY_END();
}
