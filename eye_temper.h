// eye_temper.h -- the eye's short memory of being handled. Shakes and taps (fed by loop() in the eye
// modes) add up inside a 20 s window; enough of them and the eye turns SCARED (shakes) or ANNOYED
// (taps) for a while, then hands its personality back. Arduino-free so the native suite pins it.
//
// Why taps count in BURSTS: one knock on a shared bench fired 2-5 IMU taps on every board within
// ~5 s, 0.17-1.72 s apart (2026-12-08, 01:37Z). Counted one by one, a single bump of the table
// would annoy every eye on it. Shakes need no such help -- shakeUpdate() wants 4 alternating
// +-0.55 g peaks inside 700 ms, which a knock does not make.
//
// Why a shake OWNS the taps around it: a tap fires first and resets the shake detector for 500 ms
// (main.cpp, shakeSuppress), so a real shake's first impacts arrive as taps and the shake later.
// So a burst only counts as a poke once it closes, and a shake that lands while it is open takes it.
#pragma once
#include <stdint.h>
#include "eye_mood.h"

enum HitKind : uint8_t { HIT_SHAKE, HIT_TAP };

constexpr uint32_t TEMPER_BURST_GAP_MS         = 2000;    // taps closer than this are one burst
constexpr uint32_t TEMPER_SLICE_MS             = 5000;    // a long burst counts once per started 5 s
constexpr uint32_t TEMPER_WINDOW_MS            = 20000;   // a jostle counts this long
constexpr uint32_t TEMPER_SHAKE_OWN_MS         = 2000;    // taps this soon after a shake are the shake's
constexpr uint32_t TEMPER_SCARED_HOLD_MS       = 8000;    // scared until this long after the last hit
constexpr uint32_t TEMPER_JUMPY_MS             = 30000;   // then one shake fewer scares it, this long
constexpr uint32_t TEMPER_ANNOYED_HOLD_MS      = 15000;   // annoyed until this long after the last poke
constexpr uint32_t TEMPER_ANNOYED_HOLD_BOLD_MS = 20000;
constexpr int      TEMPER_SCARED_SHAKES        = 3;       // TIMID: one fewer; jumpy: one fewer again, >= 1
constexpr int      TEMPER_ANNOYED_POKES        = 3;       // every temperament: two knocks never annoy

class EyeTemper {
public:
  void reset(Temperament t) { *this = EyeTemper(); temp_ = t; }

  void hit(HitKind k, uint32_t now) {
    if (state_ == TEMPER_SCARED) lastHit_ = now;              // while scared, any jostle keeps it scared
    if (k == HIT_SHAKE) {
      burstOpen_ = false;                                     // the taps it began with were the shake's
      haveShake_ = true; lastShake_ = now;
      add(HIT_SHAKE, now);
      if (count(HIT_SHAKE, now) >= scaredShakes(now)) enter(TEMPER_SCARED, now);
      return;
    }
    if (haveShake_ && now - lastShake_ < TEMPER_SHAKE_OWN_MS) return;   // the shake's own trailing taps
    if (state_ == TEMPER_ANNOYED) lastPoke_ = now;
    if (burstOpen_ && now - burstLast_ < TEMPER_BURST_GAP_MS) {
      burstLast_ = now;
      while (now - burstStart_ >= TEMPER_SLICE_MS * (sliced_ + 1)) countSlice(now);   // hammering: count as it goes
    } else {
      if (burstOpen_) closeBurst();                           // a stale burst nobody closed yet
      burstOpen_ = true; burstStart_ = burstLast_ = now; sliced_ = 0;
    }
  }

  // Call once a frame: closes a burst 2 s quiet, and ends a mood whose hold ran out.
  TemperState state(uint32_t now) {
    if (burstOpen_ && now - burstLast_ >= TEMPER_BURST_GAP_MS) closeBurst();
    if (state_ == TEMPER_SCARED && now - lastHit_ >= TEMPER_SCARED_HOLD_MS) {
      state_ = TEMPER_NONE; jumpy_ = true; jumpyFrom_ = lastHit_ + TEMPER_SCARED_HOLD_MS;
    } else if (state_ == TEMPER_ANNOYED && now - lastPoke_ >= annoyedHold()) {
      state_ = TEMPER_NONE; exitRoll_ = true;                 // leaves with one eye roll: "fine, whatever"
    }
    return state_;
  }

  bool takeExitRoll() { bool r = exitRoll_; exitRoll_ = false; return r; }   // true once per annoyed exit

  // Petting (finger_gaze.h): ends a scared or annoyed spell at once, with no exit roll, and forgives
  // the jostles it remembers, so the next single knock or shake starts from calm.
  void soothe() { state_ = TEMPER_NONE; jumpy_ = false; burstOpen_ = false; n_ = head_ = 0; }

private:
  struct Jostle { HitKind k; uint32_t t; };
  Jostle ring_[8] = {};                                       // the latest 8 counted jostles; thresholds are <= 3
  int n_ = 0, head_ = 0;
  Temperament temp_ = TEMPER_NORMAL;
  TemperState state_ = TEMPER_NONE;
  bool burstOpen_ = false, haveShake_ = false, jumpy_ = false, exitRoll_ = false;
  uint32_t burstStart_ = 0, burstLast_ = 0, sliced_ = 0, lastShake_ = 0, lastHit_ = 0, lastPoke_ = 0, jumpyFrom_ = 0;

  void add(HitKind k, uint32_t t) { ring_[head_] = {k, t}; head_ = (head_ + 1) % 8; if (n_ < 8) n_++; }
  int count(HitKind k, uint32_t now) const {
    int c = 0;
    for (int i = 0; i < n_; i++) c += ring_[i].k == k && now - ring_[i].t < TEMPER_WINDOW_MS;
    return c;
  }
  int scaredShakes(uint32_t now) const {
    int need = TEMPER_SCARED_SHAKES - (temp_ == TEMPER_TIMID) - (jumpy_ && now - jumpyFrom_ < TEMPER_JUMPY_MS);
    return need < 1 ? 1 : need;
  }
  uint32_t annoyedHold() const { return temp_ == TEMPER_BOLD ? TEMPER_ANNOYED_HOLD_BOLD_MS : TEMPER_ANNOYED_HOLD_MS; }
  // One poke for the burst's next 5 s slice, stamped at the slice's start, counted at `at`.
  void countSlice(uint32_t at) {
    add(HIT_TAP, burstStart_ + TEMPER_SLICE_MS * sliced_++);
    if (state_ == TEMPER_SCARED) return;                      // fright outranks annoyance
    if (state_ == TEMPER_ANNOYED) { lastPoke_ = at; return; }
    if (count(HIT_TAP, at) >= TEMPER_ANNOYED_POKES) enter(TEMPER_ANNOYED, at);
  }
  void closeBurst() { burstOpen_ = false; countSlice(burstLast_ + TEMPER_BURST_GAP_MS); }
  void enter(TemperState s, uint32_t at) {
    state_ = s; n_ = head_ = 0;                               // a fresh episode needs fresh jostles
    if (s == TEMPER_SCARED) lastHit_ = at; else lastPoke_ = at;
  }
};
