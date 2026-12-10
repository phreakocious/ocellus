#include <initializer_list>
#include <unity.h>
#include "../../eye_temper.h"

// Plays hits against an EyeTemper the way loop()/renderEye do: a hit at its own time, then state()
// that same frame, and state() every 33 ms (one frame) in between. Records when each state first
// showed. Times are offsets from t0, so the same script runs across the millis() wrap.
struct Hit { uint32_t t; HitKind k; };
struct Trace { int32_t firstScared = -1, firstAnnoyed = -1, firstNoneAfter = -1; TemperState last = TEMPER_NONE; };

static EyeTemper T;
// A change computed for time X shows on the first frame at or after X: within one 33 ms frame.
#define AT(x, actual) TEST_ASSERT_INT_WITHIN(16, (x) + 16, (actual))

static Trace play(uint32_t t0, const Hit* hits, int n, uint32_t until, Temperament temp = TEMPER_NORMAL,
                  bool fresh = true) {
  if (fresh) T.reset(temp);
  Trace tr; int i = 0; bool seen = false;
  for (uint32_t t = 0; t <= until; ) {
    uint32_t nextTick = t;
    while (i < n && hits[i].t <= t) { T.hit(hits[i].k, t0 + hits[i].t); i++; }
    TemperState s = T.state(t0 + t);
    if (s == TEMPER_SCARED && tr.firstScared < 0) tr.firstScared = (int32_t)t;
    if (s == TEMPER_ANNOYED && tr.firstAnnoyed < 0) tr.firstAnnoyed = (int32_t)t;
    if (s != TEMPER_NONE) seen = true;
    if (seen && s == TEMPER_NONE && tr.firstNoneAfter < 0) tr.firstNoneAfter = (int32_t)t;
    tr.last = s;
    nextTick = t + 33;
    if (i < n && hits[i].t < nextTick) nextTick = hits[i].t;   // land exactly on the next hit
    t = nextTick;
  }
  return tr;
}

static const Hit kThreeShakes[] = {{0, HIT_SHAKE}, {1000, HIT_SHAKE}, {2000, HIT_SHAKE}};
static const Hit kTwoShakes[] = {{0, HIT_SHAKE}, {1000, HIT_SHAKE}};
// The two knocks logged on 2026-12-08 (01:37Z), tap times on boards A and C: one knock, 2-5 taps.
static const Hit kKnockA[] = {{0, HIT_TAP}, {500, HIT_TAP}, {760, HIT_TAP}, {1090, HIT_TAP}, {2340, HIT_TAP}};
static const Hit kKnockC[] = {{0, HIT_TAP}, {1560, HIT_TAP}, {3120, HIT_TAP}, {3290, HIT_TAP}, {3620, HIT_TAP}};

void test_three_shakes_scare_normal() {
  Trace tr = play(0, kThreeShakes, 3, 5000);
  TEST_ASSERT_EQUAL_INT(2000, tr.firstScared);
}

void test_two_shakes_do_not_scare_normal() {
  TEST_ASSERT_EQUAL_INT(-1, play(0, kTwoShakes, 2, 30000).firstScared);
}

void test_two_shakes_scare_timid() {
  TEST_ASSERT_EQUAL_INT(1000, play(0, kTwoShakes, 2, 5000, TEMPER_TIMID).firstScared);
}

void test_scared_ends_8s_after_last_hit() {
  Trace tr = play(0, kThreeShakes, 3, 12000);
  AT(2000 + 8000, tr.firstNoneAfter);
}

void test_taps_keep_it_scared() {   // while scared, any jostle keeps it scared
  static const Hit h[] = {{0, HIT_SHAKE}, {1000, HIT_SHAKE}, {2000, HIT_SHAKE}, {6000, HIT_TAP}, {12000, HIT_TAP}};
  Trace tr = play(0, h, 5, 25000);
  AT(12000 + 8000, tr.firstNoneAfter);
  TEST_ASSERT_EQUAL_INT(-1, tr.firstAnnoyed);
}

