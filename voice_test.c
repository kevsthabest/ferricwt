#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "voice_alloc.h"

int main(void) {
  /* Ring-0 voice range invariants: 1..30, excluding 0 (playback) and 31 (capture). */
  assert(FERRICWT_VER == 0x00030000u);
  assert(FERRICWT_VOICE_MIN == 1u);
  assert(FERRICWT_VOICE_MAX == 30u);
  assert(FERRICWT_VOICE_COUNT == 30u);
  assert(FERRICWT_VOICE_MASK == 0x7FFFFFFEu);
  assert((FERRICWT_VOICE_MASK & (1u << 0)) == 0u);
  assert((FERRICWT_VOICE_MASK & (1u << 31)) == 0u);
  u32 bits = 0;
  for (u32 ch = 0; ch < 32u; ch++) {
    if (FERRICWT_VOICE_MASK & (1u << ch)) bits++;
  }
  assert(bits == 30u);

  /* Fill all 30 slots sequentially */
  HwVoice v[FERRICWT_VOICE_COUNT];
  memset(v, 0, sizeof(v));
  for (u32 i = 0; i < FERRICWT_VOICE_COUNT; i++) {
    u32 s = voice_select_slot(v, FERRICWT_VOICE_COUNT, 0, (u8)(36 + i));
    assert(s == i);
    v[s].active = 1;
    v[s].ch = 0;
    v[s].note = (u8)(36 + i);
    v[s].curAtten = 40; /* loud */
    v[s].age = i + 1;
  }

  /* 1. Exact (ch, note) re-trigger wins even when full */
  assert(voice_select_slot(v, FERRICWT_VOICE_COUNT, 0, 41) == 5u);

  /* 2. Quietest active voice beats oldest loud melody note */
  v[0].curAtten = 30;  /* oldest, loud melody */
  v[12].curAtten = 180; /* quiet pad */
  v[20].curAtten = 180; /* equally quiet, newer */
  assert(voice_select_slot(v, FERRICWT_VOICE_COUNT, 1, 72) == 12u);

  /* 3. Sustained/releasing voice beats even a quieter held active note */
  v[12].curAtten = 220; /* held active, very quiet */
  v[25].sustained = 1;
  v[25].curAtten = 90;  /* sustained, louder */
  v[26].sustained = 1;
  v[26].curAtten = 110; /* sustained, quieter */
  assert(voice_select_slot(v, FERRICWT_VOICE_COUNT, 1, 74) == 26u);

  /* 4. Sustained tie-break picks oldest sustained */
  v[25].curAtten = 110;
  assert(voice_select_slot(v, FERRICWT_VOICE_COUNT, 1, 75) == 25u);

  /* 5. Polyphony headroom table: 0 dB solo, monotonic to -14.75 dB at 30 voices */
  assert(voice_active_count(v, FERRICWT_VOICE_COUNT) == 30u);
  v[0].active = 0;
  assert(voice_active_count(v, FERRICWT_VOICE_COUNT) == 29u);
  assert(voice_poly_headroom(0) == 0u && voice_poly_headroom(1) == 0u);
  assert(voice_poly_headroom(2) == 12u && voice_poly_headroom(4) == 24u);
  assert(voice_poly_headroom(16) == 48u && voice_poly_headroom(28) == 58u);
  assert(voice_poly_headroom(30) == 59u && voice_poly_headroom(99) == 59u);
  for (u32 n = 1; n < 30u; n++)
    assert(voice_poly_headroom(n + 1u) >= voice_poly_headroom(n));

  printf("PASS: voice_alloc (30 voices 1..30, stealing + polyphony headroom)\n");
  return 0;
}
