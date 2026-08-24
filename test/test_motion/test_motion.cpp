#include <unity.h>
#include "motion.h"

// Raw TAP_STATUS bytes actually observed on the ship board 2026-08-13.
void test_tap_decode_real_hardware_bytes() {
  ImuTap x = tapDecode(0x11);
  TEST_ASSERT_EQUAL_UINT8(1, x.axis); TEST_ASSERT_FALSE(x.negative); TEST_ASSERT_EQUAL_UINT8(1, x.num);
  ImuTap y = tapDecode(0x21);
  TEST_ASSERT_EQUAL_UINT8(2, y.axis); TEST_ASSERT_FALSE(y.negative);
  ImuTap z = tapDecode(0x31);
  TEST_ASSERT_EQUAL_UINT8(3, z.axis); TEST_ASSERT_FALSE(z.negative);
  ImuTap zneg = tapDecode(0xB1);
  TEST_ASSERT_EQUAL_UINT8(3, zneg.axis); TEST_ASSERT_TRUE(zneg.negative);
  ImuTap none = tapDecode(0x00);
  TEST_ASSERT_EQUAL_UINT8(0, none.num);
}

// Eyes auto-flip (animWantsFlip), so a board edge is not a screen edge.
void test_tap_direction_flips_with_panel_rotation() {
  ImuTap left = tapDecode(0x21);            // axis 2 = screen-horizontal (TAP_Y_SIGN)
  TapDir a = tapScreenDir(left, 0);
  TapDir b = tapScreenDir(left, 2);
  TEST_ASSERT_EQUAL_INT(-a.dx, b.dx);
  TEST_ASSERT_EQUAL_INT(-a.dy, b.dy);
  TEST_ASSERT_NOT_EQUAL(0, a.dx);           // horizontal tap must produce a horizontal look
  TEST_ASSERT_EQUAL_INT(0, a.dy);
}

// Axis 1 (screen-vertical) is TAP_X_SIGN's axis -- the one whose sign was just flipped to match
// ACCEL_X_SIGN. Only axis 2 was covered above; cover the other tap axis through the same rotation flip.
void test_tap_direction_flips_with_panel_rotation_axis1() {
  ImuTap up = tapDecode(0x11);              // axis 1 = screen-vertical (TAP_X_SIGN)
  TapDir a = tapScreenDir(up, 0);
  TapDir b = tapScreenDir(up, 2);
  TEST_ASSERT_EQUAL_INT(-a.dx, b.dx);
  TEST_ASSERT_EQUAL_INT(-a.dy, b.dy);
  TEST_ASSERT_NOT_EQUAL(0, a.dy);           // vertical tap must produce a vertical look
  TEST_ASSERT_EQUAL_INT(0, a.dx);
}

// Axis 3 is the glass or the back: no direction to look, so the eye startles instead.
void test_tap_on_face_has_no_direction() {
  TapDir d = tapScreenDir(tapDecode(0x31), 0);
  TEST_ASSERT_EQUAL_INT(0, d.dx);
  TEST_ASSERT_EQUAL_INT(0, d.dy);
}

// TAP_STATUS is event PAYLOAD and retains its value. The new-event signal is the status bit, so one
// physical tap must report exactly once no matter how often we poll while the payload still reads.
void test_one_event_reports_exactly_once() {
  TapLatch l{};
  int fires = 0;
  for (int i = 0; i < 10; i++) if (tapLatchEdge(l, true)) fires++;   // bit stays set, payload retained
  TEST_ASSERT_EQUAL_INT(1, fires);
  for (int i = 0; i < 10; i++) tapLatchEdge(l, false);               // bit clears
  if (tapLatchEdge(l, true)) fires++;                                // genuinely new event
  TEST_ASSERT_EQUAL_INT(2, fires);
}

static bool feedShake(ShakeDetector& s, uint32_t& t, float mag, int samples, uint32_t stepMs) {
  bool fired = false;
  for (int i = 0; i < samples; i++) { if (shakeUpdate(s, mag, t)) fired = true; t += stepMs; }
  return fired;
}

