#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>
#include <unity.h>
#include "../../maze.h"

using namespace maze;

static int cells(const Maze& m) { int n = 0; for (int r = 0; r < m.lay.rings; r++) n += m.lay.sect[r]; return n; }

// Steps from each cell to the goal, by the test's own BFS (the code's is distances()); -1: unreachable.
static std::vector<std::vector<int>> stepsHome(const Maze& m) {
  const int R = m.lay.rings; const int* S = m.lay.sect;
  std::vector<std::vector<int>> d(R, std::vector<int>(MAX_SECT, -1));
  std::vector<std::pair<int, int>> q;
  for (int s = 0; s < S[0]; s++) if (!m.arc[0][s]) { d[0][s] = 0; q.push_back({0, s}); }
  for (size_t i = 0; i < q.size(); i++) {
    int r = q[i].first, s = q[i].second, n = S[r];
    auto go = [&](int rr, int ss) { if (d[rr][ss] < 0) { d[rr][ss] = d[r][s] + 1; q.push_back({rr, ss}); } };
    if (!m.radial[r][(s + 1) % n]) go(r, (s + 1) % n);
    if (!m.radial[r][s]) go(r, (s + n - 1) % n);
    if (r > 0 && !m.arc[r][s]) go(r - 1, s * S[r - 1] / n);
    if (r < R - 1) { int k = S[r + 1] / n; for (int c = s * k; c < s * k + k; c++) if (!m.arc[r + 1][c]) go(r + 1, c); }
  }
  return d;
}
static int reachable(const Maze& m) {
  auto d = stepsHome(m); int n = 0;
  for (int r = 0; r < m.lay.rings; r++) for (int s = 0; s < m.lay.sect[r]; s++) n += d[r][s] >= 0;
  return n;
}
static int openings(const Maze& m) {
  int n = 0;
  for (int r = 0; r < m.lay.rings; r++) for (int s = 0; s < m.lay.sect[r]; s++) { n += !m.radial[r][s]; if (r > 0) n += !m.arc[r][s]; }
  return n;
}

// A perfect maze at every size: one path between any two cells, so cells - 1 openings and all of it
// connected to the goal.
void test_every_maze_is_perfect_with_one_way_into_the_goal() {
  for (int L = 0; L < LEVELS; L++)
    for (uint32_t seed = 1; seed < 200; seed++) {
      Maze m; generate(m, seed * 2654435761u, LAYOUTS[L]);
      TEST_ASSERT_EQUAL_INT(cells(m), reachable(m));
      TEST_ASSERT_EQUAL_INT(cells(m) - 1, openings(m));
      int goal = 0; for (int s = 0; s < m.lay.sect[0]; s++) goal += !m.arc[0][s];
      TEST_ASSERT_EQUAL_INT(1, goal);
    }
}

void test_the_seed_decides_the_maze() {
  for (int L = 0; L < LEVELS; L++) {
    Maze a, b, c; generate(a, 42, LAYOUTS[L]); generate(b, 42, LAYOUTS[L]); generate(c, 43, LAYOUTS[L]);
    TEST_ASSERT_EQUAL_MEMORY(&a, &b, sizeof a);
    TEST_ASSERT_TRUE(memcmp(&a, &c, sizeof a) != 0);
  }
}

// Every gap the marble must pass leaves it >= 3 px: between two arcs, and through an arc's gap, whose
// narrowest point is the cell's inner arc less the radial walls at its ends. Each ring has the same or
// twice the cells of the ring inside it, which generate() and wallAt() assume.
void test_every_gap_fits_the_marble() {
  for (int L = 0; L < LEVELS; L++) {
    const Layout& a = LAYOUTS[L];
    TEST_ASSERT_TRUE(a.rings >= 1 && a.rings <= MAX_RINGS);
    float ringW = (R_OUT - R0) / a.rings, ball = 2 * a.ballR;
    TEST_ASSERT_TRUE(ringW - 2 * WALL - ball >= 3.0f);
    for (int r = 0; r < a.rings; r++) {
      TEST_ASSERT_TRUE(a.sect[r] <= MAX_SECT);
      if (r) TEST_ASSERT_TRUE(a.sect[r] == a.sect[r - 1] || a.sect[r] == 2 * a.sect[r - 1]);
      TEST_ASSERT_TRUE(TURN * (R0 + r * ringW) / a.sect[r] - 2 * WALL - ball >= 3.0f);
    }
  }
}

