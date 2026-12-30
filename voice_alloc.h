/* voice_alloc.h - Freestanding voice slot allocation & stealing policy.
 * Shared between wt_engine.h and host unit tests (voice_test.c). */
#ifndef VOICE_ALLOC_H
#define VOICE_ALLOC_H

#include "ferricwt_proto.h"
#include "ramp_core.h"

typedef struct {
  u8  active;
  u8  sustained;
  u8  ch;
  u8  note;
  u8  vel;
  u8  extraAtten;
  u8  curAtten;     /* current effective attenuation: 0=loudest, 255=quietest */
  u8  targetAtten;  /* steady-state attenuation target (polyphony + master) */
  u8  rampState;    /* RAMP_NONE / RAMP_ATTACK / RAMP_RELEASE / RAMP_STEAL */
  u8  rampFromAtten;
  u8  rampDurMs;
  u8  isDrum;
  u32 rampStartMs;
  i16 zonePan;
  u32 sampleRate;
  u8  rootKey;
  i16 tuneCents;
  u32 age;
} HwVoice;

/* Pick a hardware voice slot in [0..count-1]:
 *   1. Re-trigger exact (ch, note) if already active (and not already fading to steal).
 *   2. First inactive slot.
 *   3. Sustained/releasing voice (not in RAMP_STEAL): quietest, tie-break oldest.
 *   4. Active voice (not in RAMP_STEAL): quietest, tie-break oldest.
 *   5. Fallback if all slots are in RAMP_STEAL: quietest, tie-break oldest. */
static u32 voice_select_slot(const HwVoice *v, u32 count, u8 ch, u8 note) {
  for (u32 i = 0; i < count; i++) {
    if (v[i].active && v[i].rampState != RAMP_STEAL &&
        v[i].ch == ch && v[i].note == note)
      return i;
  }
  for (u32 i = 0; i < count; i++) {
    if (!v[i].active)
      return i;
  }

  u32 bestSust = count;
  for (u32 i = 0; i < count; i++) {
    if (!v[i].sustained || v[i].rampState == RAMP_STEAL)
      continue;
    if (bestSust == count ||
        v[i].curAtten > v[bestSust].curAtten ||
        (v[i].curAtten == v[bestSust].curAtten && v[i].age < v[bestSust].age)) {
      bestSust = i;
    }
  }
  if (bestSust < count)
    return bestSust;

  u32 best = count;
  for (u32 i = 0; i < count; i++) {
    if (v[i].rampState == RAMP_STEAL)
      continue;
    if (best == count ||
        v[i].curAtten > v[best].curAtten ||
        (v[i].curAtten == v[best].curAtten && v[i].age < v[best].age)) {
      best = i;
    }
  }
  if (best < count)
    return best;

  best = 0;
  for (u32 i = 1; i < count; i++) {
    if (v[i].curAtten > v[best].curAtten ||
        (v[i].curAtten == v[best].curAtten && v[i].age < v[best].age)) {
      best = i;
    }
  }
  return best;
}

static u32 voice_active_count(const HwVoice *v, u32 count) {
  u32 n = 0;
  for (u32 i = 0; i < count; i++) {
    if (v[i].active) n++;
  }
  return n;
}

/* Polyphony headroom attenuation in 0.25 dB M5451 VOL steps:
 * round(40 * log10(N)) = 10 * log10(N) dB, keeping total RMS constant as
 * active voices scale from 1 (0 dB) up to 30 (+59 steps = -14.75 dB). */
static u8 voice_poly_headroom(u32 activeCount) {
  static const u8 tbl[31] = {
     0,  0, 12, 19, 24, 28, 31, 34, 36, 38,
    40, 42, 43, 45, 46, 47, 48, 49, 50, 51,
    52, 53, 54, 54, 55, 56, 57, 57, 58, 58,
    59
  };
  if (activeCount > 30u) activeCount = 30u;
  return tbl[activeCount];
}

#endif /* VOICE_ALLOC_H */
