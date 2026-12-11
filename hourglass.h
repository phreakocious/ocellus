// Hourglass (id 58): a sand timer that obeys gravity. Stand the unit up and the sand runs down; turn it
// over and it runs back from wherever it was; lay it on its side or flat and it stops (a pause). A tap
// picks the next duration and refills the top bulb. Arduino-free like level.h and dice.h: main.cpp
// passes screen gravity and the framebuffer; the native suite passes numbers.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "vga_font.h"

namespace hourglass {

constexpr int RES = 240, CX = 120, CY = 120;
// Two pixels per 32-bit store. may_alias: the device builds at -Os, which turns on strict aliasing,
// and these stores land in a uint16_t framebuffer that the same frame reads back pixel by pixel.
typedef uint32_t __attribute__((__may_alias__)) u32alias;
constexpr int BULB_H = 92;                      // rows from the neck to a cap
constexpr float BULB_W = 62.0f, NECK_W = 4.0f;  // half-widths at the caps and at the neck
constexpr float UPRIGHT_G = 0.5f;               // |gy| under this: on its side or flat, the sand stops
constexpr uint16_t DURATIONS_S[] = {60, 180, 300, 600, 1500};
constexpr int N_DURATIONS = sizeof DURATIONS_S / sizeof DURATIONS_S[0];
constexpr uint32_t DONE_SHOW_MS = 8000;         // the sand glows this long when it runs out

// u: the share of the sand in the screen-top bulb (0..1). down: +1 when gravity points screen-down,
// -1 when screen-up, the last upright way while it lies on its side.
struct State {
  float u = 0;
  int8_t down = 1;
  uint8_t dur = 1;                              // index into DURATIONS_S: 3 min
  bool flowing = false;
  uint32_t doneMs = 0; bool done = false;
};

inline float upperShare(const State& s) { return s.down > 0 ? s.u : 1.0f - s.u; }
inline uint32_t remainingS(const State& s) { return (uint32_t)ceilf(upperShare(s) * DURATIONS_S[s.dur] - 1e-3f); }

// A tap refills the bulb that is up now. A tap on a full bulb also steps to the next duration, so
// one tap restarts the timer and more taps choose its length.
inline void tap(State& s) {
  if (upperShare(s) >= 0.999f) s.dur = (uint8_t)((s.dur + 1) % N_DURATIONS);
  s.u = s.down > 0 ? 1.0f : 0.0f;
  s.done = false;
}

// One frame. gy: screen gravity, + = screen-down. The upper bulb drains at 1/duration per second.
inline void step(State& s, float gy, float dt, uint32_t now) {
  if (fabsf(gy) >= UPRIGHT_G) s.down = gy > 0 ? 1 : -1;
  float up = upperShare(s);
  s.flowing = fabsf(gy) >= UPRIGHT_G && up > 0.0f;
  if (s.done && (s.flowing || now - s.doneMs >= DONE_SHOW_MS)) s.done = false;   // turned straight back over: running again
  if (!s.flowing || !(dt > 0.0f)) return;
  up = std::max(0.0f, up - std::min(dt, 0.5f) / DURATIONS_S[s.dur]);
  s.u = s.down > 0 ? up : 1.0f - up;
  if (up <= 0.0f) { s.flowing = false; s.done = true; s.doneMs = now; }
}

constexpr uint16_t rgb(int r, int g, int b) { return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }
constexpr uint16_t BG = 0, GLASS = rgb(18, 24, 38), RIM = rgb(110, 130, 160), SAND = rgb(232, 186, 104);
constexpr uint16_t GLOW = rgb(255, 226, 150), WOOD = rgb(96, 60, 30), INK = rgb(220, 220, 230), DIM = rgb(110, 110, 124);
inline uint16_t mix(uint16_t a, uint16_t b, int t) {   // t 0..256: a -> b
  int r = ((a >> 11) * (256 - t) + (b >> 11) * t) >> 8;
  int g = (((a >> 5) & 63) * (256 - t) + ((b >> 5) & 63) * t) >> 8;
  int bl = ((a & 31) * (256 - t) + (b & 31) * t) >> 8;
  return (uint16_t)((r << 11) | (g << 5) | bl);
}

// Half-width of the glass d rows from the neck: convex bulbs, wide most of the way to the cap.
inline float halfWidth(int d) { float t = (float)d / BULB_H, v = 1.0f - t; return NECK_W + (BULB_W - NECK_W) * (1.0f - v * v); }
// Rows of sand in a bulb holding `share` of it, piled from its gravity-bottom: from the cap for the lower
// bulb, from the neck for the upper. Area is summed per row, so the level falls fast near the neck.
inline int sandRows(float share, bool fromNeck) {
  float total = 0;
  for (int d = 0; d < BULB_H; d++) total += 2 * halfWidth(d);
  float want = share * total, got = 0;
  for (int i = 0; i < BULB_H; i++) {
    int d = fromNeck ? i : BULB_H - 1 - i;
    if (got >= want - 1e-3f) return i;
    got += 2 * halfWidth(d);
  }
  return BULB_H;
}

inline void fill(uint16_t* row, int a, int b, uint16_t c) {   // 32-bit stores; rows are 4-byte aligned
  a = std::max(a, 0); b = std::min(b, RES - 1);
  if (a > b) return;
  if (a & 1) row[a++] = c;
  u32alias* w = reinterpret_cast<u32alias*>(row + a); uint32_t v = (uint32_t)c | ((uint32_t)c << 16);
  int n = (b - a + 1) >> 1;
  for (int i = 0; i < n; i++) w[i] = v;
  if ((b - a + 1) & 1) row[b] = c;
}

// VGA text at 2x; flipped draws it turned half a turn about the screen centre, for a unit held upside down.
inline void text2(uint16_t* fb, int x, int y, const char* s, uint16_t c, bool flipped) {
  for (int i = 0; s[i]; i++) {
    uint8_t ch = (uint8_t)s[i];
    if (ch < VGA_FONT_FIRST) continue;
    const uint8_t* g = VGA_FONT[ch - VGA_FONT_FIRST];
    for (int r = 0; r < VGA_FONT_H; r++)
      for (int col = 0; col < VGA_FONT_W; col++) {
        if (!(g[r] & (0x80 >> col))) continue;
        for (int k = 0; k < 4; k++) {
          int px = x + (i * VGA_FONT_W + col) * 2 + (k & 1), py = y + r * 2 + (k >> 1);
          if (flipped) { px = RES - 1 - px; py = RES - 1 - py; }
          if ((unsigned)px < (unsigned)RES && (unsigned)py < (unsigned)RES) fb[py * RES + px] = c;
        }
      }
  }
}

// Draws every pixel of the frame. `grain` varies the falling stream from frame to frame.
inline void render(uint16_t* fb, const State& s, uint32_t now, uint32_t grain) {
  const bool topIsUpper = s.down > 0;
  // Sand rows in each screen bulb, counted from where that bulb's sand rests.
  const int topRows = sandRows(s.u, topIsUpper), botRows = sandRows(1.0f - s.u, !topIsUpper);
  uint16_t sand = SAND;                            // done: the sand glows, pulsing twice a second
  if (s.done) sand = mix(SAND, GLOW, (int)(100.0f + 100.0f * sinf((now - s.doneMs) * 0.0126f)));
  for (int y = 0; y < RES; y++) {
    uint16_t* row = fb + y * RES;
    fill(row, 0, RES - 1, BG);
    int dy = y - CY, d = dy < 0 ? -dy - 1 : dy;    // rows from the neck, each bulb 0..BULB_H-1
    if (d >= BULB_H + 6) continue;
    if (d >= BULB_H) { fill(row, CX - (int)BULB_W - 8, CX + (int)BULB_W + 8, WOOD); continue; }   // the caps
    int w = (int)halfWidth(d);
    fill(row, CX - w - 1, CX - w - 1, RIM);
    fill(row, CX + w + 1, CX + w + 1, RIM);
    bool top = dy < 0;
    int rows = top ? topRows : botRows;
    bool restsAtNeck = top ? topIsUpper : !topIsUpper;
    int fromRest = restsAtNeck ? d : BULB_H - 1 - d;   // rows above this bulb's resting side
    fill(row, CX - w, CX + w, fromRest < rows ? sand : GLASS);
  }
  if (s.flowing) {                                 // the stream: from the neck to the lower bulb's sand
    int sgn = s.down, lowerRows = s.down > 0 ? botRows : topRows;
    int len = BULB_H - lowerRows;
    for (int i = 0; i < len; i++) {
      int y = CY + sgn * i;
      if ((unsigned)y >= (unsigned)RES) break;
      uint32_t h = (grain + (uint32_t)i * 2654435761u) >> 28;
      fb[y * RES + CX] = sand;
      if (h & 1) fb[y * RES + CX - 1] = sand;
      if (h & 2) fb[y * RES + CX + 1] = sand;
    }
  }
  char buf[8];
  bool idle = !s.done && upperShare(s) <= 0.0f;    // empty: show, dimmed, what a tap would start
  uint32_t r = s.done ? 0 : idle ? DURATIONS_S[s.dur] : remainingS(s);
  snprintf(buf, sizeof buf, "%u:%02u", (unsigned)(r / 60), (unsigned)(r % 60));
  text2(fb, CX + 30, CY - VGA_FONT_H, buf, s.done ? GLOW : idle ? DIM : INK, s.down < 0);   // upright for whoever holds it
}

}  // namespace hourglass
