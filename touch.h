#pragma once
#include <stdint.h>

// CST816S capacitive touch on the Waveshare ESP32-S3-Touch-LCD-1.28. Shares the I2C bus
// (SDA=6/SCL=7) that imuBegin() brings up. The chip does gesture recognition itself; we only
// read its result -- no gesture recognizer on the MCU, no library.

enum TouchGesture { TOUCH_NONE, TOUCH_TAP, TOUCH_SWIPE_LEFT, TOUCH_SWIPE_RIGHT,
                    TOUCH_SWIPE_UP, TOUCH_SWIPE_DOWN };

constexpr int TOUCH_MAX = 239;       // panel is 240x240; coordinates are 0..239

// The display auto-flips 180 degrees from gravity (loop() -> setPanelRotation(imuRotation()),
// which returns 0 or 2), but the CST816S reports PANEL-native coordinates and gestures, which
// do not flip. Every consumer therefore has to undo it, and until 2026-08-01 only treatcat did
// -- so swipe left/right ran backwards at rotation 2. Normalizing inside touchPoll() means
// everything downstream speaks screen space, which is what each consumer actually wanted.
inline void touchNormalize(int& x, int& y, uint8_t rot) {
  if (rot != 2) return;
  x = TOUCH_MAX - x;
  y = TOUCH_MAX - y;
}

inline TouchGesture touchRotateGesture(TouchGesture g, uint8_t rot) {
  if (rot != 2) return g;
  switch (g) {
    case TOUCH_SWIPE_LEFT:  return TOUCH_SWIPE_RIGHT;
    case TOUCH_SWIPE_RIGHT: return TOUCH_SWIPE_LEFT;
    case TOUCH_SWIPE_UP:    return TOUCH_SWIPE_DOWN;
    case TOUCH_SWIPE_DOWN:  return TOUCH_SWIPE_UP;
    default:                return g;   // TAP and NONE have no handedness
  }
}

// Mode navigation is a PHYSICAL direction, not a screen-space one. Yin-Yang and Fluid lock rotation 0
// at entry while the auto-flip modes follow gravity, so on a board resting at gravity rotation 2 one
// swipe meant "next" in Yin-Yang and "prev" in Slideshow, and swiping looped between the two
// (2026-12-07). Re-express touchPoll()'s screen-space gesture in the gravity frame.
inline TouchGesture touchNavGesture(TouchGesture g, uint8_t screenRot, uint8_t gravityRot) {
  return touchRotateGesture(g, (screenRot == 2) != (gravityRot == 2) ? 2 : 0);
}

// Rotation currently applied to the panel (0 or 2), written by setPanelRotation() in main.cpp.
// Declared here because it is a property of the display that every touch consumer needs; it
// used to live in treatcat.h, which was the wrong home for it.
extern uint8_t gAppliedRot;

// Apply one raw CST816S position sample. Returns false and leaves x/y ALONE when any of the
// four axis-byte reads failed (rd() gives -1) -- the retained point is already screen space, so
// re-normalizing it would flip it back to panel space and mirror the touch at rotation 2.
// All-four-or-nothing on purpose: a fresh x paired with a stale y is a coordinate from two
// different samples. Lives here, not in touchPoll(), so it can be host-tested -- touchPoll()
// itself is compiled out off the Waveshare board.
inline bool touchApplySample(int xh, int xl, int yh, int yl, uint8_t rot, int& x, int& y) {
  if (xh < 0 || xl < 0 || yh < 0 || yl < 0) return false;
  int nx = ((xh & 0x0F) << 8) | xl, ny = ((yh & 0x0F) << 8) | yl;
  touchNormalize(nx, ny, rot);
  x = nx; y = ny;
  return true;
}

// INT-storm guard. A failed INT net oscillates against the internal pull-up touchBegin() sets, and
// every edge takes Arduino's shared, non-IRAM GPIO dispatch (~0.85us at 240MHz -- CONFIG_ARDUINO_ISR_IRAM
// is unset, see main.cpp's encoderISR note). So a screen nobody is touching can eat most of the CPU
// while heap, rdfail, gyrofail, polls and gapmax all read perfectly normal -- which is exactly how
// one went unexplained for a morning.
// MEASURED 2026-09-03, two ship boards on one binary: a real finger peaks at 35027 edges/s; a board
// with a bad INT net held 817600-924105/s. A factor of 23 apart. TOUCH_STORM_HZ sits 5.7x above the
// finger peak and 4.1x below the fault floor. The 3-window hold is belt and braces: no single
// healthy window came within 5x of the bar, so the hold is not what carries the false-positive case.
// Pure so the native suite can pin both directions; touchPoll() is compiled out off this board.
#ifndef TOUCH_STORM_HZ
#define TOUCH_STORM_HZ 200000u
#endif
constexpr uint32_t TOUCH_STORM_WINDOWS = 3;   // consecutive ~1s windows over the bar before tripping

