/* sf2_test.c - Host ASan/UBSan unit tests for sf2_core.h and smf_core.h.
 * Optionally takes a real .SF2 file path on argv[1] to verify live parsing. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sf2_core.h"
#include "smf_core.h"

static void test_delta_math(void) {
  /* 48 kHz sample at rootKey=60 playing note=60 -> delta = 4096 (0x1000) */
  u16 d0 = sf2_compute_delta(48000, 60, 60, 0, 0);
  assert(d0 == 4096);
  /* +1 octave -> 8192 */
  assert(sf2_compute_delta(48000, 60, 72, 0, 0) == 8192);
  /* -1 octave -> 2048 */
  assert(sf2_compute_delta(48000, 60, 48, 0, 0) == 2048);
  /* 44100 Hz at unity -> round(44100*4096/48000) = 3763 */
  u16 d44 = sf2_compute_delta(44100, 60, 60, 0, 0);
  assert(d44 >= 3762 && d44 <= 3764);
  /* Pitch bend up full (+8191 = +2 semitones) vs note+2 */
  u16 db = sf2_compute_delta(44100, 60, 60, 8191, 0);
  u16 dn = sf2_compute_delta(44100, 60, 62, 0, 0);
  assert(db + 12 >= dn && dn + 12 >= db);
  /* RPN 0,0 pitch bend range: +/-12 semitones (1200 cents) -> +/-1 octave */
  u16 up12 = sf2_compute_delta_range(48000, 60, 60, 8191, 0, 1200);
  u16 dn12 = sf2_compute_delta_range(48000, 60, 60, -8192, 0, 1200);
  assert(up12 >= 8160 && up12 <= 8200);
  assert(dn12 == 2048);
  /* 0 cents disables bend; 2400 cents (+/-24 st) -> -2 octaves at -8192 */
  assert(sf2_compute_delta_range(48000, 60, 60, 8191, 0, 0) == 4096);
  assert(sf2_compute_delta_range(48000, 60, 60, -8192, 0, 2400) == 1024);
  printf("PASS: sf2_compute_delta\n");
}

static void add_test_preset(Sf2Bank *b, u16 bankNum, u8 prog, u16 sampleId,
                            u8 kLo, u8 kHi) {
  u16 head = (u16)b->zoneCount;
  Sf2Zone *z = &b->zones[b->zoneCount++];
  memset(z, 0, sizeof(*z));
  z->sampleId = sampleId;
  z->keyLo = kLo; z->keyHi = kHi;
  z->velLo = 0;   z->velHi = 127;
  z->rootKey = 60;
  Sf2Preset *p = &b->presets[b->presetCount++];
  p->bank = bankNum;
  p->prog = prog;
  p->head = head;
  p->len = 1;
  if (bankNum == 0u) {
    b->melodicHead[prog] = head;
    b->melodicLen[prog] = 1;
  } else if (bankNum == 128u && prog == 0u) {
    b->drumHead = head;
    b->drumLen = 1;
  }
}

