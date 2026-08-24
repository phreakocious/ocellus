#pragma once
#include <stdint.h>

// Battery state machine for the LiPo boards. Pure logic, Arduino-free (host-tested in
// [env:native]) -- main.cpp feeds it readBatteryMv() every ~5s and acts on the state:
//   LOW    -> drowsy eye mood + backlight cap + battery splash (entry + every 5 min)
//   CUTOFF -> final splash + powerOff(), protecting the cell from deep discharge
// Spec: docs/superpowers/specs/2026-07-16-low-battery-ui-design.md

enum BattState : uint8_t { BATT_NORMAL, BATT_LOW, BATT_CUTOFF };

constexpr int      BATT_NO_CELL_MV       = 3000;   // below this = floating divider / no divider: feature inert
constexpr int      BATT_LOW_MV           = 3500;   // EMA below -> LOW (~15% left at our ~52mA load)
constexpr int      BATT_NORMAL_MV        = 3600;   // EMA back above -> NORMAL (hysteresis)
constexpr int      BATT_CUTOFF_MV        = 3300;   // raw sample below...
constexpr int      BATT_CUTOFF_SAMPLES   = 3;      // ...this many times consecutively (~15s) -> CUTOFF
constexpr uint32_t BATT_SPLASH_REPEAT_MS = 5 * 60 * 1000;
constexpr int      BATT_USB_ON_MV        = 4150;   // EMA at/above -> charger holds/floats the cell: USB present
constexpr int      BATT_USB_OFF_MV       = 4100;   // EMA back below -> unplugged (the board's own load sags even a full cell under this)
constexpr int      BATT_CHG_STEP_MV      = 40;     // plug I*R step between consecutive ~5s RAW samples (differential:
                                                   // per-unit ADC offset cancels, unlike the absolute latch above).
                                                   // MEASURED 2026-08-04 (batlog ring, full cell): plug step +46 --
                                                   // and full float is the SMALLEST plausible step (taper current;
                                                   // a drained cell steps harder), so 40 catches the worst case with
                                                   // 3x margin over the +/-12 on-battery sample noise. The UNPLUG
                                                   // step measured only -19 at full charge -- this threshold can
                                                   // never see a full-cell unplug; that is BATT_SAG_MV's job (same
                                                   // session: EMA fell 23 in the first 60s window, rest 4164 inside
                                                   // the latch's hysteresis band).
constexpr int      BATT_CHG_HOLD_MV      = 5;      // EMA must climb this much per hold window or the chg flag self-heals
                                                   // off (measured: post-plug EMA climbed +45/window)
constexpr uint32_t BATT_CHG_HOLD_MS      = 60000;
constexpr int      BATT_RISE_MV          = 10;     // EMA climbing this much per window, TWICE running = charging. Catches
constexpr int      BATT_RISE_WINDOWS     = 2;      // the case no step can (boot/reset while already plugged in: the step
                                                   // history is gone). Measured at low SoC: charge climbs ~34mV/min vs
                                                   // +/-6mV sample noise. Two windows is what separates it from cell
                                                   // relaxation after a heavy mode, which climbs once then flattens.
constexpr int      BATT_FLAT_MV          = 4;      // The re-entry rule the three above cannot provide. A charger that has
constexpr int      BATT_FLAT_WINDOWS     = 5;      // TERMINATED holds the cell flat at a resting float that lands INSIDE the
                                                   // 4100/4150 dead band -- too low to re-arm the latch, too high to release
                                                   // it, and far too flat for the step (+40mV) or rise (+10mV/window x2)
                                                   // rules. The termination sag clears usb and NOTHING can set it again, so
                                                   // a unit sitting on USB stops refreshing stayAwakeUsb and deep-sleeps
                                                   // (MEASURED 2026-08-22 on 5AB0168012: stuck at 4136-4144, 4 sleeps in
                                                   // 24h; 5B5F027146 sat in the same band, latched only by history).
                                                   // What still separates the two: a charger holds the cell FLAT
                                                   // (+0.4..+0.6 mV/min, measured on all THREE bench units) while the
                                                   // board's own ~52mA load drags an unpowered cell DOWN (-8.9mV/min
                                                   // sustained, same board same day). FLAT is the signal, and being
                                                   // differential it is immune to the per-unit ADC offset that makes the
                                                   // absolute pair above need calibration.
                                                   // WINDOWS is 5 and must stay >=5: a soft-unplug rest plateau is ALSO
                                                   // flat for ~2 min (relaxation, before discharge takes over) -- see
                                                   // test_usb_soft_unplug_sag_clears_latch_inside_band, whose 2-min
                                                   // plateau passes ONLY because 2 < 5.
                                                   // The rule is gated on ema >= BATT_USB_OFF_MV, and that is NOT a tunable
                                                   // floor: below it the hysteresis rule clears the latch on the very next
                                                   // 5s sample, so setting usb there does not stick -- it FLAPS, taking
                                                   // stayAwakeUsb and the static flush skip with it. Caught on hardware
                                                   // (board C at a simulated 4085, on at the 5th window and off 5s later,
                                                   // forever); pinned by test_flat_rule_never_latches_below_the_off_
                                                   // threshold. An earlier cut used an independent 4050 "floor" and had
                                                   // exactly that bug, so keep this tied to BATT_USB_OFF_MV by name.
                                                   // KNOWN EXPOSURE, judged and accepted: -8.9mV/min was measured in a
                                                   // FLUSHING mode (~52mA). The static-frame flush skip is gated on
                                                   // !usbPowered(), i.e. it is ACTIVE exactly while this rule evaluates, so
                                                   // a battery unit parked in a static mode (slideshow dwell, QR, GIF
                                                   // between frames) draws less and its discharge could read as flat. It
                                                   // self-corrects: a false latch re-enables the flush, current goes back
                                                   // up, the cell falls and the sag rule clears it -- and BATT_CUTOFF_MV
                                                   // guards the cell throughout. Exposure is bounded to 4100..4150.