// The firmware samples motion every OTHER buttonReadTask tick (~20ms), not the 34ms every test below
// used to step. Both cadences get covered because neither is a superset of the other: a 700ms shake
// window holds ~35 samples at 20ms vs ~21 at 34ms (20ms is MORE permissive on peak count), while the
// EMA's fixed per-sample alpha (0.05, i.e. ~20 samples to settle) gives a real time constant of ~400ms
// at 20ms/sample vs ~680ms at 34ms/sample (20ms is LESS permissive there). See shakeUpdate in motion.h.
static void shakeNeedsMultiplePeaks(uint32_t stepMs) {
  ShakeDetector s{}; uint32_t t = 1000;
  feedShake(s, t, 1.0f, 30, stepMs);                          // settle the EMA at rest
  bool fired = false;
  for (int i = 0; i < 12; i++) {                              // alternating hard peaks = a real shake
    if (shakeUpdate(s, (i % 2) ? 2.6f : 0.2f, t)) fired = true;
    t += stepMs;
  }
  TEST_ASSERT_TRUE(fired);
}
void test_shake_needs_multiple_peaks_20ms() { shakeNeedsMultiplePeaks(20); }
void test_shake_needs_multiple_peaks_34ms() { shakeNeedsMultiplePeaks(34); }

static void steadyCarryDoesNotShake(uint32_t stepMs) {
  ShakeDetector s{}; uint32_t t = 1000;
  feedShake(s, t, 1.0f, 30, stepMs);
  bool fired = false;
  for (int i = 0; i < 60; i++) {                              // gentle walking-about wobble
    if (shakeUpdate(s, 1.0f + ((i % 3) - 1) * 0.05f, t)) fired = true;
    t += stepMs;
  }
  TEST_ASSERT_FALSE(fired);
}
void test_steady_carry_does_not_shake_20ms() { steadyCarryDoesNotShake(20); }
void test_steady_carry_does_not_shake_34ms() { steadyCarryDoesNotShake(34); }

// A tap IS a high-energy transient. Without this, one edge tap dispatches shake as well, and in eye
// modes isJittering (main.cpp:4039) overwrites curX/curY with randoms, swallowing the gaze it
// collided with.
static void singleTapSpikeDoesNotShake(uint32_t stepMs) {
  ShakeDetector s{}; uint32_t t = 1000;
  feedShake(s, t, 1.0f, 30, stepMs);
  bool fired = shakeUpdate(s, 3.0f, t); t += stepMs;          // one isolated spike
  for (int i = 0; i < 20; i++) { if (shakeUpdate(s, 1.0f, t)) fired = true; t += stepMs; }
  TEST_ASSERT_FALSE(fired);
}
void test_single_tap_spike_does_not_shake_20ms() { singleTapSpikeDoesNotShake(20); }
void test_single_tap_spike_does_not_shake_34ms() { singleTapSpikeDoesNotShake(34); }

static void shakeSuppressedAfterTap(uint32_t stepMs) {
  ShakeDetector s{}; uint32_t t = 1000;
  feedShake(s, t, 1.0f, 30, stepMs);
  shakeSuppress(s, t, 400);
  bool fired = false;
  for (int i = 0; i < 10; i++) { if (shakeUpdate(s, (i % 2) ? 2.6f : 0.2f, t)) fired = true; t += stepMs; }
  TEST_ASSERT_FALSE(fired);
}
void test_shake_suppressed_after_tap_20ms() { shakeSuppressedAfterTap(20); }
void test_shake_suppressed_after_tap_34ms() { shakeSuppressedAfterTap(34); }

// The suppression window in the test above never lapses (10 * 34ms = 340ms < the 400ms window), so it
// never exercises expiry. Shake after the window ends must fire like any other shake.
void test_shake_fires_after_suppression_expires() {
  ShakeDetector s{}; uint32_t t = 1000;
  feedShake(s, t, 1.0f, 30, 34);
  shakeSuppress(s, t, 400);
  t += 401;                                                   // suppression window has lapsed
  bool fired = false;
  for (int i = 0; i < 12; i++) {
    if (shakeUpdate(s, (i % 2) ? 2.6f : 0.2f, t)) fired = true;
    t += 34;
  }
  TEST_ASSERT_TRUE(fired);
}

