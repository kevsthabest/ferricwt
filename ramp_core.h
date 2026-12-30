/* ramp_core.h - Freestanding host-side voice transition ramp math.
 * Shapes attack, release, and steal fade-outs via M5451 volAtten (0.25 dB/step)
 * so linear attenuation steps produce smooth exponential amplitude ramps
 * without touching FERRICWT.VXD or hardware EBUF state. */
#ifndef RAMP_CORE_H
#define RAMP_CORE_H
#include "ferricwt_proto.h"

enum {
  RAMP_NONE    = 0,
  RAMP_ATTACK  = 1, /* 255 -> targetAtten over rampDurMs */
  RAMP_RELEASE = 2, /* rampFromAtten -> 255 over rampDurMs, then VOICE_OFF */
  RAMP_STEAL   = 3  /* rampFromAtten -> 255 over rampDurMs, then commit pending */
};

#define RAMP_MUTE_ATTEN        255u
#define RAMP_SILENT_THRESH     245u /* >= -61.25 dB: already inaudible */

/* Per-class transition durations (ms):
 * - Looping melodic starts at relLoopS (often non-zero): 8 ms attack.
 * - Non-looping melodic (piano/plucks at sample 0):      2 ms attack.
 * - Drums (percussion transients):                       0 ms attack, 4 ms release.
 * - Melodic release:                                    12 ms release.
 * - Steal / exact re-trigger fade-out before reuse:      5 ms. */
#define RAMP_ATTACK_LOOP_MS     8u
#define RAMP_ATTACK_ONESHOT_MS  2u
#define RAMP_ATTACK_DRUM_MS     0u
#define RAMP_RELEASE_MEL_MS    12u
#define RAMP_RELEASE_DRUM_MS    4u
#define RAMP_STEAL_MS           5u

static u8 ramp_attack_ms(int isDrum, int looping) {
  if (isDrum) return (u8)RAMP_ATTACK_DRUM_MS;
  return (u8)(looping ? RAMP_ATTACK_LOOP_MS : RAMP_ATTACK_ONESHOT_MS);
}

static u8 ramp_release_ms(int isDrum) {
  return (u8)(isDrum ? RAMP_RELEASE_DRUM_MS : RAMP_RELEASE_MEL_MS);
}

/* Evaluate linear attenuation interpolation with wrap-safe 32-bit ms clock.
 * Sets *done = 1 when the ramp has reached toAtten. */
static u8 ramp_eval(u8 state, u8 fromAtten, u8 toAtten,
                    u32 startMs, u32 durMs, u32 nowMs, int *done) {
  u32 elapsed = nowMs - startMs;
  if (state == RAMP_NONE || durMs == 0u || elapsed >= durMs) {
    if (done) *done = 1;
    return toAtten;
  }
  if (done) *done = 0;
  i32 diff = (i32)toAtten - (i32)fromAtten;
  i32 val = (i32)fromAtten + (diff * (i32)elapsed) / (i32)durMs;
  if (val < 0) val = 0;
  if (val > 255) val = 255;
  return (u8)val;
}

#endif /* RAMP_CORE_H */
