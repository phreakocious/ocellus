#include <Arduino.h>
#include <Wire.h>
#include <cassert>
#include "imu.h"
#include "soc/i2c_struct.h"

static TaskHandle_t i2cOwner = nullptr;   // null until sensorReadTask claims the bus
void i2cClaim() { i2cOwner = xTaskGetCurrentTaskHandle(); }
void i2cAssertOwner() { assert(!i2cOwner || xTaskGetCurrentTaskHandle() == i2cOwner); }
void i2cArmTimeout() {
#if defined(BOARD_WAVESHARE_128)          // the only board with I2C devices; the C3's i2c_dev_t has no `to`
  I2C0.to.val = (1u << 5) | 21;          // time_out_en | 2^21 cycles; the bus is idle here (one owner)
#endif
}

// Waveshare ESP32-S3-Touch-LCD-1.28: QMI8658 IMU + CST816 touch share I2C on SDA=6 / SCL=7.
// Register map is sequential: CTRL1=0x02, CTRL2=0x03, CTRL3=0x04 ... CTRL7=0x08 (the numbering
// does NOT match the address -- CTRL2 accel config lives at 0x03, not 0x06).
#define IMU_SDA 6
#define IMU_SCL 7

bool imuPresent = false;
uint8_t imuProbeTries = 0;              // defined for every board so the extern resolves; 0 == never probed
static uint8_t imuAddr = 0x6B;   // QMI8658 SA0=high default; 0x6A if strapped low

static bool wr(uint8_t reg, uint8_t val) {
  i2cAssertOwner(); i2cArmTimeout();
  Wire.beginTransmission(imuAddr); Wire.write(reg); Wire.write(val);
  return Wire.endTransmission() == 0;
}
static int rd(uint8_t reg) {
  i2cAssertOwner(); i2cArmTimeout();
  Wire.beginTransmission(imuAddr); Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return -1;
  if (Wire.requestFrom((int)imuAddr, 1) != 1) return -1;
  return Wire.read();
}

bool imuBegin() {
#if !defined(BOARD_WAVESHARE_128)
  return false;   // IMU only on the Waveshare board; elsewhere SDA/SCL 6/7 are the display CS/RST -- don't claim them
#else
  Wire.begin(IMU_SDA, IMU_SCL);
  Wire.setClock(OCELLUS_I2C_HZ);
  // DOES NOT FIX THE 1.27s STALL -- kept because a bounded wait is still right, but do not believe
  // it bounds the failure below. sensorReadTask owns I2C and polls tap/touch/accel every 20ms, so a
  // wedged transaction is dead time for the BUTTON, not just the sensor. MEASURED 2026-08-17, one
  // board of three, 5 events in 3.5h (~1 per 40min), every one an `i2cWriteReadNonStop returned
  // Error 263` (ESP_ERR_TIMEOUT): 1295ms of zero polls at the 50ms default, then 1258/1265/1266/
  // 1273/1281ms with this set to 10. A 23ms spread across five events is a FIXED constant, not a
  // variable wait -- so the ~1.27s lives below the Arduino layer, where _timeOutMillis never
  // reaches. esp32-hal-i2c.c:225 also takes the per-bus mutex at portMAX_DELAY before the timeout
  // applies at all, though with one bus owner that cannot be what is blocking here.
  // Found 2026-12-06: the constant is i2c_master_cmd_begin()'s 1000-tick floor, and the frame-gap
  // nap stretches it (light sleep advances millis but not the tick). What bounds it now is
  // i2cArmTimeout() (imu.h), not this.
  Wire.setTimeOut(10);
  for (imuProbeTries = 1; ; imuProbeTries++) {
    for (uint8_t a : {0x6B, 0x6A}) {        // probe both possible addresses
      imuAddr = a;
      if (rd(0x00) == 0x05) { imuPresent = true; break; }   // WHO_AM_I == 0x05
    }
    if (imuPresent || imuProbeTries >= IMU_PROBE_TRIES) break;
    delay(20);
  }
  if (!imuPresent) return false;
  wr(0x60, 0xB0);   // soft reset -- an ESP32 EN-reset doesn't power-cycle the IMU, so start from a known state
  for (int i = 0; i < 40 && rd(0x4D) != 0x80; i++) delay(5);   // wait for reset-done before configuring
  wr(0x02, 0x40);   // CTRL1: address auto-increment, little-endian, internal osc on
  // CTRL2 (accel ODR/range, reg 0x03) is deliberately left unset here: imuTapBegin() below is
  // unconditional and overwrites it to +/-4g, aODR=5 (250Hz) a few lines down, so a value written
  // here would be dead before anything reads it. No board ever runs the accelerometer at 125Hz.
  wr(0x04, 0x53);   // CTRL3 (gyro): +/-512dps, gODR ~=112Hz -- validated on the Waveshare board
  wr(0x08, 0x01);   // CTRL7: accel only (bit0); the gyro (~1mA) starts disabled -- sensorReadTask
                    // enables it (imuGyroEnable) only for the modes that read it (Yin-Yang, Fluid, debug)
  delay(20);
  int16_t d; for (int i = 0; i < 3; i++) { imuReadAccel(&d, &d, &d); delay(10); }  // flush invalid startup samples
  imuTapBegin();   // tap engine on top of the base accel/gyro config
  return true;
#endif
}