struct TouchStormGuard { bool started = false; uint32_t winMs = 0, winCount = 0, overRuns = 0, peakHz = 0; };

// Feed the free-running ISR counter once per touchPoll(). Returns true exactly once -- on the poll
// that trips the guard -- and leaves the tripping rate in g.peakHz.
inline bool touchStormStep(TouchStormGuard& g, uint32_t nowMs, uint32_t isrCount) {
  if (!g.started) { g.started = true; g.winMs = nowMs; g.winCount = isrCount; return false; }
  uint32_t dt = nowMs - g.winMs;
  if (dt < 1000) return false;
  uint32_t rate = (uint32_t)(((uint64_t)(uint32_t)(isrCount - g.winCount) * 1000ULL) / dt);
  g.winMs = nowMs; g.winCount = isrCount;
  g.overRuns = (rate > TOUCH_STORM_HZ) ? g.overRuns + 1 : 0;
  if (g.overRuns < TOUCH_STORM_WINDOWS) return false;
  g.peakHz = rate;
  return true;
}

// Scoped to the Waveshare board ON PURPOSE, not declared unconditionally: GPIO5 is ENC_A on the
// S3-Zero. While this existed for every board, any ext1/touch code keyed on it would have fired on a
// knob turn. Now the symbol simply doesn't exist off-Waveshare, so that mistake won't compile.
#if defined(BOARD_WAVESHARE_128)
constexpr int TOUCH_INT_PIN = 5;     // CST816S data-ready INT (active-low, open-drain). RTC-capable on the S3 -> doubles as a deep-sleep wake source (see powerOff()).
extern bool g_touchIsrDetached;      // storm guard tripped; powerOff() must not arm a chattering INT as a deep-sleep wake
void touchNoteInt();                 // set the INT latch from outside: loop() calls this after a GPIO-caused light-sleep wake, because edge ISRs don't fire across a nap
#endif

// Boot-probe retries. The probe below latches touchPresent for the WHOLE SESSION -- touchPoll()
// hard-exits on false and nothing ever re-probes -- so a single NAK at boot is a unit with no touch
// until someone resets it. MEASURED 2026-09-06 in the field: one ship board came up `tch none` with
// a perfectly healthy IMU on the same bus, and a plain EN reset brought touch straight back. The
// chip is documented (see touchPoll's idle short-circuit) to NAK reads when it has no data, and the
// probe runs with no finger on the panel -- i.e. in exactly that condition. Retries only ever run on
// the boot that would otherwise be lost, so the worst case costs ~240ms against a ~9s splash.
#ifndef TOUCH_PROBE_TRIES
#define TOUCH_PROBE_TRIES 5
#endif

extern bool touchPresent;            // false if 0x15 didn't answer -> touchPoll() no-ops
extern uint8_t touchProbeTries;      // attempts touchBegin() actually used; 0 off the Waveshare board
extern int touchLastX, touchLastY;   // last touch position (screen-space, 0-239; touchPoll() normalizes via touchNormalize()); valid when touchPoll() returns TOUCH_TAP

bool touchBegin();                   // release RST high, probe 0x15; true if found
TouchGesture touchPoll();            // one gesture per finger-down; TOUCH_NONE when idle

// Live finger state, published as ONE packed word. The carousel reads this from loop() while
// touchPoll() writes it from sensorReadTask -- two tasks on two cores. Three separate fields
// would let a reader pair a fresh `down` with a stale x from the PREVIOUS touch, which shows up
// as a garbage first drag delta and a visible jump. A single aligned 32-bit store cannot tear.
// Same idiom as gTreatTap.
//   bit 31   : finger down
//   bits 23..12 : x   bits 11..0 : y   (screen space, already normalized)
extern volatile uint32_t gTouchSnap;
// How long the touch that touchPoll() just ended was down (ms). Written and read in the touch task only,
// next to the gesture it explains: a release after a long hold is petting, not a tap or a swipe.
extern uint32_t touchLastHoldMs;

inline uint32_t touchSnapPack(bool down, int x, int y) {
  if (x < 0) x = 0; if (x > TOUCH_MAX) x = TOUCH_MAX;
  if (y < 0) y = 0; if (y > TOUCH_MAX) y = TOUCH_MAX;
  return (down ? 0x80000000u : 0u) | ((uint32_t)x << 12) | (uint32_t)y;
}
inline bool touchSnapDown(uint32_t s) { return (s & 0x80000000u) != 0; }
inline int  touchSnapX(uint32_t s)    { return (int)((s >> 12) & 0xFFF); }
inline int  touchSnapY(uint32_t s)    { return (int)(s & 0xFFF); }
