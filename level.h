// Level (id 56): a spirit level on the round panel. Lying flat, a bubble floats uphill over 1/2/5/10
// degree rings; stood on edge, the liquid's surface becomes a horizon with its angle off the nearest
// quarter turn. Arduino-free: main.cpp passes screen gravity (g) from the accel snapshot and the canvas
// framebuffer; the native suite and the host stills pass plain numbers through the same code.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include "vga_font.h"

namespace level {

constexpr int RES = 240, CX = 120, CY = 120;
constexpr int VIAL_R = 116;                        // liquid disc, just inside the panel's 120 px circle
constexpr int BUBBLE_R = 20;
constexpr float PX_PER_DEG = 8.0f;                 // so the rings below sit at 1, 2, 5 and 10 degrees
constexpr float MAX_OFF = VIAL_R - BUBBLE_R - 6;   // 90 px (~11 deg): past that the bubble rests on the wall
constexpr float LEVEL_DEG = 0.5f;                  // within this the markings turn green
constexpr float EDGE_ON_G = 0.45f, EDGE_OFF_G = 0.55f;   // |gz| hysteresis between the flat and edge views
constexpr float W = 9.0f;                          // spring rate (rad/s); critically damped, settles in ~0.6 s
constexpr int RINGS[] = {8, 16, 40, 80};

constexpr float READ_TAU_S = 0.3f;                 // the readout's low-pass: the bubble has its own spring
struct State {
  float x = 0, y = 0, vx = 0, vy = 0; bool edge = false;
  float fx = 0, fy = 0, fz = 1; bool fInit = false;  // gravity for the readout, low-passed
};

constexpr uint16_t rgb(int r, int g, int b) { return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }
inline uint16_t mix(uint16_t a, uint16_t b, int t) {   // t 0..256: a -> b
  int r = ((a >> 11) * (256 - t) + (b >> 11) * t) >> 8;
  int g = (((a >> 5) & 63) * (256 - t) + ((b >> 5) & 63) * t) >> 8;
  int bl = ((a & 31) * (256 - t) + (b & 31) * t) >> 8;
  return (uint16_t)((r << 11) | (g << 5) | bl);
}

// Tilt of the panel's normal off vertical, degrees. gx, gy: in-plane gravity (screen axes, y down); gz: normal.
inline float tiltDeg(float gx, float gy, float gz) { return atan2f(sqrtf(gx * gx + gy * gy), fabsf(gz)) * 57.2957795f; }

// On edge: the angle between screen-down and gravity, folded onto the nearest quarter turn (-45..45).
inline float edgeDeg(float gx, float gy) {
  float a = atan2f(gx, gy) * 57.2957795f;          // 0 when gravity points screen-down
  return fmodf(a + 405.0f, 90.0f) - 45.0f;
}

// Where the bubble rests: uphill (against in-plane gravity), PX_PER_DEG per degree, clamped to the wall.
inline void target(float gx, float gy, float gz, float& tx, float& ty) {
  float m = sqrtf(gx * gx + gy * gy);
  if (m < 1e-4f) { tx = ty = 0; return; }
  float off = tiltDeg(gx, gy, gz) * PX_PER_DEG;
  if (off > MAX_OFF) off = MAX_OFF;
  tx = -gx / m * off; ty = -gy / m * off;
}

// One frame: pick the view, then move the bubble along a critically damped spring, sliced to <= 1/240 s.
inline void step(State& s, float gx, float gy, float gz, float dt) {
  float az = fabsf(gz);
  if (s.edge ? az > EDGE_OFF_G : az < EDGE_ON_G) s.edge = !s.edge;
  if (!s.fInit) { s.fx = gx; s.fy = gy; s.fz = gz; s.fInit = true; }
  if (!(dt > 0.0f)) return;
  if (dt > 0.1f) dt = 0.1f;                        // a stalled frame must not fling the bubble
  float k = 1.0f - expf(-dt / READ_TAU_S);
  s.fx += (gx - s.fx) * k; s.fy += (gy - s.fy) * k; s.fz += (gz - s.fz) * k;
  float tx, ty; target(gx, gy, gz, tx, ty);
  int n = (int)(dt * 240.0f) + 1; float h = dt / n;
  for (int i = 0; i < n; i++) {
    s.vx += (W * W * (tx - s.x) - 2.0f * W * s.vx) * h; s.x += s.vx * h;
    s.vy += (W * W * (ty - s.y) - 2.0f * W * s.vy) * h; s.y += s.vy * h;
  }
}

constexpr uint16_t BG = 0, LIQ = rgb(40, 78, 12), LIQ_RIM = rgb(14, 30, 4), AIR = rgb(10, 14, 22);
constexpr uint16_t LEVEL_AMBER = rgb(255, 176, 0), LEVEL_GREEN = rgb(60, 255, 120), INK = rgb(235, 255, 210);

// Glass markings at (dx, dy): 0 none, else the mark's strength (0..256). Rings 1 px (flat view only), axes dim.
inline int markAt(int dx, int dy, int r2, bool rings) {
  if (rings) for (int R : RINGS) if (r2 >= R * R - R && r2 <= R * R + R) return 230;
  if ((dx == 0 || dy == 0) && r2 > 10 * 10 && r2 < (VIAL_R - 4) * (VIAL_R - 4)) return 70;
  return 0;
}

inline void text(uint16_t* fb, int x, int y, const char* s, int k, uint16_t c) {
  for (; *s; s++, x += VGA_FONT_W * k) {
    uint8_t ch = (uint8_t)*s;
    if (ch < VGA_FONT_FIRST) continue;
    const uint8_t* g = VGA_FONT[ch - VGA_FONT_FIRST];
    for (int r = 0; r < VGA_FONT_H; r++)
      for (int col = 0; col < VGA_FONT_W; col++)
        if (g[r] & (0x80 >> col))
          for (int sy = 0; sy < k; sy++)
            for (int sx = 0; sx < k; sx++) {
              int px = x + col * k + sx, py = y + r * k + sy;
              if ((unsigned)px < (unsigned)RES && (unsigned)py < (unsigned)RES) fb[py * RES + px] = c;
            }
  }
}
inline void label(uint16_t* fb, int cx, int cy, const char* s, uint16_t c) {   // 2x, centred on (cx, cy), drop shadow
  int x = cx - (int)strlen(s) * VGA_FONT_W, y = cy - VGA_FONT_H;
  text(fb, x + 2, y + 2, s, 2, BG);
  text(fb, x, y, s, 2, c);
}

inline int isqrtFloor(int v) {                     // largest h with h*h <= v (v >= 0)
  int h = (int)sqrtf((float)v);
  while (h > 0 && h * h > v) h--;
  while ((h + 1) * (h + 1) <= v) h++;
  return h;
}

inline void span(uint16_t* row, int a, int b, uint16_t c) { for (int x = a; x <= b; x++) row[x] = c; }

constexpr int VR2 = VIAL_R * VIAL_R;
constexpr int SHADE_K = 200 * 65536 / VR2;        // r2 -> shade step 0..199, a multiply instead of a divide
inline uint16_t shade(const uint16_t* lut, int r2) { return lut[(r2 * SHADE_K) >> 16]; }

// Draws every pixel of the frame (loop() skips its clear for this mode). Row spans, no per-pixel divide
// or call: the per-pixel version cost 26 ms a frame on the S3 (fps 25, flush clock pinned at 240).
inline void render(uint16_t* fb, const State& s, float gx, float gy, float gz, bool haveImu, const char* note = nullptr) {
  const float deg = s.edge ? fabsf(edgeDeg(gx, gy)) : tiltDeg(gx, gy, gz);
  const uint16_t mark = (haveImu && deg < LEVEL_DEG) ? LEVEL_GREEN : LEVEL_AMBER;
  float m = sqrtf(gx * gx + gy * gy);
  const float ux = m > 1e-4f ? gx / m : 0.0f, uy = m > 1e-4f ? gy / m : 1.0f;   // in-plane down
  static uint16_t lut[201];                        // liquid shade by radius, centre to wall
  if (!lut[0]) for (int t = 0; t <= 200; t++) lut[t] = mix(LIQ, LIQ_RIM, t);
  const int AX_LO = 10 * 10, AX_HI = (VIAL_R - 4) * (VIAL_R - 4);   // the dim axes run between these r2

  for (int y = 0; y < RES; y++) {                  // vial, liquid, markings
    const int dy = y - CY, dy2 = dy * dy;
    uint16_t* row = fb + y * RES;
    if (dy2 > VR2) { for (int x = 0; x < RES; x++) row[x] = BG; continue; }
    const int half = isqrtFloor(VR2 - dy2), x0 = CX - half, x1 = CX + half;
    for (int x = 0; x < x0; x++) row[x] = BG;
    for (int x = x1 + 1; x < RES; x++) row[x] = BG;
    int r2 = (x0 - CX) * (x0 - CX) + dy2;
    for (int x = x0; x <= x1; x++) { row[x] = shade(lut, r2); r2 += 2 * (x - CX) + 1; }
    if (s.edge) {                                  // air above the surface line, the line itself in mark
      // d(x) = (x - CX) * ux + dy * uy is the signed distance below the line. It is linear in x, so the
      // row splits into at most three spans: air (d < -1), the line (-1 <= d < 1), liquid.
      const float c0 = dy * uy;
      if (fabsf(ux) < 1e-6f) {
        if (c0 < 1.0f) span(row, x0, x1, c0 < -1.0f ? AIR : mark);
      } else {
        const float xa = CX + (-1.0f - c0) / ux, xb = CX + (1.0f - c0) / ux;   // where d = -1 and d = 1
        if (ux > 0) {
          span(row, x0, std::min(x1, (int)ceilf(xa) - 1), AIR);
          span(row, std::max(x0, (int)ceilf(xa)), std::min(x1, (int)ceilf(xb) - 1), mark);
        } else {
          span(row, std::max(x0, (int)floorf(xa) + 1), x1, AIR);
          span(row, std::max(x0, (int)floorf(xb) + 1), std::min(x1, (int)floorf(xa)), mark);
        }
      }
    }
    if (dy == 0) {                                 // horizontal axis
      for (int x = x0; x <= x1; x++) {
        int q = (x - CX) * (x - CX);
        if (q > AX_LO && q < AX_HI && row[x] != mark) row[x] = mix(row[x], mark, 70);
      }
    } else if (dy2 > AX_LO && dy2 < AX_HI && row[CX] != mark) {
      row[CX] = mix(row[CX], mark, 70);            // vertical axis
    }
    if (!s.edge) for (int R : RINGS) {             // rings: the dx span where r2 is within R of R*R
      int hi = R * R + R - dy2;
      if (hi < 0) continue;
      int lo = R * R - R - dy2, a = lo > 0 ? isqrtFloor(lo - 1) + 1 : 0, b = isqrtFloor(hi);
      for (int dx = a; dx <= b; dx++) {
        uint16_t c = mix(shade(lut, dx * dx + dy2), mark, 230);
        row[CX + dx] = c;
        row[CX - dx] = c;
      }
    }
  }

  if (!s.edge) {                                   // bubble, then the glass markings again over it
    const float bx = CX + s.x, by = CY + s.y;
    const uint16_t BODY = rgb(196, 236, 150), RIM = rgb(110, 160, 60), HI = rgb(250, 255, 240);
    int x0 = (int)floorf(bx) - BUBBLE_R - 1, y0 = (int)floorf(by) - BUBBLE_R - 1;
    for (int y = y0; y <= y0 + 2 * BUBBLE_R + 3; y++) {
      if ((unsigned)y >= (unsigned)RES) continue;
      for (int x = x0; x <= x0 + 2 * BUBBLE_R + 3; x++) {
        if ((unsigned)x >= (unsigned)RES) continue;
        int dx = x - CX, dy = y - CY, r2 = dx * dx + dy * dy;
        if (r2 > VR2) continue;
        float ex = x + 0.5f - bx, ey = y + 0.5f - by, d2 = ex * ex + ey * ey;   // squared: sqrt only on the edge
        if (d2 > (BUBBLE_R + 0.5f) * (BUBBLE_R + 0.5f)) continue;
        float hx = ex + 7.0f, hy = ey + 7.0f;      // highlight up and left
        uint16_t c = (hx * hx + hy * hy < 36.0f) ? HI : (d2 > (BUBBLE_R - 2.5f) * (BUBBLE_R - 2.5f) ? RIM : BODY);
        uint16_t* p = fb + y * RES + x;
        if (d2 > (BUBBLE_R - 0.5f) * (BUBBLE_R - 0.5f))   // 1 px soft edge
          c = mix(*p, c, (int)((BUBBLE_R + 0.5f - sqrtf(d2)) * 256.0f));
        int a = markAt(dx, dy, r2, true);
        *p = a ? mix(c, mark, a * 3 / 4) : c;
      }
    }
  }

  if (note) {                                      // a one-line prompt near the top, 1x with a shadow
    int x = CX - (int)strlen(note) * VGA_FONT_W / 2;
    text(fb, x + 1, CY - 87, note, 1, BG);
    text(fb, x, CY - 88, note, 1, INK);
  }
  char buf[16];
  if (!haveImu) { label(fb, CX, CY + 64, "no IMU", INK); return; }
  snprintf(buf, sizeof buf, "%.1f\xF8", deg);      // 0xF8 is the degree sign in CP437
  const uint16_t ink = deg < LEVEL_DEG ? LEVEL_GREEN : INK;
  if (s.edge) label(fb, CX - (int)(52 * ux), CY - (int)(52 * uy), buf, ink);   // on the air side of the surface
  else        label(fb, CX, CY + 68, buf, ink);
}

// Zeroing, flat view only. The first tap takes the reading as zero, which is right on a level
// surface. A second tap within FLIP_MS, after turning the unit half a turn on the same spot, takes the
// average: the surface's own tilt reverses in the board's frame and the chip's offset does not, so the
// average is the offset alone and any flat surface will do. Readings are raw (before any offset).
constexpr uint32_t FLIP_MS = 60000;
constexpr float ZERO_MAX_G = 0.1f;                 // ~5.7 deg: a chip is a few mg off; more than this is a tilted unit
struct Zero { float ox = 0, oy = 0, ax = 0, ay = 0; uint32_t firstMs = 0; bool awaitingFlip = false; };
inline bool zeroAwaitingFlip(const Zero& z, uint32_t now) { return z.awaitingFlip && now - z.firstMs < FLIP_MS; }
// False, and nothing changes, when the reading is too far off level to be a chip's offset.
inline bool zeroTap(Zero& z, float rx, float ry, uint32_t now) {
  if (!(rx * rx + ry * ry <= ZERO_MAX_G * ZERO_MAX_G)) return false;   // written so a NaN reading is refused too
  if (zeroAwaitingFlip(z, now)) {
    z.ox = (z.ax + rx) * 0.5f; z.oy = (z.ay + ry) * 0.5f; z.awaitingFlip = false;
  } else {
    z.ax = z.ox = rx; z.ay = z.oy = ry; z.firstMs = now; z.awaitingFlip = true;
  }
  return true;
}

}  // namespace level