void test_jumpy_after_scared() {   // for 30 s after a fright, one shake fewer scares it again
  static const Hit again[] = {{0, HIT_SHAKE}, {1000, HIT_SHAKE}, {2000, HIT_SHAKE}, {20000, HIT_SHAKE}, {21000, HIT_SHAKE}};
  Trace tr = play(0, again, 5, 25000);
  TEST_ASSERT_EQUAL_INT(2000, tr.firstScared);
  AT(10000, tr.firstNoneAfter);
  TEST_ASSERT_EQUAL_INT(TEMPER_SCARED, tr.last);   // re-scared at 21000 by two shakes
  static const Hit late[] = {{0, HIT_SHAKE}, {1000, HIT_SHAKE}, {2000, HIT_SHAKE}, {41000, HIT_SHAKE}, {42000, HIT_SHAKE}};
  TEST_ASSERT_EQUAL_INT(TEMPER_NONE, play(0, late, 5, 45000).last);   // 30 s after the end: two is not enough
}

void test_knock_A_is_one_jostle() {   // the knock counts once: two later single pokes make three
  Hit h[7]; for (int i = 0; i < 5; i++) h[i] = kKnockA[i];
  h[5] = {10000, HIT_TAP}; h[6] = {15000, HIT_TAP};
  Trace tr = play(0, h, 7, 20000);
  AT(15000 + 2000, tr.firstAnnoyed);
  TEST_ASSERT_EQUAL_INT(-1, play(0, kKnockA, 5, 60000).firstAnnoyed);
}

void test_knock_C_is_one_jostle() {
  Hit h[7]; for (int i = 0; i < 5; i++) h[i] = kKnockC[i];
  h[5] = {10000, HIT_TAP}; h[6] = {15000, HIT_TAP};
  Trace tr = play(0, h, 7, 20000);
  AT(15000 + 2000, tr.firstAnnoyed);
}

void test_two_knocks_2min_apart_annoy_nobody() {
  Hit h[10]; for (int i = 0; i < 5; i++) { h[i] = kKnockA[i]; h[5 + i] = {kKnockA[i].t + 120000, HIT_TAP}; }
  static const Temperament temps[] = {TEMPER_NORMAL, TEMPER_TIMID, TEMPER_BOLD};
  for (Temperament tp : temps) TEST_ASSERT_EQUAL_INT(-1, play(0, h, 10, 130000, tp).firstAnnoyed);
}

void test_three_pokes_2500ms_apart_annoy() {   // each burst counts when it closes, 2 s after its last tap
  static const Hit h[] = {{0, HIT_TAP}, {2500, HIT_TAP}, {5000, HIT_TAP}};
  AT(7000, play(0, h, 3, 10000).firstAnnoyed);
}

void test_hammering_15s_annoys() {   // one long burst still counts once per started 5 s, while it goes on
  Hit h[16]; for (int i = 0; i < 16; i++) h[i] = {(uint32_t)i * 1000, HIT_TAP};
  TEST_ASSERT_EQUAL_INT(15000, play(0, h, 16, 16000).firstAnnoyed);
}

void test_shake_owns_the_open_burst() {   // a shake's first impacts arrive as taps; they are the shake's
  static const Hit h[] = {{0, HIT_TAP}, {300, HIT_TAP}, {600, HIT_TAP}, {900, HIT_SHAKE}, {10000, HIT_TAP}, {15000, HIT_TAP}};
  TEST_ASSERT_EQUAL_INT(-1, play(0, h, 6, 20000).firstAnnoyed);   // only two pokes ever counted
  static const Hit s[] = {{0, HIT_TAP}, {300, HIT_TAP}, {600, HIT_TAP}, {900, HIT_SHAKE}, {1900, HIT_SHAKE}, {2900, HIT_SHAKE}};
  Trace tr = play(0, s, 6, 6000);
  TEST_ASSERT_EQUAL_INT(2900, tr.firstScared);
  TEST_ASSERT_EQUAL_INT(-1, tr.firstAnnoyed);
}

void test_tap_inside_2s_after_shake_is_dropped() {
  static const Hit dropped[] = {{0, HIT_SHAKE}, {1900, HIT_TAP}, {4500, HIT_TAP}, {7000, HIT_TAP}};
  TEST_ASSERT_EQUAL_INT(-1, play(0, dropped, 4, 12000).firstAnnoyed);   // 1900 was the shake's: two pokes
  static const Hit kept[] = {{0, HIT_SHAKE}, {2500, HIT_TAP}, {5000, HIT_TAP}, {7500, HIT_TAP}};
  AT(9500, play(0, kept, 4, 12000).firstAnnoyed);
}

