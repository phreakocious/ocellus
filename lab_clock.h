#pragma once
#include <cstdint>

// The creative-coding lab's scene clock: 0.45x wall time (TS=0.45 in led-matrix-lab.html),
// stepped by elapsed millis(). Computing it as now*9/20 overflows uint32 at ~5.5 days of uptime
// and drops back to 0, stranding any deadline set on it ~214M ahead; stepping keeps it continuous
// mod 2^32, so deadlines on it compare by signed difference. It runs only while its scene renders:
// a gap over STEP_CAP_MS (another mode ran meanwhile) resumes the scene instead of fast-forwarding.
// Pure / Arduino-free -> host-tested.
struct LabClock {
  static constexpr uint32_t STEP_CAP_MS = 250;
  uint32_t t = 0, rem = 0, last = 0;
  bool started = false;
  uint32_t step(uint32_t nowMs) {
    uint32_t dt = started ? nowMs - last : 0;
    last = nowMs; started = true;
    if (dt > STEP_CAP_MS) dt = STEP_CAP_MS;
    rem += dt * 9; t += rem / 20; rem %= 20;   // carry the remainder: 33 ms frames are 14.85 lab ms
    return t;
  }
};
