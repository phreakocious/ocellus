#pragma once
#include <stdint.h>

// Pure, Arduino-free motion decoding: QMI8658 tap-engine payload plus the software shake/motion
// detectors. This lives in a header and not in main.cpp because main.cpp is NOT in [env:native]'s
// build_src_filter -- logic put there cannot be tested on the host at all.
//
// Hardware facts this encodes (see docs/hardware-esp32-s3-touch-lcd-1.28.md):
//   TAP_STATUS (0x59): bit7 polarity, bits5:4 axis (1=X, 2=Y, 3=Z), bits1:0 count (1=single).
//   Accel X is screen-VERTICAL on this board, accel Y is screen-HORIZONTAL, Z is through the glass.

struct ImuTap {
  uint8_t axis;      // 0 = none, 1 = X (screen-vertical), 2 = Y (screen-horizontal), 3 = Z (glass/back)
  bool    negative;  // TAP_POLARITY: the tap was on the negative direction of that axis
  uint8_t num;       // 1 = single, 2 = double. DOUBLE IS UNCONFIRMED ON HARDWARE -- do not depend on 2.
};

inline ImuTap tapDecode(uint8_t raw) {
  ImuTap t;
  t.num      = (uint8_t)(raw & 0x03);
  t.axis     = t.num ? (uint8_t)((raw >> 4) & 0x03) : (uint8_t)0;
  t.negative = ((raw >> 7) & 1) != 0;
  return t;
}

// Which polarity means which physical edge is NOT derivable -- the datasheet says "positive/negative
// direction of the tap axis", not "left". Pin these on hardware and record them as MEASURED, exactly
// like ACCEL_X_SIGN / ACCEL_Y_SIGN. If the eye looks the wrong way, flip the sign here, once.
// These mirror ACCEL_X_SIGN / ACCEL_Y_SIGN in main.cpp (measured there: -1 / +1), so both tap axes
// start from the SAME accel-sign convention and the only residual unknown is a single global flip
// of BOTH, not a per-axis error to rediscover independently on the bench. Deliberately NOT hoisted
// into this header -- that refactor is deferred.
constexpr int TAP_X_SIGN = -1;  // hardware-pinned in Task 6; matches ACCEL_X_SIGN = -1
constexpr int TAP_Y_SIGN = 1;   // hardware-pinned in Task 6; matches ACCEL_Y_SIGN = 1

struct TapDir { int dx, dy; };  // -1/0/+1 in SCREEN space, +y down. Both zero = no direction.

// Normalize ONCE, here, the way touchPoll() normalizes CST816S coordinates -- never per consumer.
// Rotation 2 is a whole-image 180 flip, so it negates both screen axes.
inline TapDir tapScreenDir(const ImuTap& t, uint8_t appliedRot) {
  TapDir d{0, 0};
  if      (t.axis == 1) d.dy = t.negative ? -TAP_X_SIGN :  TAP_X_SIGN;
  else if (t.axis == 2) d.dx = t.negative ? -TAP_Y_SIGN :  TAP_Y_SIGN;
  if (appliedRot == 2) { d.dx = -d.dx; d.dy = -d.dy; }
  return d;
}

// --- New-event latch -------------------------------------------------------------------------
// TAP_STATUS is payload, not an event. Gate on the device's status bit and fire on its RISING edge;
// a refractory window alone is a rate limiter and would replay one tap every time it expired.
struct TapLatch { bool prevValid = false; };

inline bool tapLatchEdge(TapLatch& l, bool statusValid) {
  bool fire = statusValid && !l.prevValid;
  l.prevValid = statusValid;
  return fire;
}

// --- Shake -----------------------------------------------------------------------------------
// Deliberately multi-peak: a single spike is what a TAP looks like, and dispatching both off one
// impact makes the eye jitter swallow the gaze. Peaks are counted on SIGNED deviation of |a| from a
// slow EMA crossing +SHAKE_PEAK_G then -SHAKE_PEAK_G (or vice versa) -- sign alternation, not a
// magnitude re-arm band, because a hard alternating shake can hold |dev| above the re-arm threshold
// on every sample and never re-arm a magnitude-hysteresis latch.
struct ShakeDetector {
  float    ema = 1.0f;          // slow EMA of |a| in g -- tracks the resting 1g, not the transients
  int      peaks = 0;
  int8_t   lastSign = 0;        // sign of the last excursion past SHAKE_PEAK_G; alternation = a peak
  uint32_t windowStartMs = 0;
  uint32_t refractoryUntilMs = 0;
  uint32_t suppressUntilMs = 0;
};