// A new game starts in the outer cell with the longest way home: on average 1.8x a random outer cell's.
void test_the_marble_starts_farthest_from_the_goal() {
  for (int L = 0; L < LEVELS; L++)
    for (uint32_t seed = 1; seed < 100; seed++) {
      Maze m; generate(m, seed * 2654435761u, LAYOUTS[L]);
      auto d = stepsHome(m); const int R = m.lay.rings - 1;
      int most = 0; for (int s = 0; s < m.lay.sect[R]; s++) most = std::max(most, d[R][s]);
      TEST_ASSERT_EQUAL_INT(most, d[R][farthestStart(m)]);
      int16_t dd[MAX_RINGS][MAX_SECT]; distances(m, dd);
      for (int r = 0; r <= R; r++) for (int s = 0; s < m.lay.sect[r]; s++) TEST_ASSERT_EQUAL_INT(d[r][s], dd[r][s]);
    }
}

void test_the_maze_grows_every_three_solves_to_the_last_size() {
  TEST_ASSERT_EQUAL_INT(0, levelFor(0));
  TEST_ASSERT_EQUAL_INT(0, levelFor(2));
  TEST_ASSERT_EQUAL_INT(1, levelFor(3));
  TEST_ASSERT_EQUAL_INT(1, levelFor(5));
  TEST_ASSERT_EQUAL_INT(2, levelFor(6));
  TEST_ASSERT_EQUAL_INT(LEVELS - 1, levelFor(1000));
  TEST_ASSERT_EQUAL_INT(LEVELS - 1, levelFor(0xFFFFFFFFu));
}

void test_wall_test_reads_rim_goal_and_walls() {
  for (int L = 0; L < LEVELS; L++) {
    Maze m; generate(m, 7, LAYOUTS[L]);
    TEST_ASSERT_TRUE(wallAt(m, R_OUT, 0));            // the rim, all the way round
    TEST_ASSERT_TRUE(wallAt(m, 0, -R_OUT));
    TEST_ASSERT_FALSE(wallAt(m, 0, 0));               // the goal
    TEST_ASSERT_FALSE(wallAt(m, R_OUT + 5, 0));       // outside
    const int* S = m.lay.sect;
    for (int r = 0; r < m.lay.rings; r++)             // each radial wall, at its angle, mid-ring
      for (int s = 0; s < S[r]; s++) {
        float th = s * TURN / S[r] + 0.0005f, rad = R0 + (r + 0.5f) * m.ringW;
        TEST_ASSERT_EQUAL(m.radial[r][s], wallAt(m, rad * cosf(th), rad * sinf(th)));
      }
    for (int r = 0; r < m.lay.rings; r++)             // each inner arc, mid-cell
      for (int s = 0; s < S[r]; s++) {
        float th = (s + 0.5f) * TURN / S[r], rad = R0 + r * m.ringW;
        TEST_ASSERT_EQUAL(m.arc[r][s], wallAt(m, rad * cosf(th), rad * sinf(th)));
      }
  }
}

// Two minutes of hard, changing tilt at each size: the marble's centre never enters a wall and never
// leaves the maze.
void test_the_marble_never_passes_through_a_wall() {
  for (int L = 0; L < LEVELS; L++) {
    Maze m; generate(m, 99, LAYOUTS[L]);
    Ball b; place(m, b, 3);
    uint32_t x = 12345;
    float gx = 0, gy = 0;
    for (int f = 0; f < 31 * 120; f++) {
      if (f % 20 == 0) { gx = (int)(xs32(x) % 2001 - 1000) / 1000.0f; gy = (int)(xs32(x) % 2001 - 1000) / 1000.0f; }
      step(m, b, gx, gy, 1.0f / 31);
      TEST_ASSERT_FALSE(wallAt(m, b.x, b.y));
      TEST_ASSERT_TRUE(b.x * b.x + b.y * b.y < R_OUT * R_OUT);
      if (solved(m, b)) break;
    }
  }
}

