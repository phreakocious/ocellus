// flush_clock.h -- which CPU clock the frame flush runs at. Pure (no Arduino) so the native suite tests it.
#pragma once
#include <stdint.h>

// The flush busy-waits on its SPI DMA, so a lower CPU clock slows only its ~2 ms pixel copy. Measured on
// the ship board 2026-12-07 in eye 0: 14.3 ms at 240 MHz, 15.5 at 160, 19.5 at 80, and the 80 MHz flush
// drew ~6.5 mA less at the same 31 fps. Pick the slowest clock whose flush still ends MARGIN before the
// frame deadline: loop() naps the gap only when it exceeds 3 ms, and losing the nap costs more than the
// slow flush saves. An overrun or uncapped frame (leftUs <= 0) keeps the full clock, so fps never drops.
constexpr int32_t FLUSH_CLOCK_MARGIN_US = 5000;

// estUs: the last measured flush at 80, 160 and 240 MHz; 0 = not measured yet, scaled from the 240 time.
inline uint16_t flushClockPick(int32_t leftUs, const uint32_t estUs[3]) {
  static const uint16_t clk[2] = {80, 160};
  static const uint16_t pct[2] = {145, 110};   // of the 240 MHz flush: measured x1.36 and x1.08, rounded up
  if (!estUs[2]) return 240;                   // nothing to scale from yet
  for (int i = 0; i < 2; i++) {
    int64_t est = estUs[i] ? estUs[i] : (int64_t)estUs[2] * pct[i] / 100;
    if (est + FLUSH_CLOCK_MARGIN_US <= leftUs) return clk[i];
  }
  return 240;
}

inline int flushClockIndex(uint16_t mhz) { return mhz == 80 ? 0 : mhz == 160 ? 1 : 2; }