constexpr float SHAKE_PEAK_G      = 0.55f;   // |a| - ema, in g, to count as a peak
constexpr int   SHAKE_PEAKS_REQ   = 4;       // a shake is sustained; a tap is one spike
constexpr uint32_t SHAKE_WINDOW_MS     = 700;
constexpr uint32_t SHAKE_REFRACTORY_MS = 900;

inline void shakeSuppress(ShakeDetector& s, uint32_t nowMs, uint32_t forMs) {
  s.suppressUntilMs = nowMs + forMs;
  s.peaks = 0; s.lastSign = 0;
}

inline bool shakeUpdate(ShakeDetector& s, float magG, uint32_t nowMs) {
  s.ema += (magG - s.ema) * 0.05f;
  if ((int32_t)(nowMs - s.suppressUntilMs) < 0) return false;
  float dev = magG - s.ema;   // SIGNED deviation -- direction is what alternates on a real shake

  int sign = dev > SHAKE_PEAK_G ? 1 : (dev < -SHAKE_PEAK_G ? -1 : 0);
  if (sign != 0 && sign != s.lastSign) {                // alternated past the threshold = one peak
    if (s.peaks == 0) s.windowStartMs = nowMs;
    s.peaks++;
  }
  s.lastSign = sign;

  if (s.peaks && nowMs - s.windowStartMs > SHAKE_WINDOW_MS) { s.peaks = 0; s.lastSign = 0; }

  if (s.peaks >= SHAKE_PEAKS_REQ && (int32_t)(nowMs - s.refractoryUntilMs) >= 0) {
    s.peaks = 0; s.lastSign = 0;
    s.refractoryUntilMs = nowMs + SHAKE_REFRACTORY_MS;
    return true;
  }
  return false;
}

// --- Gyro zero-rate bias -----------------------------------------------------------------------
// The QMI8658's gyro reads nonzero at rest, by a per-chip amount the datasheet allows to reach
// +-1 dps = 64 counts at our +-512 dps range (64 LSB/dps). Every consumer INTEGRATES that rate, so
// an uncorrected offset is not noise, it is a permanent term: measured on the Yin-Yang flywheel,
// -1 count halves the idle spin, -22 stops it, -43 reverses it. Three boards on a desk therefore
// spin at three different rates. Capture the resting rate and subtract it.
//
// Rejection matters as much as the average: calibrating during a real rotation would bake that
// rotation in as "rest" and the disc would then spin backwards when put down. A window whose
// spread exceeds GYRO_CAL_SPREAD is discarded and retried.
// ponytail: a board rotating at a PERFECTLY steady rate for the whole window still calibrates its
// own motion away -- inherent to zero-rate calibration, and it re-corrects the moment it rests.
constexpr uint8_t GYRO_CAL_SKIP    = 8;    // ~160ms at the 50Hz button-task poll: CTRL7's gyro
                                           // publishes spin-up zeros for ~100ms after enable
constexpr uint8_t GYRO_CAL_SAMPLES = 16;   // ~320ms of rest per window
constexpr int32_t GYRO_CAL_SPREAD  = 128;  // 2 dps peak-to-peak; resting noise is a few counts

struct GyroBiasCal {
  int16_t bias[3] = {0, 0, 0};
  bool    have    = false;                 // true once a window has been accepted
  uint8_t skip    = GYRO_CAL_SKIP;
  uint8_t n       = 0;
  int32_t sum[3]  = {0, 0, 0};
  int16_t lo[3]   = {0, 0, 0}, hi[3] = {0, 0, 0};
};

inline void gyroBiasArm(GyroBiasCal& c, uint8_t skip = GYRO_CAL_SKIP) {
  c.skip = skip; c.n = 0;
  for (int i = 0; i < 3; i++) { c.sum[i] = 0; c.lo[i] = INT16_MAX; c.hi[i] = INT16_MIN; }
}