void test_scared_beats_annoyed() {
  static const Hit h[] = {{0, HIT_TAP}, {2500, HIT_TAP}, {5000, HIT_TAP},
                          {8000, HIT_SHAKE}, {9000, HIT_SHAKE}, {10000, HIT_SHAKE}};
  Trace tr = play(0, h, 6, 30000);
  AT(7000, tr.firstAnnoyed);
  TEST_ASSERT_EQUAL_INT(10000, tr.firstScared);
  AT(10000 + 8000, tr.firstNoneAfter);
  TEST_ASSERT_FALSE(T.takeExitRoll());   // a fright ends annoyance without the "fine, whatever" roll
}

void test_annoyed_ends_with_one_exit_roll() {
  static const Hit h[] = {{0, HIT_TAP}, {2500, HIT_TAP}, {5000, HIT_TAP}};
  Trace tr = play(0, h, 3, 21900);
  TEST_ASSERT_EQUAL_INT(TEMPER_ANNOYED, tr.last);
  TEST_ASSERT_FALSE(T.takeExitRoll());
  tr = play(0, h, 3, 23000);
  AT(7000 + 15000, tr.firstNoneAfter);
  TEST_ASSERT_TRUE(T.takeExitRoll());
  TEST_ASSERT_FALSE(T.takeExitRoll());
  AT(7000 + 20000, play(0, h, 3, 30000, TEMPER_BOLD).firstNoneAfter);
}

void test_window_expiry() {   // a jostle counts for 20 s from its burst's start
  static const Hit h[] = {{0, HIT_TAP}, {10000, HIT_TAP}, {21000, HIT_TAP}};
  TEST_ASSERT_EQUAL_INT(-1, play(0, h, 3, 30000).firstAnnoyed);
  // Stamped at its close (2000), the first poke would still count at 21500, when the third closes.
  static const Hit s[] = {{0, HIT_TAP}, {10000, HIT_TAP}, {19500, HIT_TAP}};
  TEST_ASSERT_EQUAL_INT(-1, play(0, s, 3, 30000).firstAnnoyed);
}

void test_poke_keeps_it_annoyed() {   // annoyed at 7000; a poke at 15000 closes at 17000 and holds it 15 s more
  static const Hit h[] = {{0, HIT_TAP}, {2500, HIT_TAP}, {5000, HIT_TAP}, {15000, HIT_TAP}};
  Trace tr = play(0, h, 4, 35000);
  AT(7000, tr.firstAnnoyed);
  AT(17000 + 15000, tr.firstNoneAfter);
}

void test_reset_clears_everything() {
  static const Hit h[] = {{0, HIT_SHAKE}, {1000, HIT_SHAKE}, {2000, HIT_SHAKE}, {2500, HIT_TAP}};
  TEST_ASSERT_EQUAL_INT(TEMPER_SCARED, play(0, h, 4, 3000).last);
  T.reset(TEMPER_NORMAL);
  TEST_ASSERT_EQUAL_INT(TEMPER_NONE, T.state(3033));
  TEST_ASSERT_FALSE(T.takeExitRoll());
  Trace tr = play(5000, kTwoShakes, 2, 20000, TEMPER_NORMAL, false);   // no jumpy carry-over: two do not scare
  TEST_ASSERT_EQUAL_INT(-1, tr.firstScared);
  TEST_ASSERT_EQUAL_INT(-1, tr.firstAnnoyed);   // and the open burst was dropped
}

void test_millis_wrap() {
  const uint32_t t0 = 0xFFFFF000u;   // the wrap falls 4.1 s in
  Trace tr = play(t0, kThreeShakes, 3, 12000);
  TEST_ASSERT_EQUAL_INT(2000, tr.firstScared);
  AT(10000, tr.firstNoneAfter);
  static const Hit h[] = {{0, HIT_TAP}, {2500, HIT_TAP}, {5000, HIT_TAP}};
  tr = play(t0, h, 3, 25000);
  AT(7000, tr.firstAnnoyed);
  AT(22000, tr.firstNoneAfter);
}

void setUp() {}
void tearDown() {}