// Published snapshots -- written only by the sensor task (via the read_* calls), read by loop().
// Aligned int16 loads/stores are single instructions on the LX7, so no reader can see a torn axis;
// volatile is here to stop the compiler caching them across a renderer's frame.
static volatile int16_t pubAx = 0, pubAy = 0, pubAz = 0, pubGx = 0, pubGy = 0, pubGz = 0;
static volatile bool    pubAccelOk = false, pubGyroOk = false;

bool imuLatestAccel(int16_t* ax, int16_t* ay, int16_t* az) {
  *ax = pubAx; *ay = pubAy; *az = pubAz;
  return pubAccelOk;
}
bool imuLatestGyro(int16_t* gx, int16_t* gy, int16_t* gz) {
  *gx = pubGx; *gy = pubGy; *gz = pubGz;
  return pubGyroOk;
}

bool imuReadAccel(int16_t* ax, int16_t* ay, int16_t* az) {
  if (!imuPresent) return false;
  i2cAssertOwner(); i2cArmTimeout();
  Wire.beginTransmission(imuAddr); Wire.write(0x35);       // AccX_L, auto-increments through AccZ_H
  if (Wire.endTransmission(false) != 0) { pubAccelOk = false; return false; }
  if (Wire.requestFrom((int)imuAddr, 6) != 6) { pubAccelOk = false; return false; }
  uint8_t b[6]; for (int i = 0; i < 6; i++) b[i] = Wire.read();
  *ax = (int16_t)(b[0] | (b[1] << 8));
  *ay = (int16_t)(b[2] | (b[3] << 8));
  *az = (int16_t)(b[4] | (b[5] << 8));
  pubAx = *ax; pubAy = *ay; pubAz = *az; pubAccelOk = true;
  return true;
}

// Zero-rate offset, re-measured from every rest window while the gyro is on (see GyroBiasCal).
// Button-task-only, same as everything else that touches the sensor.
static GyroBiasCal gCal;

bool imuGyroBias(int16_t* gx, int16_t* gy, int16_t* gz) {
  *gx = gCal.bias[0]; *gy = gCal.bias[1]; *gz = gCal.bias[2];
  return gCal.have;
}

void imuGyroEnable(bool on) {
  if (!on) pubGyroOk = false;   // drop the snapshot: a mode re-entering must not integrate a stale rate
  if (on) gyroBiasArm(gCal);    // skip the spin-up samples below, then re-measure the offset
  if (imuPresent) wr(0x08, on ? 0x03 : 0x01);   // CTRL7: accel always on (auto-flip), gyro bit per mode.
  // First gyro samples after enable are spin-up zeros for ~100ms; both consumers integrate a rate,
  // so a zero start is just "no impulse yet" -- no settling dance needed. The bias window skips
  // them explicitly, though: averaging those zeros in would under-correct a real offset.
  // The bias itself SURVIVES a disable/enable -- it is a property of the chip, not of the mode --
  // so a re-entered mode starts corrected and the fresh window only refines it.
}

