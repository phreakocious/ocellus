// frame_pace.h -- the next frame deadline. Pure (no Arduino) so the native suite tests it.
#pragma once
#include <stdint.h>

// The deadline is integer millis(), and after a frame-gap nap a frame starts 0-2.2 ms past it (measured on
// the ship board 2026-12-07; the nap itself overshoots only ~130 us, the rest is unexplained). Re-anchoring
// on `now` turned each such start into a lost millisecond, and 10 in one second drop a window to 30 fps
// (Fermat Spiral: 77 of 100 nap windows). So a start less than JITTER late keeps the old grid. Anything later
// is a real overrun (mode entry, a slide load) and re-anchors on now as before: no catch-up burst.
constexpr uint32_t FRAME_JITTER_MS = 3;

// now: millis() at a frame start, at or past prev (the deadline just reached). frameDelay 0 = uncapped.
inline uint32_t nextFrameDeadline(uint32_t now, uint32_t prev, uint32_t frameDelay) {
  if (frameDelay && now - prev < FRAME_JITTER_MS) return prev + frameDelay;
  return now + frameDelay;
}