void test_soothe_ends_a_fright_and_forgives_it() {   // petting: no jumpiness left, so 2 shakes do not re-scare
  T.reset(TEMPER_NORMAL);
  for (uint32_t t : {0u, 400u, 800u}) T.hit(HIT_SHAKE, t);
  TEST_ASSERT_EQUAL(TEMPER_SCARED, T.state(900));
  TEST_ASSERT_EQUAL(TEMPER_NONE, T.state(9000));        // the fright ran out: jumpy for 30 s
  T.hit(HIT_SHAKE, 10000); T.hit(HIT_SHAKE, 10400);     // jumpy: two shakes scare it again
  TEST_ASSERT_EQUAL(TEMPER_SCARED, T.state(10500));
  T.soothe();
  TEST_ASSERT_EQUAL(TEMPER_NONE, T.state(10600));
  T.hit(HIT_SHAKE, 12000); T.hit(HIT_SHAKE, 12400);     // soothed: no longer jumpy, two shakes do not scare
  TEST_ASSERT_EQUAL(TEMPER_NONE, T.state(12500));
}
void test_soothe_ends_annoyance_without_the_eye_roll() {
  T.reset(TEMPER_NORMAL);
  for (uint32_t t : {0u, 2500u, 5000u}) T.hit(HIT_TAP, t);
  TEST_ASSERT_EQUAL(TEMPER_ANNOYED, T.state(7100));
  T.soothe();
  TEST_ASSERT_EQUAL(TEMPER_NONE, T.state(7200));
  TEST_ASSERT_FALSE(T.takeExitRoll());
}
void test_soothe_forgives_the_pokes_of_the_annoyed_spell() {   // pokes while annoyed stay in the memory
  T.reset(TEMPER_NORMAL);
  for (uint32_t t : {0u, 2500u, 5000u}) T.hit(HIT_TAP, t);
  TEST_ASSERT_EQUAL(TEMPER_ANNOYED, T.state(7100));
  T.hit(HIT_TAP, 7300); T.state(9400);                  // two more pokes while annoyed, both counted
  T.hit(HIT_TAP, 9800); T.state(11900);
  T.soothe();
  T.hit(HIT_TAP, 13000);                                // one poke after: counts from zero, does not annoy
  TEST_ASSERT_EQUAL(TEMPER_NONE, T.state(15200));
}
void test_soothe_drops_a_poke_still_open() {           // a poke just before the petting is forgiven too
  T.reset(TEMPER_NORMAL);
  for (uint32_t t : {0u, 2500u, 5000u}) T.hit(HIT_TAP, t);
  TEST_ASSERT_EQUAL(TEMPER_ANNOYED, T.state(7100));
  T.hit(HIT_TAP, 7300);                                 // its burst is still open...
  T.soothe();                                           // ...when the petting starts
  T.hit(HIT_TAP, 12000); T.state(14100);
  T.hit(HIT_TAP, 14500);
  TEST_ASSERT_EQUAL(TEMPER_NONE, T.state(16600));       // two pokes, not three
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_three_shakes_scare_normal);
  RUN_TEST(test_two_shakes_do_not_scare_normal);
  RUN_TEST(test_two_shakes_scare_timid);
  RUN_TEST(test_scared_ends_8s_after_last_hit);
  RUN_TEST(test_taps_keep_it_scared);
  RUN_TEST(test_jumpy_after_scared);
  RUN_TEST(test_knock_A_is_one_jostle);
  RUN_TEST(test_knock_C_is_one_jostle);
  RUN_TEST(test_two_knocks_2min_apart_annoy_nobody);
  RUN_TEST(test_three_pokes_2500ms_apart_annoy);
  RUN_TEST(test_hammering_15s_annoys);
  RUN_TEST(test_shake_owns_the_open_burst);
  RUN_TEST(test_tap_inside_2s_after_shake_is_dropped);
  RUN_TEST(test_scared_beats_annoyed);
  RUN_TEST(test_annoyed_ends_with_one_exit_roll);
  RUN_TEST(test_window_expiry);
  RUN_TEST(test_poke_keeps_it_annoyed);
  RUN_TEST(test_reset_clears_everything);
  RUN_TEST(test_soothe_ends_a_fright_and_forgives_it);
  RUN_TEST(test_soothe_ends_annoyance_without_the_eye_roll);
  RUN_TEST(test_soothe_forgives_the_pokes_of_the_annoyed_spell);
  RUN_TEST(test_soothe_drops_a_poke_still_open);
  RUN_TEST(test_millis_wrap);
  return UNITY_END();
}