// The IMU's supply is not switched, so it runs through deep sleep unless told otherwise: accel-only at
// 250 Hz is 142 uA typ, the gyro ~650 more (datasheet Rev A Tables 15-16). Sensors off is 15 uA typ.
// NOT the 6 uA Power-Down (CTRL1 sensorDisable): measured 2026-12-09, the chip then ignores imuBegin()'s
// soft reset (CTRL1 kept 0x41 across it) and the gyro read full-scale garbage, so no bias window ever
// passed. That state survives every ESP32 reset, and no released imuBegin() leaves it.
bool imuPowerDown() {
  if (!imuPresent) return false;
  wr(0x08, 0x00);   // CTRL7 aEN=gEN=0; imuBegin()'s soft reset is the way back
  return rd(0x08) == 0x00;
}

bool imuReadGyro(int16_t* gx, int16_t* gy, int16_t* gz) {
  if (!imuPresent) return false;
  i2cAssertOwner(); i2cArmTimeout();
  Wire.beginTransmission(imuAddr); Wire.write(0x3B);       // GyrX_L, auto-increments through GyrZ_H
  if (Wire.endTransmission(false) != 0) { pubGyroOk = false; return false; }
  if (Wire.requestFrom((int)imuAddr, 6) != 6) { pubGyroOk = false; return false; }
  uint8_t b[6]; for (int i = 0; i < 6; i++) b[i] = Wire.read();
  const int16_t rx = (int16_t)(b[0] | (b[1] << 8));
  const int16_t ry = (int16_t)(b[2] | (b[3] << 8));
  const int16_t rz = (int16_t)(b[4] | (b[5] << 8));
  gyroBiasFeed(gCal, rx, ry, rz);          // measured on RAW counts, before the correction below
  *gx = (int16_t)(rx - gCal.bias[0]);      // everything downstream sees bias-corrected rates
  *gy = (int16_t)(ry - gCal.bias[1]);
  *gz = (int16_t)(rz - gCal.bias[2]);
  pubGx = *gx; pubGy = *gy; pubGz = *gz; pubGyroOk = true;
  return true;
}

// --- On-chip tap engine (QMI8658C) ---------------------------------------------------------
// VERIFIED PRESENT on this part 2026-08-13 despite the C datasheet's feature list omitting Tap --
// see docs/hardware-esp32-s3-touch-lcd-1.28.md. Registers per the QMI8658A datasheet, which the C
// honours: CTRL8 0x09 (bit0 = tap enable), CTRL9 0x0A, STATUSINT 0x2D (bit7 CmdDone, bit1 tap
// valid), STATUS1 0x2F (bit1 tap), TAP_STATUS 0x59, CAL1_L..CAL4_H 0x0B..0x12.
//
// WARNING: CmdDone is NOT a capability test -- an undefined command (0x7E) returns it too. It only
// tells you the handshake ran.
#if defined(BOARD_WAVESHARE_128)
static bool ctrl9Cmd(uint8_t cmd) {
  if (!wr(0x0A, cmd)) return false;
  bool done = false;
  for (uint32_t t0 = millis(); millis() - t0 < 300; delay(2))
    { int s = rd(0x2D); if (s >= 0 && (s & 0x80)) { done = true; break; } }
  wr(0x0A, 0x00);                                   // CTRL_CMD_ACK -- ends the protocol either way
  for (int i = 0; i < 50; i++) { int s = rd(0x2D); if (s >= 0 && !(s & 0x80)) break; delay(2); }
  return done;
}

static void cal16(uint8_t loReg, uint16_t v) { wr(loReg, (uint8_t)(v & 0xFF)); wr(loReg + 1, (uint8_t)(v >> 8)); }
#endif