// Steer the marble home the way a player would (the GIF preview's BFS steering, docs/ideas/motion.cpp in
// the notes store): toward the next gap on the way to the goal, at most 0.45 g. Seconds taken, or -1.
static float steerHome(const Maze& m, float limitS) {
  Ball b; place(m, b, farthestStart(m));
  int16_t d[MAX_RINGS][MAX_SECT]; distances(m, d);
  auto ang = [&](int r, float s) { return s * TURN / m.lay.sect[r]; };
  auto centre = [&](int r, int s, float& x, float& y) {
    float rad = R0 + (r + 0.5f) * m.ringW, th = ang(r, s + 0.5f); x = rad * cosf(th); y = rad * sinf(th);
  };
  const float DT = 1.0f / 31;
  for (int f = 0; f < (int)(limitS * 31); f++) {
    float rad = sqrtf(b.x * b.x + b.y * b.y), th = atan2f(b.y, b.x); if (th < 0) th += TURN;
    int cr = std::min(std::max((int)((rad - R0) / m.ringW), 0), m.lay.rings - 1);
    int cs = std::min((int)(th / TURN * m.lay.sect[cr]), m.lay.sect[cr] - 1);
    int nr = -1, ns = cs;                             // the neighbour one step nearer home; -1: the goal
    if (d[cr][cs] > 0) eachOpen(m, cr, cs, [&](int rr, int ss) { if (d[rr][ss] == d[cr][cs] - 1) { nr = rr; ns = ss; } });
    float tx = 0, ty = 0;
    if (nr == cr) {                                   // through a radial gap: reach its middle, then cross
      int bnd = (ns == (cs + 1) % m.lay.sect[cr]) ? ns : cs;
      float gr = R0 + (cr + 0.5f) * m.ringW, gt = ang(cr, (float)bnd), gx = gr * cosf(gt), gy = gr * sinf(gt);
      if ((b.x - gx) * (b.x - gx) + (b.y - gy) * (b.y - gy) < 9) centre(nr, ns, tx, ty); else { tx = gx; ty = gy; }
    } else if (nr >= 0) {                             // through an arc gap: slide round to its angle, then cross
      int ir = nr < cr ? cr : nr, is = nr < cr ? cs : ns;
      float ar = R0 + ir * m.ringW, at = ang(ir, is + 0.5f), ox = ar * cosf(at), oy = ar * sinf(at);
      if (fabsf(atan2f(b.y, b.x) - atan2f(oy, ox)) < 0.06f || fabsf(rad - ar) < 3) centre(nr, ns, tx, ty);
      else { tx = rad / ar * ox; ty = rad / ar * oy; }
    }
    float gx = 0.012f * (tx - b.x) - 0.004f * b.vx, gy = 0.012f * (ty - b.y) - 0.004f * b.vy;
    float gm = sqrtf(gx * gx + gy * gy); if (gm > 0.45f) { gx *= 0.45f / gm; gy *= 0.45f / gm; }
    step(m, b, gx, gy, DT);
    if (solved(m, b)) return f * DT;
  }
  return -1;
}

// The marble fits every gap on the way home at every size. The steering got through all 200 of 200
// seeds per size in a sweep (worst 84 s), and through none with a marble too big for the gaps.
void test_a_steered_marble_solves_every_size() {
  for (int L = 0; L < LEVELS; L++)
    for (uint32_t seed = 1; seed <= 20; seed++) {
      Maze m; generate(m, seed * 2654435761u, LAYOUTS[L]);
      TEST_ASSERT_TRUE(steerHome(m, 150) >= 0);
    }
}