static void test_bank_and_drums(void) {
  Sf2Bank *b = (Sf2Bank *)calloc(1, sizeof(Sf2Bank));
  assert(b != NULL);
  b->sampleCount = 16;
  /* Capitals (bank 0) */
  add_test_preset(b, 0, 0, 1, 0, 127);     /* Piano */
  add_test_preset(b, 0, 6, 2, 0, 127);     /* Harpsichord capital */
  add_test_preset(b, 0, 60, 3, 0, 127);    /* French Horn capital */
  /* GS variations (CC0 MSB) & XG LSB variation */
  add_test_preset(b, 8, 6, 4, 0, 127);     /* Harpsichord 2 (SC55 bank 8) */
  add_test_preset(b, 1, 60, 5, 0, 127);    /* Fr.Horn 2 (SC55 bank 1) */
  add_test_preset(b, 2, 16, 6, 0, 127);    /* Organ variation via LSB=2 */
  /* Drum kits: SF2 spec bank 128 + Yamaha XG bank 127 */
  add_test_preset(b, 128, 0, 10, 36, 36);  /* Standard Kit */
  add_test_preset(b, 128, 8, 11, 36, 36);  /* Room Kit */
  add_test_preset(b, 127, 0, 12, 36, 36);  /* XG Standard Kit */
  add_test_preset(b, 127, 48, 13, 36, 36); /* XG Orchestra Kit */

  /* Melodic bank 0, GS MSB variation, XG LSB variation, missing variation fallback */
  assert(sf2_find_zone_bank(b, 0, 0, 0, 6, 60, 100)->sampleId == 2);
  assert(sf2_find_zone_bank(b, 0, 8, 0, 6, 60, 100)->sampleId == 4);
  assert(sf2_find_zone_bank(b, 0, 1, 0, 60, 60, 100)->sampleId == 5);
  assert(sf2_find_zone_bank(b, 0, 0, 2, 16, 60, 100)->sampleId == 6);
  assert(sf2_find_zone_bank(b, 0, 32, 0, 6, 60, 100)->sampleId == 2);
  assert(sf2_find_zone_bank(b, 0, 0, 0, 99, 60, 100)->sampleId == 1);

  /* Channel 10 (ch=9): bank 128 kit selection, XG fallback, standard kit fallback */
  assert(sf2_find_zone_bank(b, 9, 0, 0, 0, 36, 100)->sampleId == 10);
  assert(sf2_find_zone_bank(b, 9, 0, 0, 8, 36, 100)->sampleId == 11);
  assert(sf2_find_zone_bank(b, 9, 0, 0, 48, 36, 100)->sampleId == 13);
  assert(sf2_find_zone_bank(b, 9, 0, 0, 99, 36, 100)->sampleId == 10);
  assert(sf2_find_zone_bank(b, 9, 0, 0, 0, 50, 100) == NULL);

  /* XG drum bank (CC0=127) on non-9 channel: bank 127 -> 128 -> (127,0) -> (128,0) */
  assert(sf2_find_zone_bank(b, 3, 127, 0, 48, 36, 100)->sampleId == 13);
  assert(sf2_find_zone_bank(b, 3, 127, 0, 8, 36, 100)->sampleId == 11);
  assert(sf2_find_zone_bank(b, 3, 127, 0, 99, 36, 100)->sampleId == 12);
  assert(sf2_find_zone_bank(b, 3, 127, 0, 48, 50, 100) == NULL);

  free(b);
  printf("PASS: sf2_bank_and_drums\n");
}

static void test_smf_parser(void) {
  /* Minimal Format 1 MIDI with 2 tracks: tempo 120 BPM (500ms/beat),
   * Track 0: tempo meta; Track 1: Program 0, Note On C4 at t=0, Note Off at t=480 (500ms). */
  static const u8 mid[] = {
    'M','T','h','d', 0,0,0,6,  0,1, 0,2, 0x01,0xE0, /* fmt=1, 2 tracks, 480 tpqn */
    'M','T','r','k', 0,0,0,11,
      0x00, 0xFF,0x51,0x03, 0x07,0xA1,0x20, /* 500000 us/quarter */
      0x00, 0xFF,0x2F,0x00,
    'M','T','r','k', 0,0,0,16,
      0x00, 0xC0, 0x00,                     /* Program Change 0 */
      0x00, 0x90, 0x3C, 0x64,               /* Note On C4 vel 100 at 0ms */
      0x83,0x60, 0x80, 0x3C, 0x00,          /* dt=480 -> Note Off C4 at 500ms */
      0x00, 0xFF,0x2F,0x00
  };
  SmfPlayer pl;
  assert(smf_init(&pl, mid, sizeof(mid)) == 1);
  assert(pl.format == 1 && pl.trackCount == 2 && pl.division == 480);

  SmfEvent ev;
  assert(smf_next_event(&pl, &ev) == 1);
  assert(ev.timeMs == 0 && ev.status == 0xC0 && ev.data1 == 0);
  assert(smf_next_event(&pl, &ev) == 1);
  assert(ev.timeMs == 0 && ev.status == 0x90 && ev.data1 == 60 && ev.data2 == 100);
  assert(smf_next_event(&pl, &ev) == 1);
  assert(ev.timeMs == 500 && ev.status == 0x80 && ev.data1 == 60);
  assert(smf_next_event(&pl, &ev) == 0);
  printf("PASS: smf_parser\n");
}

