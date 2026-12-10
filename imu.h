#pragma once
#include <stdint.h>

// QMI8658 6-axis IMU on the Waveshare ESP32-S3-Touch-LCD-1.28 (shared I2C bus SDA=6/SCL=7).
// Accelerometer drives auto-flip + Fluid gravity; gyro-Z supplies Fluid's spin impulse.

// Same one-shot-probe trap as the CST816S (see TOUCH_PROBE_TRIES). imuPresent latches for the whole
// session and a board that misses it reports zero Wire errors, zero gyrofail and `polls 0/s` forever
// while looking like the healthiest unit on the bench -- CLAUDE.md records 5B5F027146 doing exactly
// this after a reflash, cleared by a plain hard reset. NOT the failure confirmed on 2026-09-06 (that
// one was touch alone, IMU healthy on the same bus); fixed here because it is the same defect.
#ifndef IMU_PROBE_TRIES
#define IMU_PROBE_TRIES 5
#endif

extern bool imuPresent;                 // false if the chip didn't answer (auto-flip then no-ops)
extern uint8_t imuProbeTries;           // attempts imuBegin() actually used; 0 off the Waveshare board

// Shared I2C bus clock. 400 kHz ships; the ~1.27s stall hunt's next experiment runs a board at
// 100000 for 24h to separate a marginal rise-time / pull-up problem (which would care about the
// clock) from a driver bug (which would not). Compile-time on purpose: Wire.setClock() belongs to
// whoever owns the bus, and a runtime knob would need cross-task plumbing to stay inside the
// single-owner rule below. BOTH imuBegin() and touchBegin() must use this -- touchBegin() runs
// second and would otherwise silently put the bus back to 400 kHz.
// It is REPORTED ON THE [tap] LINE because a build flag does NOT change the fw string: without
// that, an experiment arm and a control are indistinguishable in a log.
#ifndef OCELLUS_I2C_HZ
#define OCELLUS_I2C_HZ 400000
#endif

// QMI8658 tap thresholds, in units of 0.001 g^2 (the register's own scale). SEPARATE knobs on
// purpose: 2026-08-18 halved both together (0.2/0.1 -> 0.1/0.05) and sensitivity went DOWN, 92% ->
// ~40%, which is backwards for PeakMagThr alone -- a lower peak bar is more sensitive. The suspect
// is UDMThr, the "quiet" level the engine wants around a candidate strike: lowering it makes quiet
// HARDER to satisfy and rejects more strikes as ambiguous motion. That reading is UNVERIFIED, and
// verifying it needs UDM held while the peak moves alone, which is why these are two defines and
// not one ratio. Reverted in f3d9769; defaults below are the shipping values.
// Both are REPORTED ON THE [tap] LINE: a build flag does not change the fw string, so without it
// four boards on a threshold ladder are indistinguishable in a log.
#ifndef OCELLUS_TAP_PEAK_MG2
#define OCELLUS_TAP_PEAK_MG2 200      // PeakMagThr 0.2 g^2
#endif
#ifndef OCELLUS_TAP_UDM_MG2
#define OCELLUS_TAP_UDM_MG2  100      // UDMThr 0.1 g^2 -- HOLD THIS while moving the peak
#endif

// ONE TASK MAY DRIVE Wire, AND IT IS sensorReadTask. arduino-esp32's TwoWire marks a repeated-start
// sequence in two unsynchronized stores -- `nonStop = true` (Wire.cpp:460) then `nonStopTask = ...`
// (Wire.cpp:462) -- and reads that pair unlocked at Wire.cpp:415. A task switch landing between the
// two stores lets the other task see `nonStop` set with a STALE `nonStopTask` matching itself, so it
// gives away a mutex the first task holds: "assert failed: xQueueGenericSend", reset=4. This panicked
// the ship board about every 5h in the field; reproduced deliberately 2026-08-15 (34m under stress,
// backtrace buttonReadTask -> imuTapPoll -> rd -> beginTransmission, identical to the field capture;
// that task has since been split -- the button half drives no I2C, the sensor half owns the bus).
// So the read_* entry points below are sensorReadTask-only, and loop() uses the imuLatest_* snapshots.
// Enforced: sensorReadTask calls i2cClaim() first, and every Wire transaction in imu.cpp/touch.cpp
// then asserts it runs on that task -- a stray call panics on its first run, not once in ~5h.
// setup() drives the bus freely before the claim.
void i2cClaim();
void i2cAssertOwner();
// Arms the I2C peripheral's own timeout. Called before every Wire transaction, next to
// i2cAssertOwner(): IDF 4.4.7's i2c_hw_fsm_reset() restores the timeout's value but never its
// time_out_en bit (only the bus-timing setter writes that), so the first stall disarms it for good.
// Armed, a hung STOP ends in ~113 ms of awake time (measured at 100 and 400 kHz) instead of the
// driver's 1000-tick floor, ~1.24 s once the frame-gap nap stretches it. The QMI8658 still holds
// SDA after that; the next read frees it.
void i2cArmTimeout();
bool imuBegin();                        // true if QMI8658 found + accel/gyro configured
bool imuReadAccel(int16_t* ax, int16_t* ay, int16_t* az);   // SENSOR TASK ONLY (I2C). raw signed counts, little-endian
bool imuReadGyro(int16_t* gx, int16_t* gy, int16_t* gz);   // SENSOR TASK ONLY (I2C). signed counts, ZERO-RATE CORRECTED
void imuGyroEnable(bool on);            // SENSOR TASK ONLY (I2C). gyro draws ~1mA; sensorReadTask turns it on (animWantsGyro) only for modes that read it
bool imuPowerDown();                    // SENSOR TASK ONLY (I2C). Accel and gyro off for deep sleep; true if read back. imuBegin()'s soft reset undoes it

// The zero-rate offset subtracted from every gyro sample above, in raw counts (64 LSB/dps). Per
// chip, re-measured from each rest window while the gyro is on -- so at rest the corrected rate
// reads ~0 on every board, which is the whole point: consumers integrate it. False until a first
// window has been accepted. Diagnostic only; nothing needs to un-correct a sample.
bool imuGyroBias(int16_t* gx, int16_t* gy, int16_t* gz);

// Snapshots of the last successful read_*, published as a side effect of the calls above. No I2C, so
// these are the ones loop() and the renderers call. Up to one sensor-task tick (20ms) stale, and the
// three axes are not latched as a group -- a reader can straddle two samples. Every consumer
// integrates a rate or thresholds a tilt, so neither matters.
// ponytail: no seqlock -- add one only if a consumer ever needs a coherent xyz triple.
bool imuLatestAccel(int16_t* ax, int16_t* ay, int16_t* az);
bool imuLatestGyro(int16_t* gx, int16_t* gy, int16_t* gz);
uint8_t imuRotation();                  // desired display rotation (0 or 2) from the published gravity, with a dead zone

#include "motion.h"
void imuTapBegin();                     // configure the on-chip tap engine (Waveshare board only)
// true once per physical tap; gated on the device status bit. rawOut, if non-null, receives the
// raw TAP_STATUS byte (0x59) for the event -- sensor-debug screen only, decode logic never needs it.
bool imuTapPoll(ImuTap* out, uint8_t* rawOut = nullptr);