// Tilted toward the rim, the marble comes to rest against it rather than sinking in, at every size.
void test_the_marble_rests_against_a_wall() {
  for (int L = 0; L < LEVELS; L++) {
    Maze m; generate(m, 5, LAYOUTS[L]);
    Ball b; place(m, b, 0);
    const float BALL_R = m.lay.ballR;
    for (int f = 0; f < 31 * 3; f++) step(m, b, 0, 0, 1.0f / 31);     // level: stays put
    float r0 = sqrtf(b.x * b.x + b.y * b.y);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, R_OUT - m.ringW * 0.5f, r0);
    float ux = b.x / r0, uy = b.y / r0;
    for (int f = 0; f < 31 * 3; f++) step(m, b, ux, uy, 1.0f / 31);   // a full g toward the rim
    float lo = 1e9f, hi = -1e9f;
    for (int f = 0; f < 31; f++) {                                     // then a second at rest
      step(m, b, ux, uy, 1.0f / 31);
      float r = sqrtf(b.x * b.x + b.y * b.y); lo = std::min(lo, r); hi = std::max(hi, r);
    }
    TEST_ASSERT_TRUE(lo > R_OUT - WALL - BALL_R - 0.5f && hi < R_OUT - WALL - BALL_R + 0.5f);   // against the rim
    TEST_ASSERT_TRUE(hi - lo < 0.3f);                                  // still: no visible buzz
  }
}

static Maze openMaze() {                            // the rim only, no inner walls
  Maze m; generate(m, 1); memset(m.arc, 0, sizeof m.arc); memset(m.radial, 0, sizeof m.radial); return m;
}

void test_a_stalled_frame_moves_the_marble_a_little() {
  Maze m = openMaze();
  Ball b; b.x = 0; b.y = -60;
  step(m, b, 0, 1, 5.0f);                             // counts as 0.1 s: under ACCEL * 0.1^2 / 2 of fall
  TEST_ASSERT_TRUE(b.y + 60 < ACCEL * 0.01f * 0.5f);
}

void test_the_marble_has_a_top_speed() {
  TEST_ASSERT_TRUE(MAX_V / SUBSTEP_HZ < 1.0f);         // under a px per substep: a wall is 2.6 px thick             // what keeps each substep under a wall's thickness
  Maze m = openMaze();
  Ball b; b.x = -100; b.y = 0;
  float top = 0;
  for (int f = 0; f < 20; f++) { step(m, b, 1, 0, 1.0f / 31); top = std::max(top, sqrtf(b.vx * b.vx + b.vy * b.vy)); }
  TEST_ASSERT_TRUE(top <= MAX_V + 0.01f);
  TEST_ASSERT_TRUE(top > MAX_V * 0.9f);
}

void test_solved_only_inside_the_goal() {
  for (int L = 0; L < LEVELS; L++) {
    Maze m; generate(m, 1, LAYOUTS[L]);
    Ball b; b.x = R0 - LAYOUTS[L].ballR - 0.5f; b.y = 0;
    TEST_ASSERT_TRUE(solved(m, b));
    b.x = R0 - LAYOUTS[L].ballR + 0.5f; TEST_ASSERT_FALSE(solved(m, b));
  }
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
  RUN_TEST(test_every_gap_fits_the_marble);
  RUN_TEST(test_the_marble_starts_farthest_from_the_goal);
  RUN_TEST(test_the_maze_grows_every_three_solves_to_the_last_size);
  RUN_TEST(test_wall_test_reads_rim_goal_and_walls);
  RUN_TEST(test_the_marble_never_passes_through_a_wall);
  RUN_TEST(test_a_steered_marble_solves_every_size);
  RUN_TEST(test_the_marble_rests_against_a_wall);
  RUN_TEST(test_a_stalled_frame_moves_the_marble_a_little);
  RUN_TEST(test_the_marble_has_a_top_speed);
  RUN_TEST(test_solved_only_inside_the_goal);
  RUN_TEST(test_the_eye_looks_at_the_marble);
  RUN_TEST(test_fast_atan2_matches_the_library);
  return UNITY_END();
}
