#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>
#include <unity.h>
#include "../../maze.h"

using namespace maze;

static int cells() { int n = 0; for (int r = 0; r < RINGS; r++) n += SECT[r]; return n; }

// Every cell reachable from the outer ring through open walls.
static int reachable(const Maze& m) {
  bool seen[RINGS][MAX_SECT] = {};
  std::vector<std::pair<int, int>> q{{RINGS - 1, 0}};
  seen[RINGS - 1][0] = true;
  for (size_t i = 0; i < q.size(); i++) {
    int r = q[i].first, s = q[i].second, n = SECT[r];
    auto go = [&](int rr, int ss) { if (!seen[rr][ss]) { seen[rr][ss] = true; q.push_back({rr, ss}); } };
    if (!m.radial[r][(s + 1) % n]) go(r, (s + 1) % n);
    if (!m.radial[r][s]) go(r, (s + n - 1) % n);
    if (r > 0 && !m.arc[r][s]) go(r - 1, s * SECT[r - 1] / n);
    if (r < RINGS - 1) { int k = SECT[r + 1] / n; for (int c = s * k; c < s * k + k; c++) if (!m.arc[r + 1][c]) go(r + 1, c); }
  }
  return (int)q.size();
}
static int openings(const Maze& m) {
  int n = 0;
  for (int r = 0; r < RINGS; r++) for (int s = 0; s < SECT[r]; s++) { n += !m.radial[r][s]; if (r > 0) n += !m.arc[r][s]; }
  return n;
}

// A perfect maze: one path between any two cells, so cells - 1 openings and all of it connected.
void test_every_maze_is_perfect_with_one_way_into_the_goal() {
  for (uint32_t seed = 1; seed < 200; seed++) {
    Maze m; generate(m, seed * 2654435761u);
    TEST_ASSERT_EQUAL_INT(cells(), reachable(m));
    TEST_ASSERT_EQUAL_INT(cells() - 1, openings(m));
    int goal = 0; for (int s = 0; s < SECT[0]; s++) goal += !m.arc[0][s];
    TEST_ASSERT_EQUAL_INT(1, goal);
  }
}

void test_the_seed_decides_the_maze() {
  Maze a, b, c; generate(a, 42); generate(b, 42); generate(c, 43);
  TEST_ASSERT_EQUAL_MEMORY(&a, &b, sizeof a);
  TEST_ASSERT_TRUE(memcmp(&a, &c, sizeof a) != 0);
}

void test_wall_test_reads_rim_goal_and_walls() {
  Maze m; generate(m, 7);
  TEST_ASSERT_TRUE(wallAt(m, R_OUT, 0));              // the rim, all the way round
  TEST_ASSERT_TRUE(wallAt(m, 0, -R_OUT));
  TEST_ASSERT_FALSE(wallAt(m, 0, 0));                 // the goal
  TEST_ASSERT_FALSE(wallAt(m, R_OUT + 5, 0));         // outside
  for (int r = 0; r < RINGS; r++)                     // each radial wall, at its angle, mid-ring
    for (int s = 0; s < SECT[r]; s++) {
      float th = s * TURN / SECT[r] + 0.0005f, rad = R0 + (r + 0.5f) * RING_W;
      TEST_ASSERT_EQUAL(m.radial[r][s], wallAt(m, rad * cosf(th), rad * sinf(th)));
    }
  for (int r = 0; r < RINGS; r++)                     // each inner arc, mid-cell
    for (int s = 0; s < SECT[r]; s++) {
      float th = (s + 0.5f) * TURN / SECT[r], rad = R0 + r * RING_W;
      TEST_ASSERT_EQUAL(m.arc[r][s], wallAt(m, rad * cosf(th), rad * sinf(th)));
    }
}

// Two minutes of hard, changing tilt: the marble's centre never enters a wall and never leaves the maze.
void test_the_marble_never_passes_through_a_wall() {
  Maze m; generate(m, 99);
  Ball b; place(b, 3);
  uint32_t x = 12345;
  float gx = 0, gy = 0;
  for (int f = 0; f < 31 * 120; f++) {
    if (f % 20 == 0) { gx = (int)(xs32(x) % 2001 - 1000) / 1000.0f; gy = (int)(xs32(x) % 2001 - 1000) / 1000.0f; }
    step(m, b, gx, gy, 1.0f / 31);
    TEST_ASSERT_FALSE(wallAt(m, b.x, b.y));
    TEST_ASSERT_TRUE(b.x * b.x + b.y * b.y < R_OUT * R_OUT);
    if (solved(b)) break;
  }
}