constexpr int      BATT_SAG_MV           = 15;     // EMA falling this much per window while usb-latched = unplugged: a
                                                   // charger holds the cell FLAT (measured +/-9mV raw noise), so a
                                                   // sustained sag can only mean VBUS is gone -- catches the unit whose
                                                   // full cell rests INSIDE the hysteresis band off-USB (measured 4125)

constexpr int BATT_LOG_N = 64;   // ~5.3 min of 5s samples: covers a full unplug->replug session

struct BatteryMonitor {
  void feed(int mv, uint32_t nowMs);     // one sample; nowMs only anchors the splash cadence
  BattState state() const { return st; }
  bool splashDue(uint32_t nowMs);        // one-shot: true at LOW entry, again every repeat interval while LOW
  bool usbPowered() const { return usb || chg; }   // USB present: absolute latch OR the charge-step detector (see feed)
  bool charging() const { return chg; }      // which half of usbPowered fired (debug screen / bat reply)
  int  emaMv() const { return ema; }         // what the USB latch + LOW threshold actually decide on (debug screen)
  int  prevSampleMv() const { return prevMv; }   // last RAW sample the STEP rules compared against. The `bat`
                                                 // reply's own mv is a fresh ADC read taken at reply time, so it
                                                 // is NOT what the detector saw -- these two fields are the only
                                                 // way to read a step decision from outside (field calibration).
  // Sample ring for the plug/unplug calibration session ({"cmd":"batlog"}): raw + EMA per feed,
  // dumped over serial AFTER replug. An unplugged unit has no serial, so this is the only way to
  // see the transient the STEP/HOLD thresholds guess at. logTotal detects a reboot mid-session
  // (RAM ring: a reset would restart it near zero and the dump would be silently short).
  int      logSize() const { return logTotal < BATT_LOG_N ? (int)logTotal : BATT_LOG_N; }
  uint32_t logCount() const { return logTotal; }
  int  logMvAt(int i) const  { return logMv[idx(i)]; }    // i = 0 oldest .. logSize()-1 newest
  int  logEmaAt(int i) const { return logEma[idx(i)]; }
 private:
  BattState st = BATT_NORMAL;
  int      ema = 0;                      // 0 = unseeded (readBatteryMv already averages 8 ADC reads)
  int      cutRun = 0;                   // consecutive RAW samples under BATT_CUTOFF_MV
  bool     entryPulse = false;
  bool     usb = false;                  // hysteresis-latched ON/OFF threshold pair above
  bool     chg = false;                  // charge-step detector: covers the latch's drained-cell blind window
  int      prevMv = 0;                   // last RAW sample (0 = none yet), for the step delta
  int      slopeMv = 0;                  // EMA at the start of the current hold window
  uint32_t slopeMs = 0;
  bool     slopeArmed = false;           // separate from slopeMs: a first sample at millis()==0 would
                                         // otherwise leave slopeMs falsy and re-anchor forever
  uint8_t  riseRun = 0;                  // consecutive windows the EMA climbed >= BATT_RISE_MV
  uint8_t  flatRun = 0;                  // consecutive windows the EMA did not FALL (see BATT_FLAT_MV)
  uint32_t lastSplashMs = 0;
  uint16_t logMv[BATT_LOG_N] = {};
  uint16_t logEma[BATT_LOG_N] = {};
  uint32_t logTotal = 0;
  int idx(int i) const {                 // ring index of the i-th oldest retained sample
    uint32_t base = logTotal < BATT_LOG_N ? 0 : logTotal - BATT_LOG_N;
    return (int)((base + (uint32_t)i) % BATT_LOG_N);
  }
};
