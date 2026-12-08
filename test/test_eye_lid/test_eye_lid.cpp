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

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_arch_matches_the_v11_formula);
  RUN_TEST(test_isqrt32_exact);
  return UNITY_END();
}
