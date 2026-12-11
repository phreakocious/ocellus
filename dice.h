// Dice (id 57): shake the unit, or tap the panel, and a d6 tumbles on the felt and lands. The face
// comes from the caller's random number (esp_random on the device), never from the motion. The roll
// is a function of wall-clock time since it began, so it looks the same at any frame rate.
// Arduino-free like level.h: the native suite and the host stills run the same code.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include "vga_font.h"

namespace dice {

constexpr int RES = 240, CX = 120, CY = 120;
// Two pixels per 32-bit store. may_alias: the device builds at -Os, which turns on strict aliasing,
// and these stores land in a uint16_t framebuffer that the same frame reads back pixel by pixel.
typedef uint32_t __attribute__((__may_alias__)) u32alias;
constexpr int FELT_R = 118;
constexpr float HALF = 66.0f;                 // half the die's side; a corner reaches 66*sqrt(2) = 93 px
constexpr float CORNER = 16.0f;               // corner radius
constexpr float RIM = 5.0f;                   // the darker bevel band inside the outline
constexpr float ROLL_S = 1.4f;                // a roll's length, wall clock
constexpr int MIN_TURNS = 6, MAX_TURNS = 10;  // quarter turns per roll
constexpr float PIP_R = 10.5f, ONE_R = 16.0f, PIP_D = 34.0f;   // pip radius, the lone 1's radius, pip spacing
constexpr float QUARTER = 1.5707963f;

struct State {
  uint8_t face = 5, result = 5;
  uint8_t turns = 0, passed = 0;    // quarter turns this roll, and how many are behind it
  float a0 = 0, a1 = 0, angle = 0;  // start, end and current rotation (rad); a1 is a whole quarter turn
  float t = ROLL_S;                 // seconds into the roll; >= ROLL_S is at rest
  uint32_t seq = 1;                 // the tumble's face sequence (xorshift)
  bool rolled = false;              // the hint shows until the first roll
};

inline bool rolling(const State& s) { return s.t < ROLL_S; }
inline float easeOut(float u) { float v = 1.0f - u; return 1.0f - v * v * v; }
// The die's hop above the felt, 0..~0.2: three bounces that die away.
inline float lift(const State& s) {
  if (!rolling(s)) return 0.0f;
  float u = s.t / ROLL_S;
  return 0.2f * fabsf(sinf(3.0f * 3.14159265f * u)) * (1.0f - u) * (1.0f - u);
}

// A face other than `cur`, uniformly from the five others.
inline uint8_t nextFace(State& s, uint8_t cur) {
  uint32_t x = s.seq; x ^= x << 13; x ^= x >> 17; x ^= x << 5; s.seq = x ? x : 1;
  uint8_t f = (uint8_t)(1 + x % 5);
  return f >= cur ? (uint8_t)(f + 1) : f;
}

// Start a roll: r1 picks the face, r2 the length and direction of the tumble. Works mid-roll too.
inline void roll(State& s, uint32_t r1, uint32_t r2) {
  s.result = (uint8_t)(1 + r1 % 6);
  s.turns = (uint8_t)(MIN_TURNS + r2 % (MAX_TURNS - MIN_TURNS + 1));
  float dir = (r2 >> 8) & 1 ? 1.0f : -1.0f;
  s.a0 = s.angle;
  s.a1 = roundf(s.angle / QUARTER) * QUARTER + dir * s.turns * QUARTER;   // ends square to the screen
  s.seq = r2 | 1;
  s.passed = 0;
  s.t = 0;
  s.rolled = true;
}

// Advance the roll. The face changes at each quarter turn; it shows the result one quarter turn
// before the end, so the die settles on it rather than changing face at rest.
inline void step(State& s, float dt) {
  if (!rolling(s) || !(dt > 0.0f)) return;
  s.t += std::min(dt, 0.1f);
  float u = std::min(s.t / ROLL_S, 1.0f), total = s.a1 - s.a0;
  s.angle = s.a0 + total * easeOut(u);
  int k = (int)(fabsf(total) / QUARTER + 0.001f);                  // quarter turns this roll
  int crossed = (int)(fabsf(s.angle - s.a0) / QUARTER + 0.001f);
  while (s.passed < crossed && s.passed < k) {
    s.passed++;
    s.face = s.passed >= k - 1 ? s.result : nextFace(s, s.face);
  }
  if (u >= 1.0f) { s.angle = s.a1; s.face = s.result; }
}

constexpr uint16_t rgb(int r, int g, int b) { return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }
inline uint16_t mix(uint16_t a, uint16_t b, int t) {   // t 0..256: a -> b
  int r = ((a >> 11) * (256 - t) + (b >> 11) * t) >> 8;
  int g = (((a >> 5) & 63) * (256 - t) + ((b >> 5) & 63) * t) >> 8;
  int bl = ((a & 31) * (256 - t) + (b & 31) * t) >> 8;
  return (uint16_t)((r << 11) | (g << 5) | bl);
}
constexpr uint16_t BG = 0, FELT = rgb(10, 58, 34), SHADOW = rgb(4, 26, 14);
constexpr uint16_t BODY = rgb(238, 232, 216), BEVEL = rgb(176, 166, 146), PIP = rgb(28, 26, 34), ONE = rgb(200, 24, 36);
constexpr uint16_t INK = rgb(150, 200, 160);

// The die's outline: a rounded square of half-side h and corner radius r, rotated by a, at (cx, cy).
constexpr int ARC_PTS = 5, OUT_PTS = 4 * ARC_PTS;
inline void outline(float cx, float cy, float h, float r, float a, float* xs, float* ys) {
  const float ca = cosf(a), sa = sinf(a), c = h - r;
  for (int q = 0, n = 0; q < 4; q++)
    for (int i = 0; i < ARC_PTS; i++, n++) {
      float t = (q + (float)i / (ARC_PTS - 1)) * QUARTER;       // q = 0: bottom-right corner, then clockwise
      float px = (q == 0 || q == 3 ? c : -c) + r * cosf(t), py = (q < 2 ? c : -c) + r * sinf(t);
      xs[n] = cx + px * ca - py * sa;
      ys[n] = cy + px * sa + py * ca;
    }
}

// Fill row[a..b] (clamped) with c, two pixels per 32-bit store: a 16-bit store loop ran ~40 ns a pixel on the S3.
inline void fillRun(uint16_t* row, int a, int b, uint16_t c) {
  a = std::max(a, 0); b = std::min(b, RES - 1);
  if (a > b) return;
  if (a & 1) row[a++] = c;                         // the framebuffer is 4-byte aligned, and so is each 240-px row
  u32alias* w = reinterpret_cast<u32alias*>(row + a); uint32_t v = (uint32_t)c | ((uint32_t)c << 16);
  int pairs = (b - a + 1) >> 1;
  for (int i = 0; i < pairs; i++) w[i] = v;
  if ((b - a + 1) & 1) row[b] = c;
}

// Where a horizontal line at y crosses a convex polygon: false if it misses.
inline bool crossing(const float* xs, const float* ys, int n, float y, float& xl, float& xr) {
  xl = 1e9f; xr = -1e9f;
  for (int i = 0, j = n - 1; i < n; j = i++) {
    float y0 = ys[j], y1 = ys[i];
    if ((y0 <= y && y < y1) || (y1 <= y && y < y0)) {
      float x = xs[j] + (y - y0) * (xs[i] - xs[j]) / (y1 - y0);
      xl = std::min(xl, x); xr = std::max(xr, x);
    }
  }
  return xl <= xr;
}

// Fill a convex polygon. With aa, each row is four sub-rows and the edge pixels blend by coverage;
// the run every sub-row covers is a plain fill.
inline void fillConvex(uint16_t* fb, const float* xs, const float* ys, int n, uint16_t c, bool aa) {
  float top = ys[0], bot = ys[0];
  for (int i = 1; i < n; i++) { top = std::min(top, ys[i]); bot = std::max(bot, ys[i]); }
  int y0 = std::max(0, (int)floorf(top)), y1 = std::min(RES - 1, (int)ceilf(bot));
  for (int y = y0; y <= y1; y++) {
    uint16_t* row = fb + y * RES;
    if (!aa) {
      float xl, xr;
      if (!crossing(xs, ys, n, y + 0.5f, xl, xr)) continue;
      fillRun(row, (int)ceilf(xl - 0.5f), (int)floorf(xr - 0.5f), c);
      continue;
    }
    float L[4], R[4]; int got = 0;
    float lo = 1e9f, hi = -1e9f, inL = -1e9f, inR = 1e9f;
    for (int k = 0; k < 4; k++) {
      if (!crossing(xs, ys, n, y + (k + 0.5f) * 0.25f, L[got], R[got])) { inL = 1e9f; continue; }
      lo = std::min(lo, L[got]); hi = std::max(hi, R[got]);
      inL = std::max(inL, L[got]); inR = std::min(inR, R[got]);
      got++;
    }
    if (!got) continue;
    int full0 = got == 4 ? (int)ceilf(inL) : RES, full1 = got == 4 ? (int)floorf(inR) - 1 : -1;   // pixels every sub-row covers
    int x0 = std::max(0, (int)floorf(lo)), x1 = std::min(RES - 1, (int)floorf(hi));
    auto cover = [&](int a, int b) {               // edge pixels: blend by the share of each sub-row they hold
      for (int x = a; x <= b; x++) {
        float cov = 0;
        for (int k = 0; k < got; k++) cov += std::max(0.0f, std::min((float)x + 1, R[k]) - std::max((float)x, L[k]));
        int t = (int)(cov * 64.0f);
        if (t >= 256) row[x] = c; else if (t > 0) row[x] = mix(row[x], c, t);
      }
    };
    if (full0 <= full1) {
      cover(x0, std::min(full0 - 1, x1));
      fillRun(row, std::max(full0, x0), std::min(full1, x1), c);
      cover(std::max(full1 + 1, x0), x1);
    } else {
      cover(x0, x1);
    }
  }
}

// An anti-aliased disc; the square root only on its edge.
inline void disc(uint16_t* fb, float cx, float cy, float r, uint16_t c) {
  int x0 = std::max(0, (int)(cx - r - 1)), x1 = std::min(RES - 1, (int)(cx + r + 1));
  int y0 = std::max(0, (int)(cy - r - 1)), y1 = std::min(RES - 1, (int)(cy + r + 1));
  const float in2 = (r - 0.5f) * (r - 0.5f), out2 = (r + 0.5f) * (r + 0.5f);
  for (int y = y0; y <= y1; y++)
    for (int x = x0; x <= x1; x++) {
      float ex = x + 0.5f - cx, ey = y + 0.5f - cy, d2 = ex * ex + ey * ey;
      if (d2 >= out2) continue;
      uint16_t* p = fb + y * RES + x;
      *p = d2 <= in2 ? c : mix(*p, c, (int)((r + 0.5f - sqrtf(d2)) * 256.0f));
    }
}

// Pip layouts on a 3x3 grid, -1..1 in die units of PIP_D.
inline int pips(uint8_t face, int8_t (*at)[2]) {
  static const int8_t P[6][6][2] = {
    {{0, 0}},
    {{-1, -1}, {1, 1}},
    {{-1, -1}, {0, 0}, {1, 1}},
    {{-1, -1}, {1, -1}, {-1, 1}, {1, 1}},
    {{-1, -1}, {1, -1}, {0, 0}, {-1, 1}, {1, 1}},
    {{-1, -1}, {-1, 0}, {-1, 1}, {1, -1}, {1, 0}, {1, 1}},
  };
  int f = face < 1 ? 1 : (face > 6 ? 6 : face);
  memcpy(at, P[f - 1], sizeof P[0]);
  return f;
}

inline void text(uint16_t* fb, int x, int y, const char* s, uint16_t c) {
  for (; *s; s++, x += VGA_FONT_W) {
    uint8_t ch = (uint8_t)*s;
    if (ch < VGA_FONT_FIRST) continue;
    const uint8_t* g = VGA_FONT[ch - VGA_FONT_FIRST];
    for (int r = 0; r < VGA_FONT_H; r++)
      for (int col = 0; col < VGA_FONT_W; col++)
        if ((g[r] & (0x80 >> col)) && (unsigned)(x + col) < (unsigned)RES && (unsigned)(y + r) < (unsigned)RES)
          fb[(y + r) * RES + x + col] = c;
  }
}

// Draws every pixel of the frame (loop() skips its clear for this mode).
inline void render(uint16_t* fb, const State& s) {
  for (int y = 0; y < RES; y++) {                  // felt disc on black, by row spans
    uint16_t* row = fb + y * RES;
    int dy = y - CY, v = FELT_R * FELT_R - dy * dy;
    int half = v < 0 ? -1 : (int)sqrtf((float)v), a = CX - half, b = CX + half;
    fillRun(row, 0, a - 1, BG);
    fillRun(row, a, b, FELT);
    fillRun(row, std::max(b + 1, a), RES - 1, BG);
  }
  const float up = lift(s), k = 1.0f + up, h = HALF * k;
  float xs[OUT_PTS], ys[OUT_PTS];
  outline(CX + 5 + 40 * up, CY + 7 + 50 * up, h, CORNER * k, s.angle, xs, ys);   // shadow drifts as it hops
  fillConvex(fb, xs, ys, OUT_PTS, SHADOW, false);
  outline(CX, CY, h, CORNER * k, s.angle, xs, ys);
  fillConvex(fb, xs, ys, OUT_PTS, BEVEL, true);
  outline(CX - 1, CY - 1, h - RIM * k, (CORNER - RIM) * k, s.angle, xs, ys);   // lit from the top left
  fillConvex(fb, xs, ys, OUT_PTS, BODY, true);
  int8_t at[6][2];
  int f = pips(s.face, at);
  const float ca = cosf(s.angle), sa = sinf(s.angle), d = PIP_D * k;
  for (int i = 0; i < f; i++) {
    float px = at[i][0] * d, py = at[i][1] * d;
    disc(fb, CX + px * ca - py * sa, CY + px * sa + py * ca, (f == 1 ? ONE_R : PIP_R) * k, f == 1 ? ONE : PIP);
  }
  if (!s.rolled) text(fb, CX - 6 * VGA_FONT_W, 202, "shake or tap", INK);
}

}  // namespace dice
