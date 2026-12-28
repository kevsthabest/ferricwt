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
  printf("PASS: sf2_compute_delta\n");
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

int main(int argc, char **argv) {
  test_delta_math();
  test_smf_parser();
  if (argc > 1)
    test_real_sf2(argv[1]);
  return 0;
}