// Tilted toward the rim, the marble comes to rest against it rather than sinking in.
void test_the_marble_rests_against_a_wall() {
  Maze m; generate(m, 5);
  Ball b; place(b, 0);
  for (int f = 0; f < 31 * 3; f++) step(m, b, 0, 0, 1.0f / 31);       // level: stays put
  float r0 = sqrtf(b.x * b.x + b.y * b.y);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, R_OUT - RING_W * 0.5f, r0);
  float ux = b.x / r0, uy = b.y / r0;
  for (int f = 0; f < 31 * 3; f++) step(m, b, ux, uy, 1.0f / 31);     // a full g toward the rim
  float lo = 1e9f, hi = -1e9f;
  for (int f = 0; f < 31; f++) {                                       // then a second at rest
    step(m, b, ux, uy, 1.0f / 31);
    float r = sqrtf(b.x * b.x + b.y * b.y); lo = std::min(lo, r); hi = std::max(hi, r);
  }
  TEST_ASSERT_TRUE(lo > R_OUT - WALL - BALL_R - 1.0f && hi < R_OUT - WALL - BALL_R + 0.5f);   // against the rim
  TEST_ASSERT_TRUE(hi - lo < 0.3f);                                    // still: no visible buzz
}

static Maze openMaze() { Maze m; memset(&m, 0, sizeof m); return m; }   // the rim only, no inner walls

void test_a_stalled_frame_moves_the_marble_a_little() {
  Maze m = openMaze();
  Ball b; b.x = 0; b.y = -60;
  step(m, b, 0, 1, 5.0f);                             // counts as 0.1 s: about 3.5 px of fall
  TEST_ASSERT_TRUE(b.y + 60 < 4.0f);
}

void test_the_marble_has_a_top_speed() {             // what keeps each substep under a wall's thickness
  Maze m = openMaze();
  Ball b; b.x = -100; b.y = 0;
  float top = 0;
  for (int f = 0; f < 20; f++) { step(m, b, 1, 0, 1.0f / 31); top = std::max(top, sqrtf(b.vx * b.vx + b.vy * b.vy)); }
  TEST_ASSERT_TRUE(top <= MAX_V + 0.01f);
  TEST_ASSERT_TRUE(top > MAX_V * 0.9f);
}

void test_solved_only_inside_the_goal() {
  Ball b; b.x = R0 - BALL_R - 0.5f; b.y = 0;
  TEST_ASSERT_TRUE(solved(b));
  b.x = R0; TEST_ASSERT_FALSE(solved(b));
}

void test_the_eye_looks_at_the_marble() {
  std::vector<uint16_t> fb(RES * RES, 0x1234);
  Ball b; b.x = 80; b.y = 0;                          // to the right
  drawEye(fb.data(), b);
  TEST_ASSERT_EQUAL_HEX16(PUPIL, fb[CY * RES + CX + 7]);
  TEST_ASSERT_EQUAL_HEX16(IRIS, fb[CY * RES + CX - 7]);
  b.x = -80; drawEye(fb.data(), b);
  TEST_ASSERT_EQUAL_HEX16(PUPIL, fb[CY * RES + CX - 7]);
}

void test_fast_atan2_matches_the_library() {
  float worst = 0;
  for (int i = 0; i < 3600; i++) {
    float a = i * TURN / 3600 - TURN / 2, r = 3 + (i % 113);
    float x = r * cosf(a), y = r * sinf(a), d = fabsf(fastAtan2(y, x) - atan2f(y, x));
    if (d > TURN / 2) d = TURN - d;                   // the same angle across the +-pi seam
    worst = std::max(worst, d);
  }
  TEST_ASSERT_TRUE(worst < 2.5e-4f);                  // measured 2.03e-4
  TEST_ASSERT_TRUE(worst < WALL / R_OUT / 40);        // far inside a wall's angular half-width at the rim
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_every_maze_is_perfect_with_one_way_into_the_goal);
  RUN_TEST(test_the_seed_decides_the_maze);
  RUN_TEST(test_wall_test_reads_rim_goal_and_walls);
  RUN_TEST(test_the_marble_never_passes_through_a_wall);
  RUN_TEST(test_the_marble_rests_against_a_wall);
  RUN_TEST(test_a_stalled_frame_moves_the_marble_a_little);
  RUN_TEST(test_the_marble_has_a_top_speed);
  RUN_TEST(test_solved_only_inside_the_goal);
  RUN_TEST(test_the_eye_looks_at_the_marble);
  RUN_TEST(test_fast_atan2_matches_the_library);
  return UNITY_END();
}