static void test_real_sf2(const char *path) {
  FILE *f = fopen(path, "rb");
  assert(f != NULL);
  fseek(f, 0, SEEK_END);
  long sz = ftell(f);
  fseek(f, 0, SEEK_SET);
  assert(sz > 0);
  u8 *buf = (u8 *)malloc((size_t)sz);
  assert(buf != NULL);
  assert(fread(buf, 1, (size_t)sz, f) == (size_t)sz);
  fclose(f);

  Sf2Bank *bank = (Sf2Bank *)calloc(1, sizeof(Sf2Bank));
  assert(bank != NULL);
  int ok = sf2_parse(buf, (u32)sz, bank);
  assert(ok == 1);
  printf("SF2 '%s': sdta=%u B, samples=%u, zones=%u, melodicPresets=%u, drumZones=%u\n",
         path, bank->sdtaBytes, bank->sampleCount, bank->zoneCount,
         bank->melodicPresetCount, bank->drumZoneCount);

  assert(bank->melodicPresetCount >= 100);
  assert(bank->drumZoneCount >= 30);

  /* Simulate DMA slab assignment and resolve Piano C4 + Acoustic Bass Drum 36 */
  u32 fakePhys = 0x02000000u;
  u32 usedSamples = 0, usedBytes = 0;
  for (u32 i = 0; i < bank->sampleCount; i++) {
    Sf2Sample *s = &bank->samples[i];
    if (s->used && s->end > s->start) {
      u32 len = s->end - s->start;
      s->dmaPhys = fakePhys;
      s->dmaLenSamples = len;
      fakePhys += ((len * 2u + 15u) & ~15u);
      usedSamples++;
      usedBytes += len * 2u;
    }
  }
  printf("  usedSamples=%u, usedPCM=%u B (%.2f MiB)\n",
         usedSamples, usedBytes, (double)usedBytes / (1024.0 * 1024.0));

  const Sf2Zone *zp = sf2_find_zone(bank, 0, 0, 60, 100);
  assert(zp != NULL);
  Sf2VoiceParams vp;
  assert(sf2_resolve_voice(bank, zp, 60, 0, 0, &vp) == 1);
  assert(vp.eso >= 3 && vp.delta > 0);
  printf("  Piano C4: sampleId=%u lba=0x%08X eso=%u delta=%u loop=%u atten=%u\n",
         zp->sampleId, vp.lbaPhys, vp.eso, vp.delta, vp.looping, vp.extraAtten);

  const Sf2Zone *zd = sf2_find_zone(bank, 9, 0, 36, 100);
  assert(zd != NULL);
  assert(sf2_resolve_voice(bank, zd, 36, 0, 1, &vp) == 1);
  assert(vp.looping == 0);
  printf("  Drum 36:  sampleId=%u lba=0x%08X eso=%u delta=%u loop=%u atten=%u\n",
         zd->sampleId, vp.lbaPhys, vp.eso, vp.delta, vp.looping, vp.extraAtten);

  free(bank);
  free(buf);
  printf("PASS: real SF2 '%s'\n", path);
}

static void wr16le(u8 *p, i16 v) {
  p[0] = (u8)(v & 0xFF);
  p[1] = (u8)((v >> 8) & 0xFF);
}

