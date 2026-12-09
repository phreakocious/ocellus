#include <stdio.h>
#include <unity.h>
#include "../../eye_lid.h"

// The v1.1 lid math, copied verbatim from drawEyelids as the oracle: ARCH must stay pixel-identical.
static int oracleTop(int cy, int CR, int ayT, int dx) {
  bool flatT = ayT >= cy - 1;
  int kT = 0, rT = 0;
  if (!flatT) { kT = (CR * CR + cy * cy - ayT * ayT) / (2 * (cy - ayT)); rT = kT - ayT; }
  return flatT ? cy : kT - (int)isqrt32((uint32_t)(rT * rT - dx * dx));
}
static int oracleBottom(int cy, int CR, int ayB, int dx) {
  bool flatB = ayB <= cy + 1;
  int kB = 0, rB = 0;
  if (!flatB) { kB = (CR * CR + cy * cy - ayB * ayB) / (2 * (cy - ayB)); rB = ayB - kB; }
  return flatB ? cy : kB + (int)isqrt32((uint32_t)(rB * rB - dx * dx));
}

void test_arch_matches_the_v11_formula() {
  static const int cys[] = {100, 120, 140};
  static const int crs[] = {56, 61, 71, 76, 81, 86};
  long checked = 0;
  for (int cy : cys) for (int CR : crs) {
    for (int ay = cy - CR; ay <= cy; ay++) {
      LidEdge e = lidTop(cy, CR, ay, LID_ARCH);
      for (int dx = -(CR - 1); dx <= CR - 1; dx++) {
        if (lidY(e, dx, cy, true) != oracleTop(cy, CR, ay, dx)) {
          char msg[96]; snprintf(msg, sizeof msg, "top cy %d CR %d ay %d dx %d", cy, CR, ay, dx);
          TEST_FAIL_MESSAGE(msg);
        }
        checked++;
      }
    }
    for (int ay = cy; ay <= cy + CR; ay++) {
      LidEdge e = lidBottom(cy, CR, ay, LID_ARCH);
      for (int dx = -(CR - 1); dx <= CR - 1; dx++) {
        if (lidY(e, dx, cy, false) != oracleBottom(cy, CR, ay, dx)) {
          char msg[96]; snprintf(msg, sizeof msg, "bottom cy %d CR %d ay %d dx %d", cy, CR, ay, dx);
          TEST_FAIL_MESSAGE(msg);
        }
        checked++;
      }
    }
  }
  TEST_ASSERT_TRUE(checked > 100000);
}

void test_isqrt32_exact() {   // floor(sqrt(v))
  TEST_ASSERT_EQUAL_UINT32(0, isqrt32(0));
  TEST_ASSERT_EQUAL_UINT32(1, isqrt32(1));
  TEST_ASSERT_EQUAL_UINT32(1, isqrt32(2));
  TEST_ASSERT_EQUAL_UINT32(1, isqrt32(3));
  TEST_ASSERT_EQUAL_UINT32(2, isqrt32(4));
  TEST_ASSERT_EQUAL_UINT32(3, isqrt32(15));
  TEST_ASSERT_EQUAL_UINT32(4, isqrt32(16));
  TEST_ASSERT_EQUAL_UINT32(4, isqrt32(17));
  TEST_ASSERT_EQUAL_UINT32(255, isqrt32(65535));
  TEST_ASSERT_EQUAL_UINT32(256, isqrt32(65536));
  TEST_ASSERT_EQUAL_UINT32(65535, isqrt32(0xFFFFFFFFu));
}

void test_flat_top_is_level() {   // the "-_-" half-lid: a straight edge at the apex height
  const int cy = 120, CR = 71;
  for (int ay = cy - CR + 1; ay <= cy - 2; ay++) {
    LidEdge e = lidTop(cy, CR, ay, LID_FLAT);
    for (int dx = -(CR - 1); dx <= CR - 1; dx++) TEST_ASSERT_EQUAL_INT(ay, lidY(e, dx, cy, true));
  }
  TEST_ASSERT_EQUAL_INT(cy, lidY(lidTop(cy, CR, cy, LID_FLAT), 30, cy, true));   // a blink still seals at the equator
}

void test_smile_passes_through_corners_and_apex() {   // the lower lid pushed up past the middle: the "^" eye
  const int cy = 120, CR = 71;
  static const int apexes[] = {90, 100, 110};
  for (int ay : apexes) {
    LidEdge e = lidBottom(cy, CR, ay, LID_SMILE);
    TEST_ASSERT_EQUAL_INT(ay, lidY(e, 0, cy, false));
    TEST_ASSERT_INT_WITHIN(2, cy, lidY(e, CR - 1, cy, false));
    TEST_ASSERT_INT_WITHIN(2, cy, lidY(e, -(CR - 1), cy, false));
    for (int dx = 1; dx <= CR - 1; dx++) TEST_ASSERT_TRUE(lidY(e, dx, cy, false) >= lidY(e, dx - 1, cy, false));
  }
}

void test_smile_apex_is_above_equator() {   // b past 100 puts the apex above cy at the real lid radius
  const int cy = 120, LR = 75, CR = LR - 4;
  for (int b = 110; b <= 140; b++) {
    int ayB = cy + LR - LR * b / 100;
    TEST_ASSERT_TRUE(ayB < cy - 1);
    TEST_ASSERT_TRUE(lidY(lidBottom(cy, CR, ayB, LID_SMILE), 0, cy, false) < cy);
  }
}

void test_smile_at_or_below_equator_is_arch() {   // a smile only differs once its apex is above the equator
  const int cy = 120, CR = 71;
  for (int ay = cy - 1; ay <= cy + CR; ay++)
    for (int dx = -(CR - 1); dx <= CR - 1; dx++)
      TEST_ASSERT_EQUAL_INT(lidY(lidBottom(cy, CR, ay, LID_ARCH), dx, cy, false),
                            lidY(lidBottom(cy, CR, ay, LID_SMILE), dx, cy, false));
}

void test_bottom_clamp() {   // only a round eye's smile may pass 100; the Box eye's slabs would close
  TEST_ASSERT_EQUAL_INT(125, lidBottomPctClamp(125, LID_SMILE, false));
  TEST_ASSERT_EQUAL_INT(100, lidBottomPctClamp(125, LID_SMILE, true));
  TEST_ASSERT_EQUAL_INT(100, lidBottomPctClamp(125, LID_ARCH, false));
  TEST_ASSERT_EQUAL_INT(140, lidBottomPctClamp(150, LID_SMILE, false));
  TEST_ASSERT_EQUAL_INT(0, lidBottomPctClamp(-3, LID_SMILE, false));
  TEST_ASSERT_EQUAL_INT(0, lidBottomPctClamp(-3, LID_ARCH, true));
  TEST_ASSERT_EQUAL_INT(37, lidBottomPctClamp(37, LID_ARCH, false));
}

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_arch_matches_the_v11_formula);
  RUN_TEST(test_isqrt32_exact);
  RUN_TEST(test_flat_top_is_level);
  RUN_TEST(test_smile_passes_through_corners_and_apex);
  RUN_TEST(test_smile_apex_is_above_equator);
  RUN_TEST(test_smile_at_or_below_equator_is_arch);
  RUN_TEST(test_bottom_clamp);
  return UNITY_END();
}