// Feed every RAW sample (the bias is measured on uncorrected counts). True on the sample that
// accepts a window; the window re-arms either way, so a rejected one simply retries.
inline bool gyroBiasFeed(GyroBiasCal& c, int16_t gx, int16_t gy, int16_t gz) {
  if (c.skip) { c.skip--; return false; }
  const int16_t s[3] = {gx, gy, gz};
  for (int i = 0; i < 3; i++) {
    c.sum[i] += s[i];
    if (s[i] < c.lo[i]) c.lo[i] = s[i];
    if (s[i] > c.hi[i]) c.hi[i] = s[i];
  }
  if (++c.n < GYRO_CAL_SAMPLES) return false;
  bool still = true;
  for (int i = 0; i < 3; i++) if ((int32_t)c.hi[i] - c.lo[i] > GYRO_CAL_SPREAD) still = false;
  if (still) {
    for (int i = 0; i < 3; i++) c.bias[i] = (int16_t)(c.sum[i] / GYRO_CAL_SAMPLES);
    c.have = true;
  }
  gyroBiasArm(c, 0);   // already spun up -- no skip on a re-arm
  return still;
}

// --- Yin-Yang flywheel -------------------------------------------------------------------------
// Gyro-Z is rotation about the panel normal: literally "someone twisted the disc". Friction decays
// omega toward a nonzero IDLE, not toward zero, so a board with no IMU (gz always 0) sits at the
// reference sketch's constant spin and one code path covers both. IDLE takes the SIGN of the
// current spin so a coast keeps its direction instead of being dragged back through zero.
constexpr int32_t YY_TORQUE_K   = 3;     // gyro counts -> Q8 omega, as gz * K / TORQUE_DIV
constexpr int32_t YY_TORQUE_DIV = 64;
constexpr int32_t YY_IDLE       = 128;   // Q8 omega at rest: 512 frames/rev, ~16.8s at 30.5fps
constexpr int     YY_DAMP_SHIFT = 6;     // friction time constant ~64 frames (~2s)
constexpr int32_t YY_OMEGA_MAX  = 8000;  // ~31 LUT idx/frame; past this the spin aliases into strobing

// Both roundings were `>>` and both were wrong for it, in the same direction: arithmetic shift
// rounds toward -inf, so (-3)>>6 == -1 while 63>>6 == 0. That made the whole step asymmetric.
//   torque: -1 gyro count applied a permanent -1/frame while +21 applied nothing, so resting noise
//   straddling zero RECTIFIED into a steady negative torque. A truncating divide is symmetric.
//   damping: friction decayed toward idle from above (d<0 always stepped) but STALLED approaching
//   from below (|d| < 64 stepped 0), leaving omega parked up to 63 short of idle. Ceil-toward-idle
//   always closes the gap and lands exactly ON idle from either side.
// Together they make the step odd-symmetric: yyFlywheelStep(-w, -gz) == -yyFlywheelStep(w, gz).
// That is the property the tests pin, and it is what makes two boards agree.
inline int32_t yyFlywheelStep(int32_t omega, int32_t gz, bool gyroOk) {
  if (gyroOk) omega += gz * YY_TORQUE_K / YY_TORQUE_DIV;
  const int32_t idle = (omega < 0) ? -YY_IDLE : YY_IDLE;   // coast keeps its direction
  const int32_t d    = idle - omega;
  const int32_t mag  = d < 0 ? -d : d;
  const int32_t step = (mag + (1 << YY_DAMP_SHIFT) - 1) >> YY_DAMP_SHIFT;   // ceil: lands on idle
  omega += d < 0 ? -step : step;
  return omega < -YY_OMEGA_MAX ? -YY_OMEGA_MAX : (omega > YY_OMEGA_MAX ? YY_OMEGA_MAX : omega);
}

// --- Any-motion ------------------------------------------------------------------------------
// Separate from ShakeDetector and NOT optional: pick the unit up gently, or tilt it through 90
// degrees, and |a| stays at ~1g the whole way -- a magnitude test sees nothing. The signal is the
// DIRECTION change of the gravity vector, so track the vector and compare against a slow EMA.
struct MotionDetector { float ex = 0, ey = 0, ez = 0; bool init = false; };

constexpr float MOTION_DELTA_G = 0.05f;   // above ADC noise, far below SHAKE_PEAK_G

inline bool motionUpdate(MotionDetector& m, float ax, float ay, float az) {
  if (!m.init) { m.ex = ax; m.ey = ay; m.ez = az; m.init = true; return false; }
  float dx = ax - m.ex, dy = ay - m.ey, dz = az - m.ez;
  float d2 = dx*dx + dy*dy + dz*dz;
  m.ex += dx * 0.02f; m.ey += dy * 0.02f; m.ez += dz * 0.02f;   // slow: a gradual tilt still outruns it
  return d2 > MOTION_DELTA_G * MOTION_DELTA_G;
}
