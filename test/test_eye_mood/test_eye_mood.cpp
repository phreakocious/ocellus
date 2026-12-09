#include <unity.h>
#include "../../eye_mood.h"

// v1.1's pickEyeMood (minus its low-battery line), copied verbatim: an ungated hash must keep it.
static EyeMood oracleV11(uint32_t h, uint8_t theme) {
  switch (theme) {
    case 1: case 10: case 12: return (h & 1) ? MOOD_CURIOUS : MOOD_SKEPTICAL;
    case 3: case 7:           return (h & 3) ? MOOD_CALM : MOOD_DROWSY;
    case 8:                   return (h & 1) ? MOOD_SKEPTICAL : MOOD_CALM;
    default: {
      int r = h % 100;
      if (r < 42) return MOOD_CALM;
      if (r < 68) return MOOD_CURIOUS;
      if (r < 86) return MOOD_SKEPTICAL;
      return MOOD_DROWSY;
    }
  }
}

static uint32_t xs = 2463534242u;
static uint32_t nextHash() { xs ^= xs << 13; xs ^= xs >> 17; xs ^= xs << 5; return xs; }
static bool gated(uint32_t h) { return ((h >> 8) % 100) < 34; }

void test_ungated_hashes_keep_the_v11_pick() {
  for (uint8_t theme = 0; theme < 13; theme++)
    for (int i = 0; i < 200000; i++) {
      uint32_t h = nextHash();
      if (!gated(h)) TEST_ASSERT_EQUAL_INT(oracleV11(h, theme), pickPersonality(h, theme));
    }
}

void test_gate_share_is_about_a_third() {
  for (uint8_t theme = 0; theme < 13; theme++) {
    int news = 0, n = 200000;
    for (int i = 0; i < n; i++) {
      EyeMood m = pickPersonality(nextHash(), theme);
      news += m == MOOD_SUSPICIOUS || m == MOOD_CHEERFUL || m == MOOD_SHY || m == MOOD_DREAMY;
    }
    double share = (double)news / n;
    TEST_ASSERT_TRUE(share > 0.32 && share < 0.36);
  }
}

void test_gated_theme_rules() {
  bool seen[MOOD_COUNT] = {};
  for (uint8_t theme = 0; theme < 13; theme++)
    for (int i = 0; i < 50000; i++) {
      uint32_t h = nextHash();
      if (!gated(h)) continue;
      EyeMood m = pickPersonality(h, theme);
      if (theme == 1 || theme == 10 || theme == 12 || theme == 8) TEST_ASSERT_EQUAL_INT(MOOD_SUSPICIOUS, m);
      else if (theme == 3 || theme == 7)                          TEST_ASSERT_EQUAL_INT(MOOD_DREAMY, m);
      else {
        TEST_ASSERT_TRUE(m == MOOD_SUSPICIOUS || m == MOOD_CHEERFUL || m == MOOD_SHY || m == MOOD_DREAMY);
        seen[m] = true;
      }
    }
  TEST_ASSERT_TRUE(seen[MOOD_SUSPICIOUS] && seen[MOOD_CHEERFUL] && seen[MOOD_SHY] && seen[MOOD_DREAMY]);
}

void test_temperament() {
  TEST_ASSERT_EQUAL_INT(TEMPER_TIMID, temperamentOf(MOOD_SHY));
  TEST_ASSERT_EQUAL_INT(TEMPER_TIMID, temperamentOf(MOOD_DROWSY));
  TEST_ASSERT_EQUAL_INT(TEMPER_TIMID, temperamentOf(MOOD_DREAMY));
  TEST_ASSERT_EQUAL_INT(TEMPER_BOLD, temperamentOf(MOOD_SKEPTICAL));
  TEST_ASSERT_EQUAL_INT(TEMPER_BOLD, temperamentOf(MOOD_SUSPICIOUS));
  TEST_ASSERT_EQUAL_INT(TEMPER_NORMAL, temperamentOf(MOOD_CALM));
  TEST_ASSERT_EQUAL_INT(TEMPER_NORMAL, temperamentOf(MOOD_CURIOUS));
  TEST_ASSERT_EQUAL_INT(TEMPER_NORMAL, temperamentOf(MOOD_CHEERFUL));
}

void test_resolve_mood() {   // a reactive mood overrides any base, low-battery DROWSY included, and hands it back
  TEST_ASSERT_EQUAL_INT(MOOD_DROWSY, resolveMood(MOOD_DROWSY, TEMPER_NONE));
  TEST_ASSERT_EQUAL_INT(MOOD_SHY, resolveMood(MOOD_SHY, TEMPER_NONE));
  TEST_ASSERT_EQUAL_INT(MOOD_SCARED, resolveMood(MOOD_DROWSY, TEMPER_SCARED));
  TEST_ASSERT_EQUAL_INT(MOOD_ANNOYED, resolveMood(MOOD_CHEERFUL, TEMPER_ANNOYED));
}

void test_mood_names_round_trip() {
  for (int m = 0; m < MOOD_COUNT; m++) TEST_ASSERT_EQUAL_INT(m, moodFromName(moodName((EyeMood)m)));
  TEST_ASSERT_EQUAL_INT(-1, moodFromName("bogus"));
  TEST_ASSERT_EQUAL_INT(MOOD_SHY, moodFromName("{\"cmd\":\"eyemood\",\"m\":\"shy\"}"));   // the bench line itself
}

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_ungated_hashes_keep_the_v11_pick);
  RUN_TEST(test_gate_share_is_about_a_third);
  RUN_TEST(test_gated_theme_rules);
  RUN_TEST(test_temperament);
  RUN_TEST(test_resolve_mood);
  RUN_TEST(test_mood_names_round_trip);
  return UNITY_END();
}