// The case a magnitude EMA is structurally blind to: |a| stays at 1g through the entire tilt.
void test_slow_tilt_counts_as_activity() {
  MotionDetector m{}; bool fired = false;
  for (int i = 0; i < 40; i++) motionUpdate(m, 0.0f, 1.0f, 0.0f);         // at rest, one orientation
  for (int i = 0; i <= 20; i++) {                                        // tilt 90 degrees, slowly
    float f = i / 20.0f;
    if (motionUpdate(m, f, 1.0f - f, 0.0f)) fired = true;
  }
  TEST_ASSERT_TRUE(fired);
}

void test_stationary_noise_is_not_activity() {
  MotionDetector m{}; bool fired = false;
  for (int i = 0; i < 40; i++) motionUpdate(m, 0.0f, 1.0f, 0.0f);
  for (int i = 0; i < 100; i++)
    if (motionUpdate(m, ((i % 3) - 1) * 0.004f, 1.0f + ((i % 5) - 2) * 0.003f, 0.0f)) fired = true;
  TEST_ASSERT_FALSE(fired);
}

// --- Gyro bias + flywheel ----------------------------------------------------------------------

static int32_t settle(int32_t gz, int frames = 4000) {
  int32_t omega = YY_IDLE;
  for (int i = 0; i < frames; i++) omega = yyFlywheelStep(omega, gz, true);
  return omega;
}

// THE BUG, pinned. With the torque term as `(gz * 3) >> 6`, arithmetic shift rounded -3 to -1 while
// +63 rounded to 0: a single count of NEGATIVE offset settled omega at 65 (half speed) and +21
// counts changed nothing. Both directions must now be inert inside the +-21 quantum, and equal
// magnitudes must produce equal-and-opposite results outside it.
void test_flywheel_small_offsets_are_symmetric() {
  TEST_ASSERT_EQUAL_INT32(YY_IDLE, settle(0));
  TEST_ASSERT_EQUAL_INT32(YY_IDLE, settle(-1));    // was 65 before the fix
  TEST_ASSERT_EQUAL_INT32(YY_IDLE, settle(+1));
  TEST_ASSERT_EQUAL_INT32(YY_IDLE, settle(-21));   // was 65
  TEST_ASSERT_EQUAL_INT32(YY_IDLE, settle(+21));
  TEST_ASSERT_EQUAL_INT32(-settle(+64), settle(-64));
  TEST_ASSERT_EQUAL_INT32(-settle(+512), settle(-512));
}

// A real twist must still spin it, and hard enough must still clamp.
void test_flywheel_real_rotation_still_drives_it() {
  TEST_ASSERT_TRUE(settle(+512) > YY_IDLE * 4);
  TEST_ASSERT_TRUE(settle(-512) < 0);              // sustained reverse rate spins it backwards
  TEST_ASSERT_EQUAL_INT32(YY_OMEGA_MAX, settle(+20000));
  TEST_ASSERT_EQUAL_INT32(-YY_OMEGA_MAX, settle(-20000));
}

// No IMU (every board but the Waveshare): gz never arrives, omega must hold the reference spin.
void test_flywheel_without_gyro_holds_idle() {
  int32_t omega = YY_IDLE;
  for (int i = 0; i < 1000; i++) omega = yyFlywheelStep(omega, 9999, false);
  TEST_ASSERT_EQUAL_INT32(YY_IDLE, omega);
}

static void feedN(GyroBiasCal& c, int n, int16_t gx, int16_t gy, int16_t gz) {
  for (int i = 0; i < n; i++) gyroBiasFeed(c, gx, gy, gz);
}

void test_bias_captures_resting_offset_after_spinup() {
  GyroBiasCal c;
  feedN(c, GYRO_CAL_SKIP, 0, 0, 0);                       // spin-up zeros must not enter the average
  TEST_ASSERT_FALSE(c.have);
  feedN(c, GYRO_CAL_SAMPLES - 1, 7, -3, 40);
  TEST_ASSERT_FALSE(c.have);                              // window not full yet
  TEST_ASSERT_TRUE(gyroBiasFeed(c, 7, -3, 40));           // last sample accepts it
  TEST_ASSERT_TRUE(c.have);
  TEST_ASSERT_EQUAL_INT16(7,  c.bias[0]);
  TEST_ASSERT_EQUAL_INT16(-3, c.bias[1]);
  TEST_ASSERT_EQUAL_INT16(40, c.bias[2]);
}

