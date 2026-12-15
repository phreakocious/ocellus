// Maze (id 59): a round labyrinth. Tilt the unit to roll a marble from the rim to the centre, where a
// small eye watches it come. Each maze is carved fresh by a randomized depth-first search over rings of
// cells. One wall test serves both the drawing and the collisions. Arduino-free like level.h: main.cpp
// passes screen gravity, a seed and the framebuffer; the native suite passes numbers.
// The maze grows as the player solves them: LAYOUTS lists the sizes, levelFor() picks one.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "vga_font.h"

namespace maze {

constexpr int RES = 240, CX = 120, CY = 120;
constexpr int MAX_RINGS = 7, MAX_SECT = 24;
constexpr float R0 = 18.0f, R_OUT = 114.0f;
constexpr float WALL = 1.3f;                        // half a wall's thickness
constexpr float ACCEL = 875.0f;                     // px/s^2 per g of tilt (700 felt a touch slow on F)
constexpr float DRAG = 1.5f;                        // 1/s: rolling friction
constexpr float SUBSTEP_HZ = 300.0f;
constexpr float MAX_V = 275.0f;                     // px/s: under one px per substep, so no wall is skipped
constexpr float TURN = 6.28318531f;

// A maze size: rings between the goal and the rim, cells per ring (inner to outer, each the same as or
// twice the ring inside it), and the marble's radius. Every gap leaves the marble >= 3 px of slack
// (test_every_gap_fits_the_marble); an 8th ring leaves 1.4 px even with the r4 marble.
struct Layout { int rings; int sect[MAX_RINGS]; float ballR; };
constexpr Layout LAYOUTS[] = {
  {5, {6, 12, 12, 24, 24}, 5.0f},                   // each cell ~19 px across
  {6, {6, 12, 12, 24, 24, 24}, 5.0f},
  {7, {6, 12, 12, 24, 24, 24, 24}, 4.0f},           // a 7th ring fits only the smaller marble
};
constexpr int LEVELS = sizeof LAYOUTS / sizeof LAYOUTS[0];
constexpr uint32_t SOLVES_PER_LEVEL = 3;
inline int levelFor(uint32_t solves) { return (int)std::min<uint32_t>(solves / SOLVES_PER_LEVEL, LEVELS - 1); }

// arc[r][s]: the wall on the inner arc of cell (r, s); for ring 0 that arc fences the goal.
// radial[r][s]: the wall at angle s/sect[r] of a turn, between cells s-1 and s of ring r.
struct Maze {
  Layout lay; float ringW, invRingW;                // invRingW: wallAt runs once a pixel, and the S3 has no divide
  bool arc[MAX_RINGS][MAX_SECT]; bool radial[MAX_RINGS][MAX_SECT];
};

inline uint32_t xs32(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }

// Call go(r, s) for each cell joined to cell (r, s) by an open wall.
template <class F> inline void eachOpen(const Maze& m, int r, int s, F go) {
  const int n = m.lay.sect[r];
  if (!m.radial[r][(s + 1) % n]) go(r, (s + 1) % n);
  if (!m.radial[r][s]) go(r, (s + n - 1) % n);
  if (r > 0 && !m.arc[r][s]) go(r - 1, s * m.lay.sect[r - 1] / n);
  if (r < m.lay.rings - 1) { int k = m.lay.sect[r + 1] / n; for (int c = s * k; c < s * k + k; c++) if (!m.arc[r + 1][c]) go(r + 1, c); }
}

// Carve a maze: every cell joined to every other by exactly one path, and one gap into the goal.
inline void generate(Maze& m, uint32_t seed, const Layout& lay = LAYOUTS[0]) {
  memset(&m, 0, sizeof m);                          // the rows past lay.rings too: the seed alone decides the struct
  m.lay = lay; m.ringW = (R_OUT - R0) / lay.rings; m.invRingW = 1.0f / m.ringW;
  const int RINGS = lay.rings; const int* SECT = lay.sect;
  for (int r = 0; r < RINGS; r++) for (int s = 0; s < MAX_SECT; s++) m.arc[r][s] = m.radial[r][s] = true;
  uint32_t x = seed ? seed : 1;
  bool seen[MAX_RINGS][MAX_SECT] = {};
  int stack[MAX_RINGS * MAX_SECT][2], top = 0;
  int sr = RINGS - 1, ss = (int)(xs32(x) % SECT[RINGS - 1]);
  seen[sr][ss] = true; stack[top][0] = sr; stack[top][1] = ss; top++;
  while (top) {
    int r = stack[top - 1][0], s = stack[top - 1][1], n = SECT[r];
    int cand[5][2], nc = 0;                         // unvisited neighbours: along the ring, inward, outward
    auto add = [&](int rr, int ss2) { if (!seen[rr][ss2]) { cand[nc][0] = rr; cand[nc][1] = ss2; nc++; } };
    add(r, (s + 1) % n); add(r, (s + n - 1) % n);
    if (r > 0) add(r - 1, s * SECT[r - 1] / n);
    if (r < RINGS - 1) { int k = SECT[r + 1] / n; for (int i = 0; i < k; i++) add(r + 1, s * k + i); }
    if (!nc) { top--; continue; }
    int pick = (int)(xs32(x) % nc), rr = cand[pick][0], s2 = cand[pick][1];
    if (rr == r) m.radial[r][(s2 == (s + 1) % n) ? s2 : s] = false;   // the boundary between the two sectors
    else if (rr < r) m.arc[r][s] = false;           // inward: this cell's inner arc
    else m.arc[rr][s2] = false;                     // outward: the child's inner arc
    seen[rr][s2] = true; stack[top][0] = rr; stack[top][1] = s2; top++;
  }
  m.arc[0][xs32(x) % SECT[0]] = false;              // the way into the goal
}

// Steps from each cell to the goal through open walls (a BFS from the goal's gap).
inline void distances(const Maze& m, int16_t d[MAX_RINGS][MAX_SECT]) {
  for (int r = 0; r < MAX_RINGS; r++) for (int s = 0; s < MAX_SECT; s++) d[r][s] = -1;
  int q[MAX_RINGS * MAX_SECT][2], head = 0, tail = 0;
  for (int s = 0; s < m.lay.sect[0]; s++) if (!m.arc[0][s]) { d[0][s] = 0; q[tail][0] = 0; q[tail][1] = s; tail++; }
  while (head < tail) {
    int r = q[head][0], s = q[head][1]; head++;
    eachOpen(m, r, s, [&](int rr, int ss) {
      if (d[rr][ss] < 0) { d[rr][ss] = (int16_t)(d[r][s] + 1); q[tail][0] = rr; q[tail][1] = ss; tail++; }
    });
  }
}

// The outer-ring cell with the longest way to the goal: where a new game's marble starts.
inline int farthestStart(const Maze& m) {
  int16_t d[MAX_RINGS][MAX_SECT]; distances(m, d);
  const int R = m.lay.rings - 1; int best = 0;
  for (int s = 1; s < m.lay.sect[R]; s++) if (d[R][s] > d[R][best]) best = s;
  return best;
}

// atan2 to within 2.1e-4 rad (measured; worst at 45 degrees) by a polynomial: newlib's atan2f made the
// full-maze draw (one call a pixel) a 145 ms frame on the S3. That error is 0.02 px at the rim, where a
// wall's half-width is 0.0114 rad, so it cannot move a wall.
inline float fastAtan2(float y, float x) {
  float ax = fabsf(x), ay = fabsf(y), mx = std::max(ax, ay), mn = std::min(ax, ay);
  if (mx == 0.0f) return 0.0f;
  float a = mn / mx, s = a * a;
  float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
  if (ay > ax) r = 1.57079637f - r;
  if (x < 0) r = 3.14159274f - r;
  return y < 0 ? -r : r;
}

// Is the point (px from the centre) inside a wall? The rim is a wall all the way round.
inline bool wallAt(const Maze& m, float dx, float dy) {
  // No float divides (the S3 has no divide instruction) and no lroundf: this runs once a pixel per full draw.
  constexpr float INV_TURN = 1.0f / TURN;
  const int RINGS = m.lay.rings; const int* SECT = m.lay.sect;
  float r2 = dx * dx + dy * dy;
  if (r2 > (R_OUT + WALL) * (R_OUT + WALL) || r2 < (R0 - WALL) * (R0 - WALL)) return false;
  if (r2 >= (R_OUT - WALL) * (R_OUT - WALL)) return true;
  float r = sqrtf(r2), u = (r - R0) * m.invRingW;   // rings out from the goal
  float th = fastAtan2(dy, dx); if (th < 0) th += TURN;
  float turn = th * INV_TURN;                        // 0..1 of a turn
  int b = (int)(u + 0.5f);                           // nearest ring boundary: an arc wall? (u > -0.5 here)
  if (b < RINGS && fabsf(r - (R0 + b * m.ringW)) <= WALL) {
    int s = std::min((int)(turn * SECT[b]), SECT[b] - 1);
    if (m.arc[b][s]) return true;
  }
  int k = std::min(std::max((int)u, 0), RINGS - 1);
  float f = turn * SECT[k];
  int j = (int)(f + 0.5f);                           // nearest radial boundary (f >= 0)
  return fabsf(f - j) * (TURN * r) <= WALL * SECT[k] && m.radial[k][j % SECT[k]];
}

struct Ball { float x = 0, y = 0, vx = 0, vy = 0; };

// Put the marble at rest in the middle of cell s of the outer ring.
inline void place(const Maze& m, Ball& b, int s) {
  const int n = m.lay.sect[m.lay.rings - 1];
  float th = (s % n + 0.5f) * TURN / n, rad = R_OUT - m.ringW * 0.5f;
  b.x = rad * cosf(th); b.y = rad * sinf(th); b.vx = b.vy = 0;
}

inline bool solved(const Maze& m, const Ball& b) {
  float g = R0 - m.lay.ballR; return b.x * b.x + b.y * b.y < g * g;
}

// Push the marble out of any wall its edge touches, and take the velocity into the wall out of it:
// a real impact bounces back 30%, a resting contact (under BOUNCE_V) none, or gravity and the push-out
// would keep it buzzing against the wall.
constexpr float BOUNCE_V = 40.0f;
inline void collide(const Maze& m, Ball& b) {
  const float br = m.lay.ballR;
  for (int it = 0; it < 6; it++) {
    float nx = 0, ny = 0;
    for (int i = 0; i < 16; i++) {
      float a = i * (TURN / 16), cx = cosf(a), cy = sinf(a);
      if (wallAt(m, b.x + cx * br, b.y + cy * br)) { nx -= cx; ny -= cy; }
    }
    float len = sqrtf(nx * nx + ny * ny);
    if (len < 1e-3f) return;
    nx /= len; ny /= len;
    b.x += nx * 0.1f; b.y += ny * 0.1f;          // small steps: a bigger push leaves a gap to fall across
    float into = b.vx * nx + b.vy * ny;
    if (into < 0) { float k = into < -BOUNCE_V ? 1.3f : 1.0f; b.vx -= k * into * nx; b.vy -= k * into * ny; }
  }
}

// One frame of rolling, in substeps of at most 1/SUBSTEP_HZ. gx, gy: screen gravity in g.
inline void step(const Maze& m, Ball& b, float gx, float gy, float dt) {
  if (!(dt > 0.0f)) return;
  dt = std::min(dt, 0.1f);
  int n = (int)(dt * SUBSTEP_HZ) + 1; float h = dt / n;
  for (int i = 0; i < n; i++) {
    b.vx += (gx * ACCEL - DRAG * b.vx) * h; b.vy += (gy * ACCEL - DRAG * b.vy) * h;
    float v = sqrtf(b.vx * b.vx + b.vy * b.vy);
    if (v > MAX_V) { b.vx *= MAX_V / v; b.vy *= MAX_V / v; }
    b.x += b.vx * h; b.y += b.vy * h;
    collide(m, b);
  }
}

constexpr uint16_t rgb(int r, int g, int b) { return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }
inline uint16_t mix(uint16_t a, uint16_t b, int t) {
  int r = ((a >> 11) * (256 - t) + (b >> 11) * t) >> 8;
  int g = (((a >> 5) & 63) * (256 - t) + ((b >> 5) & 63) * t) >> 8;
  int bl = ((a & 31) * (256 - t) + (b & 31) * t) >> 8;
  return (uint16_t)((r << 11) | (g << 5) | bl);
}
constexpr uint16_t BG = 0, FLOOR = rgb(10, 16, 30), WALLC = rgb(70, 190, 215), STEEL = rgb(200, 208, 222);
constexpr uint16_t SHINE = rgb(255, 255, 255), SHADE = rgb(96, 104, 124), IRIS = rgb(120, 230, 210), PUPIL = 0, INK = rgb(230, 230, 240);

// The maze's own pixel at (x, y): rim, floor, wall, or black outside. The goal disc is the eye's.
inline uint16_t mazePixel(const Maze& m, int x, int y) {
  float dx = x + 0.5f - CX, dy = y + 0.5f - CY, r2 = dx * dx + dy * dy;
  if (r2 > (R_OUT + WALL) * (R_OUT + WALL)) return BG;
  return wallAt(m, dx, dy) ? WALLC : FLOOR;
}

// The whole maze, once per game or after anything else drew over the frame.
inline void drawMaze(uint16_t* fb, const Maze& m) {
  for (int y = 0; y < RES; y++) for (int x = 0; x < RES; x++) fb[y * RES + x] = mazePixel(m, x, y);
}

// Repaint the maze under a box (where the marble was).
inline void restore(uint16_t* fb, const Maze& m, int x0, int y0, int x1, int y1) {
  for (int y = std::max(y0, 0); y <= std::min(y1, RES - 1); y++)
    for (int x = std::max(x0, 0); x <= std::min(x1, RES - 1); x++) fb[y * RES + x] = mazePixel(m, x, y);
}

inline void drawBall(uint16_t* fb, const Maze& m, const Ball& b) {
  const float BALL_R = m.lay.ballR;
  float cx = CX + b.x, cy = CY + b.y;
  for (int y = (int)(cy - BALL_R - 1); y <= (int)(cy + BALL_R + 1); y++)
    for (int x = (int)(cx - BALL_R - 1); x <= (int)(cx + BALL_R + 1); x++) {
      if ((unsigned)x >= (unsigned)RES || (unsigned)y >= (unsigned)RES) continue;
      float ex = x + 0.5f - cx, ey = y + 0.5f - cy, d2 = ex * ex + ey * ey;
      if (d2 > (BALL_R + 0.5f) * (BALL_R + 0.5f)) continue;
      float hx = ex + 1.8f, hy = ey + 1.8f;         // lit from the top left
      uint16_t c = hx * hx + hy * hy < 2.5f ? SHINE : mix(STEEL, SHADE, (int)std::min(255.0f, (ex + ey + BALL_R * 1.4f) * 18.0f));
      uint16_t* p = fb + y * RES + x;
      *p = d2 <= (BALL_R - 0.5f) * (BALL_R - 0.5f) ? c : mix(*p, c, (int)((BALL_R + 0.5f - sqrtf(d2)) * 256.0f));
    }
}

// The goal: an eye in the centre whose pupil follows the marble.
inline void drawEye(uint16_t* fb, const Ball& b) {
  float d = sqrtf(b.x * b.x + b.y * b.y), px = d > 0 ? b.x / d * 5.0f : 0, py = d > 0 ? b.y / d * 5.0f : 0;
  const float rIris = R0 - WALL - 3.0f, rPupil = 5.0f;
  for (int y = CY - (int)R0; y <= CY + (int)R0; y++)
    for (int x = CX - (int)R0; x <= CX + (int)R0; x++) {
      float ex = x + 0.5f - CX, ey = y + 0.5f - CY, e2 = ex * ex + ey * ey;
      if (e2 >= (R0 - WALL) * (R0 - WALL)) continue;
      float qx = ex - px, qy = ey - py;
      fb[y * RES + x] = qx * qx + qy * qy < rPupil * rPupil ? PUPIL : e2 < rIris * rIris ? IRIS : FLOOR;
    }
}

inline void label(uint16_t* fb, int cy, const char* s) {   // 1x, centred, on a dark band
  int w = (int)strlen(s) * VGA_FONT_W, x0 = CX - w / 2;
  for (int y = cy - 2; y < cy + VGA_FONT_H + 2; y++)
    for (int x = x0 - 4; x < x0 + w + 4; x++) if ((unsigned)x < (unsigned)RES && (unsigned)y < (unsigned)RES) fb[y * RES + x] = BG;
  for (int i = 0; s[i]; i++) {
    uint8_t ch = (uint8_t)s[i];
    if (ch < VGA_FONT_FIRST) continue;
    const uint8_t* g = VGA_FONT[ch - VGA_FONT_FIRST];
    for (int r = 0; r < VGA_FONT_H; r++) for (int c = 0; c < VGA_FONT_W; c++)
      if (g[r] & (0x80 >> c)) fb[(cy + r) * RES + x0 + i * VGA_FONT_W + c] = INK;
  }
}

}  // namespace maze
