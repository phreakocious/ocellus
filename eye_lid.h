// eye_lid.h -- the eyelid edge drawEyelids fills to. Pure integer math (the C3 has no FPU) and
// Arduino-free, so the native suite can pin ARCH pixel-identical to the v1.1 lids.
#pragma once
#include <stdint.h>

// Bit-by-bit integer sqrt (floor) -- no float in the per-column hot path.
inline uint32_t isqrt32(uint32_t v) {
  uint32_t r = 0, b = 1u << 30;
  while (b > v) b >>= 2;
  while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; }
  return r;
}

enum LidShape : uint8_t { LID_ARCH, LID_FLAT, LID_SMILE };

// One lid's edge for one frame. ARCH: the circle through the eye corners (cx+-CR, cy) and the apex
// (cx, apex), centre (cx, k), radius r >= CR (half-chord), so the sqrt argument stays positive.
// flat: the apex sits on the equator, so the lid is drawn flat shut at cy.
struct LidEdge { int k, r; bool flat; LidShape shape; int apex; };

inline LidEdge lidTop(int cy, int CR, int ayT, LidShape s) {
  LidEdge e{0, 0, ayT >= cy - 1, s, ayT};
  if (!e.flat) { e.k = (CR * CR + cy * cy - ayT * ayT) / (2 * (cy - ayT)); e.r = e.k - ayT; }
  return e;
}

inline LidEdge lidBottom(int cy, int CR, int ayB, LidShape s) {
  LidEdge e{0, 0, ayB <= cy + 1, s, ayB};
  if (!e.flat) { e.k = (CR * CR + cy * cy - ayB * ayB) / (2 * (cy - ayB)); e.r = ayB - e.k; }
  return e;
}

// y of the edge at column offset dx (|dx| < CR). top: the top lid fills above it; else the bottom
// lid fills below it.
inline int lidY(const LidEdge& e, int dx, int cy, bool top) {
  if (e.flat) return cy;
  int s = (int)isqrt32((uint32_t)(e.r * e.r - dx * dx));
  return top ? e.k - s : e.k + s;
}