static void test_loop_smoothing(void) {
  /* 1. Truncated >65535-sample loop (HOLD1.MID regression, Case A) uploaded
   *    in 16384-sample chunks (32 KiB) so the crossfade crosses a boundary. */
  const u32 len = 90000u, ls = 4000u, le = 85000u;
  const u32 effE = ls + SF2_MAX_LOOP_SAMPLES;
  u8 *src = (u8 *)malloc(len * 2u);
  u8 *dst = (u8 *)malloc(len * 2u);
  assert(src && dst);
  for (u32 i = 0; i < len; i++) {
    /* Smooth ramp from +4000 around ls up to +18700 around effE - 1 */
    i32 v = 4000 + (i32)(((long long)i - (long long)ls) * 14700 / (long long)SF2_MAX_LOOP_SAMPLES);
    if (v > 30000) v = 30000;
    if (v < -30000) v = -30000;
    wr16le(src + i * 2u, (i16)v);
  }
  /* Raw unsmoothed wrap has a ~14700 single-sample cliff */
  i32 rawStep = (i32)sf2_rds16(src + (effE - 1u) * 2u) - (i32)sf2_rds16(src + ls * 2u);
  if (rawStep < 0) rawStep = -rawStep;
  assert(rawStep > 14000);

  for (u32 off = 0; off < len; off += 16384u) {
    u32 n = (len - off > 16384u) ? 16384u : (len - off);
    memcpy(dst + off * 2u, src + off * 2u, n * 2u);
    sf2_smooth_loop_chunk(dst + off * 2u, off, n, src, len, ls, le);
  }
  i32 wrapStep = (i32)sf2_rds16(dst + (effE - 1u) * 2u) - (i32)sf2_rds16(dst + ls * 2u);
  if (wrapStep < 0) wrapStep = -wrapStep;
  assert(wrapStep < 100);
  for (u32 i = effE - SF2_XFADE_MAX; i < effE; i++) {
    i32 d = (i32)sf2_rds16(dst + i * 2u) - (i32)sf2_rds16(dst + (i - 1u) * 2u);
    if (d < 0) d = -d;
    assert(d < 100);
  }
  free(src);
  free(dst);

  /* 2. Case B: relLoopS < 32, post-effLoopE room available */
  const u32 lenB = 70000u, lsB = 10u, leB = 69000u;
  const u32 effEB = lsB + SF2_MAX_LOOP_SAMPLES;
  src = (u8 *)malloc(lenB * 2u);
  dst = (u8 *)malloc(lenB * 2u);
  assert(src && dst);
  for (u32 i = 0; i < lenB; i++) {
    i32 v = (i32)((long long)i * 15000 / (long long)lenB);
    wr16le(src + i * 2u, (i16)v);
  }
  memcpy(dst, src, lenB * 2u);
  sf2_smooth_loop_chunk(dst, 0u, lenB, src, lenB, lsB, leB);
  i32 stepB = (i32)sf2_rds16(dst + (effEB - 1u) * 2u) - (i32)sf2_rds16(dst + lsB * 2u);
  if (stepB < 0) stepB = -stepB;
  assert(stepB < 100);
  free(src);
  free(dst);

  /* 3. Case C: fallback ramp when loop spans 0..len */
  const u32 lenC = 4096u;
  src = (u8 *)malloc(lenC * 2u);
  dst = (u8 *)malloc(lenC * 2u);
  assert(src && dst);
  for (u32 i = 0; i < lenC; i++) {
    i32 v = -16000 + (i32)((long long)i * 32000 / (long long)(lenC - 1u));
    wr16le(src + i * 2u, (i16)v);
  }
  memcpy(dst, src, lenC * 2u);
  sf2_smooth_loop_chunk(dst, 0u, lenC, src, lenC, 0u, lenC);
  i32 stepC = (i32)sf2_rds16(dst + (lenC - 1u) * 2u) - (i32)sf2_rds16(dst);
  if (stepC < 0) stepC = -stepC;
  assert(stepC < 150);
  free(src);
  free(dst);

  /* 4. No-op on already-clean short loop (seamDiff <= SF2_SEAM_THRESH) */
  const u32 lenD = 4096u;
  src = (u8 *)malloc(lenD * 2u);
  dst = (u8 *)malloc(lenD * 2u);
  assert(src && dst);
  for (u32 i = 0; i < lenD; i++)
    wr16le(src + i * 2u, (i16)((i & 1u) ? 50 : -50));
  memcpy(dst, src, lenD * 2u);
  sf2_smooth_loop_chunk(dst, 0u, lenD, src, lenD, 512u, 3500u);
  assert(memcmp(dst, src, lenD * 2u) == 0);
  free(src);
  free(dst);

  printf("PASS: loop-seam smoothing (Cases A/B/C + clean no-op)\n");
}

int main(int argc, char **argv) {
  test_delta_math();
  test_bank_and_drums();
  test_smf_parser();
  test_loop_smoothing();
  if (argc > 1)
    test_real_sf2(argv[1]);
  return 0;
}
