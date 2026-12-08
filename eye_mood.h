// eye_mood.h -- the eye's moods: which personality a unit's eye theme gets, how jumpy that
// personality is, and the reactive override. Arduino-free so the native suite pins the pick.
#pragma once
#include <stdint.h>
#include <string.h>

// The first four keep their v1.1 values. SCARED and ANNOYED are never picked: only EyeTemper
// (eye_temper.h) puts them on screen, through resolveMood().
enum EyeMood : uint8_t { MOOD_CALM, MOOD_CURIOUS, MOOD_SKEPTICAL, MOOD_DROWSY,
                         MOOD_SUSPICIOUS, MOOD_CHEERFUL, MOOD_SHY, MOOD_DREAMY,
                         MOOD_SCARED, MOOD_ANNOYED, MOOD_COUNT };
enum Temperament : uint8_t { TEMPER_NORMAL, TEMPER_TIMID, TEMPER_BOLD };
enum TemperState : uint8_t { TEMPER_NONE, TEMPER_SCARED, TEMPER_ANNOYED };

// h = eyePersonalityHash(theme), per unit AND theme. About a third of hashes (an independent byte)
// get one of the four newer personalities; the rest keep exactly the v1.1 pick, so an existing
// unit's eye theme changes character only if its hash lands in that third.
inline EyeMood pickPersonality(uint32_t h, uint8_t theme) {
  if (((h >> 8) % 100) < 34) {
    switch (theme) {
      case 1: case 10: case 12: case 8: return MOOD_SUSPICIOUS;   // alert eyes; Box's slabs are flat already
      case 3: case 7:                   return MOOD_DREAMY;       // breathe/void linger
      default: {
        static const EyeMood kNew[4] = {MOOD_SUSPICIOUS, MOOD_CHEERFUL, MOOD_SHY, MOOD_DREAMY};
        return kNew[(h >> 16) % 4];
      }
    }
  }
  switch (theme) {
    case 1: case 10: case 12: return (h & 1) ? MOOD_CURIOUS : MOOD_SKEPTICAL; // glitchy/noisy eyes feel alert
    case 3: case 7:           return (h & 3) ? MOOD_CALM : MOOD_DROWSY;       // breathe/void can linger
    case 8:                   return (h & 1) ? MOOD_SKEPTICAL : MOOD_CALM;    // box eye stays a little mechanical
    default: {
      int r = h % 100;
      if (r < 42) return MOOD_CALM;
      if (r < 68) return MOOD_CURIOUS;
      if (r < 86) return MOOD_SKEPTICAL;
      return MOOD_DROWSY;
    }
  }
}

// Timid personalities scare sooner; bold ones stay annoyed longer (eye_temper.h).
inline Temperament temperamentOf(EyeMood m) {
  switch (m) {
    case MOOD_SHY: case MOOD_DROWSY: case MOOD_DREAMY:  return TEMPER_TIMID;
    case MOOD_SKEPTICAL: case MOOD_SUSPICIOUS:          return TEMPER_BOLD;
    default:                                            return TEMPER_NORMAL;
  }
}

// A reactive mood beats any base, the low-battery DROWSY included, and hands the base back after.
inline EyeMood resolveMood(EyeMood base, TemperState s) {
  return s == TEMPER_SCARED ? MOOD_SCARED : s == TEMPER_ANNOYED ? MOOD_ANNOYED : base;
}

static const char* const kMoodNames[MOOD_COUNT] = {"calm", "curious", "skeptical", "drowsy", "suspicious",
                                                   "cheerful", "shy", "dreamy", "scared", "annoyed"};
inline const char* moodName(EyeMood m) { return m < MOOD_COUNT ? kMoodNames[m] : "?"; }

// -1 if no mood name occurs in s. A substring match, so the whole bench line can be passed:
// no name occurs inside another or inside the command's own keys.
inline int moodFromName(const char* s) {
  for (int m = 0; m < MOOD_COUNT; m++) if (strstr(s, kMoodNames[m])) return m;
  return -1;
}