// Calibrating mid-rotation would bake the rotation in as "rest" -- the disc would then spin
// backwards once put down. A window wider than GYRO_CAL_SPREAD must be thrown away.
void test_bias_rejects_a_window_the_board_moved_in() {
  GyroBiasCal c;
  feedN(c, GYRO_CAL_SKIP, 0, 0, 0);
  for (int i = 0; i < GYRO_CAL_SAMPLES; i++)
    gyroBiasFeed(c, 0, 0, (int16_t)(i * 400));            // a real twist, spread far past 128
  TEST_ASSERT_FALSE(c.have);
  TEST_ASSERT_EQUAL_INT16(0, c.bias[2]);                  // untouched, not averaged
  feedN(c, GYRO_CAL_SAMPLES, 0, 0, 55);                   // retried immediately, no second spin-up skip
  TEST_ASSERT_TRUE(c.have);
  TEST_ASSERT_EQUAL_INT16(55, c.bias[2]);
}

// Resting noise straddling zero is what used to rectify into a permanent negative torque. Corrected
// samples must average out instead: the flywheel sees them and stays at idle.
void test_bias_corrected_noise_leaves_the_spin_at_idle() {
  GyroBiasCal c;
  const int16_t NOISE[8] = { 41, 38, 43, 39, 42, 37, 40, 40 };   // true offset 40, +-3 counts
  feedN(c, GYRO_CAL_SKIP, 0, 0, 0);
  for (int i = 0; i < GYRO_CAL_SAMPLES; i++) gyroBiasFeed(c, 0, 0, NOISE[i % 8]);
  TEST_ASSERT_TRUE(c.have);
  TEST_ASSERT_EQUAL_INT16(40, c.bias[2]);
  int32_t omega = YY_IDLE;
  for (int i = 0; i < 2000; i++)
    omega = yyFlywheelStep(omega, NOISE[i % 8] - c.bias[2], true);
  TEST_ASSERT_EQUAL_INT32(YY_IDLE, omega);                // uncorrected this settles at 191
}

void setUp() {} void tearDown() {}
int main() { UNITY_BEGIN();
  RUN_TEST(test_tap_decode_real_hardware_bytes);
  RUN_TEST(test_tap_direction_flips_with_panel_rotation);
  RUN_TEST(test_tap_direction_flips_with_panel_rotation_axis1);
  RUN_TEST(test_tap_on_face_has_no_direction);
  RUN_TEST(test_one_event_reports_exactly_once);
  RUN_TEST(test_shake_needs_multiple_peaks_20ms);
  RUN_TEST(test_shake_needs_multiple_peaks_34ms);
  RUN_TEST(test_steady_carry_does_not_shake_20ms);
  RUN_TEST(test_steady_carry_does_not_shake_34ms);
  RUN_TEST(test_single_tap_spike_does_not_shake_20ms);
  RUN_TEST(test_single_tap_spike_does_not_shake_34ms);
  RUN_TEST(test_shake_suppressed_after_tap_20ms);
  RUN_TEST(test_shake_suppressed_after_tap_34ms);
  RUN_TEST(test_shake_fires_after_suppression_expires);
  RUN_TEST(test_slow_tilt_counts_as_activity);
  RUN_TEST(test_stationary_noise_is_not_activity);
  RUN_TEST(test_flywheel_small_offsets_are_symmetric);
  RUN_TEST(test_flywheel_real_rotation_still_drives_it);
  RUN_TEST(test_flywheel_without_gyro_holds_idle);
  RUN_TEST(test_bias_captures_resting_offset_after_spinup);
  RUN_TEST(test_bias_rejects_a_window_the_board_moved_in);
  RUN_TEST(test_bias_corrected_noise_leaves_the_spin_at_idle);
  return UNITY_END(); }
