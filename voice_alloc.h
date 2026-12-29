/* voice_alloc.h - Freestanding voice slot allocation & stealing policy.
 * Shared between wt_engine.h and host unit tests (voice_test.c). */
#ifndef VOICE_ALLOC_H
#define VOICE_ALLOC_H

#include "ferricwt_proto.h"

typedef struct {
  u8  active;
  u8  sustained;
  u8  ch;
  u8  note;
  u8  vel;
  u8  extraAtten;
  u8  curAtten;     /* current effective attenuation: 0=loudest, 255=quietest */
  i16 zonePan;
  u32 sampleRate;
  u8  rootKey;
  i16 tuneCents;
  u32 age;
} HwVoice;

/* Pick a hardware voice slot in [0..count-1]:
 *   1. Re-trigger exact (ch, note) if already active.
 *   2. First inactive slot.
 *   3. Sustained/releasing voice: quietest (highest curAtten), tie-break oldest.
 *   4. Active voice: quietest (highest curAtten), tie-break oldest. */
static u32 voice_select_slot(const HwVoice *v, u32 count, u8 ch, u8 note) {
  for (u32 i = 0; i < count; i++) {
    if (v[i].active && v[i].ch == ch && v[i].note == note)
      return i;
  }
  for (u32 i = 0; i < count; i++) {
    if (!v[i].active)
      return i;
  }

  u32 bestSust = count;
  for (u32 i = 0; i < count; i++) {
    if (!v[i].sustained)
      continue;
    if (bestSust == count ||
        v[i].curAtten > v[bestSust].curAtten ||
        (v[i].curAtten == v[bestSust].curAtten && v[i].age < v[bestSust].age)) {
      bestSust = i;
    }
  }
  if (bestSust < count)
    return bestSust;

  u32 best = 0;
  for (u32 i = 1; i < count; i++) {
    if (v[i].curAtten > v[best].curAtten ||
        (v[i].curAtten == v[best].curAtten && v[i].age < v[best].age)) {
      best = i;
    }
  }
  return best;
}

#endif /* VOICE_ALLOC_H */