void imuTapBegin() {
#if defined(BOARD_WAVESHARE_128)
  if (!imuPresent) return;
  wr(0x08, 0x00);              // CTRL7 aEN=gEN=0 -- 10.3 requires the sensors OFF to configure
  delay(10);
  wr(0x03, 0x15);              // CTRL2: +/-4g, aODR=5 (250Hz); 10.4 wants >200Hz for tap

  // Each parameter set is a COMPLETE CTRL9 transaction. Loading set 2's CAL registers before
  // acknowledging set 1 risks the second command reporting complete without being applied.
  wr(0x0B, 10); wr(0x0C, 0);   // PeakWindow (datasheet's 20 @500Hz, halved for 250Hz), Priority X>Y>Z
  cal16(0x0D, 25);             // TapWindow  (50 @500Hz)
  cal16(0x0F, 125);            // DTapWindow (250 @500Hz). Tried 30 (120ms) on a hypothesis that
                               // double-tap arbitration was deferring single-tap reports -- NO measured
                               // improvement, and it gave up double-tap (which DOES work here: a TAP_NUM=2
                               // was observed 2026-08-13). Reverted.
  wr(0x12, 0x01);              // CAL4_H = 0x01 marks the first set
  bool set1Ok = ctrl9Cmd(0x0C);   // CTRL_CMD_CONFIGURE_TAP -- polls CmdDone and ACKs before returning

  wr(0x0B, 8); wr(0x0C, 32);   // Alpha 0.0625, Gamma 0.25 (7-bit fraction, x128)
  cal16(0x0D, OCELLUS_TAP_PEAK_MG2);   // PeakMagThr, default 0.2 g^2 -- QUARTER of the datasheet's 0.8 example, halved twice.
                               // Encoding is 1000 counts per g^2 (the datasheet's 0.8 example is 0x0320).
                               // MEASURED 2026-08-13, serial [tap] telemetry, cased ship board:
                               //   0.8 g^2 -> only hard taps reported at all, soft ones produced no event.
                               //   0.4 g^2 -> 15 deliberate HARD rim/face taps produced 6 events (40%), and
                               //     4 of the 6 came back axis 3 (Z) instead of the in-plane axis actually
                               //     struck. axis 1 never fired once, in that run or a 90s run before it.
                               // MEASURED 2026-08-18, unit 5AB0168012, board hanging VERTICALLY, deliberate
                               // side taps >=1.5s apart (orientation matters and must be stated -- see below):
                               //   0.2 g^2 -> 11 events from 12 taps (92%).
                               //   0.1 g^2 -> 16 events from ~40 taps (~40%). WORSE, and that is why this
                               //     line is back at 0.2 after a day at 0.1.
                               // 0.1 losing is backwards for PeakMagThr alone -- a lower peak bar is MORE
                               // sensitive. The suspect is that UDMThr was halved WITH it to hold the 0.5
                               // ratio: if UDM is the "quiet" level the engine wants around a candidate
                               // strike, lowering it makes quiet HARDER to satisfy and rejects more strikes
                               // as ambiguous motion, so the pair moves against itself. UNVERIFIED. A clean
                               // test of PeakMagThr holds UDMThr at 0.1 and moves this alone -- do not halve
                               // them together again without measuring both ways.
                               // The wrong-axis half is UNRESOLVED and the numbers above must not be read as
                               // bearing on it: the Z fraction swung 25%-83% between CONSECUTIVE passes in an
                               // identical condition (2026-08-18, same board, same threshold, same vertical
                               // orientation, minutes apart). Pass-to-pass scatter at n=6 exceeds every effect
                               // size anyone has quoted here, including a flat-vs-vertical difference that was
                               // claimed from 1/6 vs 5/6 and then retracted the same hour. Nothing under ~40
                               // taps in ONE condition can speak to axis at all.
                               // The standing theory remains: priority is X>Y>Z (CAL1_H above), so Z wins only
                               // when X and Y are BOTH under PeakMagThr -- a rim strike dumps most of its force
                               // through the glass and the in-plane remainder may not clear the bar.
                               // valid == fire on every window across SIX captures now (9/9, 10/10, 0/0 added
                               // 2026-08-18), so none of the loss is ours: it is the engine's sensitivity.
                               // Do NOT reconstruct a tap count from TAP_NUM: summing it over two 6-tap passes
                               // gave 7 and 8 against 6 real strikes. It reports doubles that did not happen.
                               // Also budget for a BACKGROUND event rate: three boards idle on a bench logged
                               // roughly one spurious tap per 4 min with nobody touching them.
  cal16(0x0F, OCELLUS_TAP_UDM_MG2);    // UDMThr, default 0.1 g^2 -- tracks PeakMagThr at the datasheet's original 0.5 ratio.
                               // "Quiet" has to stay below the peak threshold or the two are incoherent.
  wr(0x12, 0x02);              // CAL4_H = 0x02 marks the second set
  bool set2Ok = ctrl9Cmd(0x0C);

  // A timed-out handshake here means the engine gets enabled below on stale/unconfigured
  // calibration with no other symptom -- this is the one place that failure is observable.
  if (!set1Ok || !set2Ok)
    Serial.printf("[imu] tap config handshake failed: set1=%d set2=%d\n", set1Ok, set2Ok);

  wr(0x08, 0x01);              // accel back on
  wr(0x09, 0x01);              // CTRL8.bit0 = enable tap engine
#endif
}

