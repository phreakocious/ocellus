// "Look at my finger": while a finger rests on the panel in an eye mode, the gaze follows it; on
// release the eye lingers where the finger left. Pure (no Arduino): renderEye feeds it the finger
// from gTouchSnap (screen space) and the gaze point it moves, and the native suite feeds it numbers.
#pragma once
#include <cmath>
#include <cstdint>

constexpr float FINGER_GAZE_R = 85.0f;            // the wander's own reach (35..205 around 120)
constexpr float FINGER_GAZE_TAU_S = 0.06f;        // smoothing: ~95% of the way in 0.18 s
constexpr uint32_t FINGER_GAZE_STUCK_MS = 30000;  // a down bit held this long is a wedged bus, not a finger (see the carousel)

constexpr uint32_t PET_HOLD_MS = 1200;            // a finger down this long, still or stroking, is petting
constexpr uint32_t PET_SOOTHE_MS = 2500;          // and this long calms a scared or annoyed eye (EyeTemper::soothe)

enum FingerGazeStep : uint8_t { FG_IDLE, FG_FOLLOW, FG_RELEASED };

struct FingerGaze { bool active = false, stuck = false; uint32_t downMs = 0, lastMs = 0; };

// One frame. `down`, fx, fy: the finger now. cx, cy: the gaze point, moved toward the finger while
// following. Returns FG_FOLLOW while the gaze is the finger's, FG_RELEASED once on the frame the
// finger lifts after following, and FG_IDLE otherwise (the wander owns the gaze).
inline FingerGazeStep fingerGazeStep(FingerGaze& g, bool down, int fx, int fy, uint32_t now, float& cx, float& cy) {
  if (!down) {
    g.stuck = false;
    if (!g.active) return FG_IDLE;
    g.active = false;
    return FG_RELEASED;
  }
  if (g.stuck) return FG_IDLE;
  if (!g.active) { g.active = true; g.downMs = now; g.lastMs = now; }
  if (now - g.downMs >= FINGER_GAZE_STUCK_MS) { g.active = false; g.stuck = true; return FG_IDLE; }
  float tx = (float)fx - 120.0f, ty = (float)fy - 120.0f, d = sqrtf(tx * tx + ty * ty);
  if (d > FINGER_GAZE_R) { tx *= FINGER_GAZE_R / d; ty *= FINGER_GAZE_R / d; }
  float dt = (float)(now - g.lastMs) * 0.001f;
  g.lastMs = now;
  float a = dt > 0.0f ? 1.0f - expf(-dt / FINGER_GAZE_TAU_S) : 0.0f;
  cx += (120.0f + tx - cx) * a;
  cy += (120.0f + ty - cy) * a;
  return FG_FOLLOW;
}

// How long the finger has been following; 0 when it is not. A swipe or a tap ends well short of
// PET_HOLD_MS, so only a resting or stroking finger gets there.
inline uint32_t fingerGazeHeldMs(const FingerGaze& g, uint32_t now) { return g.active ? now - g.downMs : 0; }
inline bool fingerGazePetted(const FingerGaze& g, uint32_t now) { return fingerGazeHeldMs(g, now) >= PET_HOLD_MS; }
// A touch held this long ended a pet: its release is neither a tap (a poke and a jitter) nor a swipe
// (a mode change), even though the panel reports one. Taps and deliberate swipes end far sooner.
inline bool fingerGazeWasPet(uint32_t holdMs) { return holdMs >= PET_HOLD_MS; }