// TEMP INSTRUMENTATION -- REVERT ME: why do taps go missing for seconds at a time?
// g_dbgGapMax is the one that settles the argument: sensorReadTask asks for a 20ms cadence, but it
// cannot run at all during loop()'s frame-gap esp_light_sleep_start(). If the nap is starving the
// poller this reads well above 20; if it doesn't, the nap is exonerated and the loss is at the chip.
volatile uint32_t g_dbgPolls = 0, g_dbgValid = 0, g_dbgFire = 0, g_dbgStuck = 0, g_dbgRdFail = 0,
                  g_dbgGapMax = 0;

bool imuTapPoll(ImuTap* out, uint8_t* rawOut) {
  static TapLatch latch;
  static uint32_t validSinceMs = 0;                   // fix for a level-held status bit, see below
  if (!imuPresent) return false;
  uint32_t now = millis();                            // taken BEFORE the I2C read: the gap we care about
                                                       // is scheduler cadence, not read duration
  { static uint32_t lastPollMs = 0;                   // TEMP
    if (lastPollMs && now - lastPollMs > g_dbgGapMax) g_dbgGapMax = now - lastPollMs;
    lastPollMs = now; }
  g_dbgPolls++;                                       // TEMP
  int st = rd(0x2F);                                  // STATUS1: bit1 = tap event -- UNVERIFIED on
                                                       // hardware; pending a bench check against the
                                                       // STATUSINT (0x2D) bit1 alternative (see
                                                       // task-3-report.md, "Unresolved question")
  if (st < 0) { g_dbgRdFail++; return false; }        // a failed read is a non-event, NOT "bit clear" --
                                                       // folding it into valid=false would drop prevValid
                                                       // and double-fire on the next genuinely-set read
  bool valid = (st & 0x02) != 0;
  if (valid) g_dbgValid++;                            // TEMP

  // Hedge: if STATUS1 bit1 turns out to be level-held rather than cleared-on-read, the edge latch
  // below fires exactly once and then goes silent forever -- a silent dead feature ("tap worked at
  // first, then stopped"). If it reads continuously true for >1s, force the latch to re-arm so a
  // stuck bit degrades to a rate-limited ~1/s repeat instead of nothing.
  if (valid) {
    if (!validSinceMs) validSinceMs = now;
    else if (now - validSinceMs > 1000) { latch.prevValid = false; validSinceMs = now; g_dbgStuck++; }  // TEMP
  } else {
    validSinceMs = 0;
  }

  if (!tapLatchEdge(latch, valid)) return false;      // rising edge only: payload is retained
  g_dbgFire++;                                        // TEMP
  int raw = rd(0x59);                                 // TAP_STATUS -- read only once it is valid
  if (raw < 0) return false;
  if (rawOut) *rawOut = (uint8_t)raw;
  *out = tapDecode((uint8_t)raw);
  return out->num != 0;
}

uint8_t imuRotation() {
  // Screen-vertical axis on this board is accel X (measured): upright ~ +1g, inverted ~ -1g.
  // Dead zone: when the board is flat/tilted-away the in-plane pull is weak -> hold the last decision
  // instead of flickering. Below ~0.5g we can't tell up from down, so keep `rot`.
  static uint8_t rot = 0;
  int16_t ax, ay, az;
  if (!imuLatestAccel(&ax, &ay, &az)) return rot;   // snapshot, not I2C: this runs in loop()
  const int16_t TH = 4000;                 // ~0.5g of the 8192 counts/g at +/-4g
  if (ax >  TH) rot = 2;                    // accel +X = board held one way -> 180 so the eye reads upright
  else if (ax < -TH) rot = 0;              // accel -X = the other way -> no flip
  return rot;
}
