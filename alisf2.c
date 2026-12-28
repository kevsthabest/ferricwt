/* alisf2.c - ALISF2.EXE (FerricWT 0.2.0, Ask 2 Milestone 1B).
 * Native Win98 SE SoundFont 2 + Standard MIDI File hardware player for
 * ALi M5451 (PCI 10B9:5451) upper voices 16..31 via \\.\FERRICWT.
 * 0 MSVCRT, i586-pure, OS/Subsys 4.0, KERNEL32 only (+ dynamic WINMM). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "ferricwt_proto.h"
#include "sf2_core.h"
#include "smf_core.h"

#define SLAB_CHUNK_SIZE  (512u * 1024u)
#define WRITE_CHUNK_MAX  (32u * 1024u)

static HANDLE g_stdout;
static HANDLE g_vxd = INVALID_HANDLE_VALUE;
static volatile LONG g_abort = 0;

/* Dynamic WINMM timers for 1 ms MIDI scheduling precision */
typedef DWORD (WINAPI *PFN_timeGetTime)(void);
typedef UINT  (WINAPI *PFN_timeBeginPeriod)(UINT);
typedef UINT  (WINAPI *PFN_timeEndPeriod)(UINT);

static PFN_timeGetTime g_timeGetTime;
static PFN_timeBeginPeriod g_timeBeginPeriod;
static PFN_timeEndPeriod g_timeEndPeriod;

static u32 now_ms(void) {
  return g_timeGetTime ? (u32)g_timeGetTime() : (u32)GetTickCount();
}

static u32 str_len(const char *s) {
  volatile const char *p = s;
  u32 n = 0;
  while (*p++)
    n++;
  return n;
}

static void out_str(const char *s) {
  DWORD w = 0;
  WriteFile(g_stdout, s, str_len(s), &w, NULL);
}

static void out_u32(u32 v) {
  char buf[16];
  int i = 0;
  if (v == 0) {
    out_str("0");
    return;
  }
  while (v > 0) {
    buf[i++] = (char)('0' + (v % 10u));
    v /= 10u;
  }
  char rev[16];
  for (int j = 0; j < i; j++)
    rev[j] = buf[i - 1 - j];
  rev[i] = 0;
  out_str(rev);
}

static void out_hex32(u32 v) {
  static const char hex[] = "0123456789ABCDEF";
  char buf[11];
  buf[0] = '0';
  buf[1] = 'x';
  for (int i = 0; i < 8; i++)
    buf[2 + i] = hex[(v >> (28 - i * 4)) & 0xFu];
  buf[10] = 0;
  out_str(buf);
}

static int str_eq_ci(const char *a, const char *b) {
  while (*a && *b) {
    char ca = *a++, cb = *b++;
    if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + 32);
    if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + 32);
    if (ca != cb)
      return 0;
  }
  return *a == 0 && *b == 0;
}

static u32 parse_u32(const char *s) {
  u32 v = 0;
  while (*s >= '0' && *s <= '9') {
    v = v * 10u + (u32)(*s - '0');
    s++;
  }
  return v;
}

/* Simple command-line tokenizer (handles quoted paths) */
static int split_args(const char *cmd, char args[8][260]) {
  int argc = 0;
  const char *p = cmd;
  while (*p && argc < 8) {
    while (*p == ' ' || *p == '\t') p++;
    if (!*p) break;
    int i = 0;
    if (*p == '"') {
      p++;
      while (*p && *p != '"' && i < 259)
        args[argc][i++] = *p++;
      if (*p == '"') p++;
    } else {
      while (*p && *p != ' ' && *p != '\t' && i < 259)
        args[argc][i++] = *p++;
    }
    args[argc][i] = 0;
    argc++;
  }
  return argc;
}

static u8 *read_entire_file(const char *path, u32 *outSize) {
  *outSize = 0;
  HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
  if (h == INVALID_HANDLE_VALUE)
    return NULL;
  DWORD hi = 0;
  DWORD lo = GetFileSize(h, &hi);
  if (lo == INVALID_FILE_SIZE || hi != 0 || lo == 0 || lo > 48u * 1024u * 1024u) {
    CloseHandle(h);
    return NULL;
  }
  u8 *buf = (u8 *)VirtualAlloc(NULL, lo, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (!buf) {
    CloseHandle(h);
    return NULL;
  }
  u32 got = 0;
  while (got < lo) {
    DWORD chunk = lo - got;
    if (chunk > 1024u * 1024u)
      chunk = 1024u * 1024u;
    DWORD rd = 0;
    if (!ReadFile(h, buf + got, chunk, &rd, NULL) || rd == 0) {
      VirtualFree(buf, 0, MEM_RELEASE);
      CloseHandle(h);
      return NULL;
    }
    got += rd;
  }
  CloseHandle(h);
  *outSize = lo;
  return buf;
}

static BOOL WINAPI ctrl_handler(DWORD ctrlType) {
  (void)ctrlType;
  g_abort = 1;
  return TRUE;
}

static int vxd_open(void) {
  g_vxd = CreateFileA("\\\\.\\FERRICWT", 0, 0, NULL, 0,
                      FILE_FLAG_DELETE_ON_CLOSE, NULL);
  if (g_vxd == INVALID_HANDLE_VALUE) {
    g_vxd = CreateFileA("\\\\.\\FERRICWT", 0, 0, NULL, 0, 0, NULL);
  }
  if (g_vxd == INVALID_HANDLE_VALUE) {
    out_str("ERROR: Cannot open \\\\.\\FERRICWT (is device=FERRICWT.VXD in SYSTEM.INI?)\r\n");
    return 0;
  }
  FerricWtProbe pr;
  DWORD ret = 0;
  if (!DeviceIoControl(g_vxd, IOCTL_FERRICWT_PROBE, NULL, 0,
                       &pr, sizeof(pr), &ret, NULL) ||
      pr.magic != FERRICWT_MAGIC) {
    out_str("ERROR: FERRICWT PROBE failed.\r\n");
    CloseHandle(g_vxd);
    g_vxd = INVALID_HANDLE_VALUE;
    return 0;
  }
  if (pr.version < 0x00020000u) {
    out_str("ERROR: FERRICWT.VXD is version ");
    out_hex32(pr.version);
    out_str(" (need >= 0x00020000).\r\n");
    CloseHandle(g_vxd);
    g_vxd = INVALID_HANDLE_VALUE;
    return 0;
  }
  if (!pr.found || !pr.bar0) {
    out_str("ERROR: ALi M5451 not found or BAR0=0.\r\n");
    CloseHandle(g_vxd);
    g_vxd = INVALID_HANDLE_VALUE;
    return 0;
  }
  out_str("FERRICWT v");
  out_hex32(pr.version);
  out_str(" ready: M5451 BAR0=");
  out_hex32(pr.bar0);
  out_str(" IRQ=");
  out_u32(pr.irq);
  out_str(" VOL=");
  out_hex32(pr.regVolume);
  out_str("\r\n");
  return 1;
}

static void vxd_all_off(void) {
  if (g_vxd != INVALID_HANDLE_VALUE) {
    DWORD ret = 0;
    DeviceIoControl(g_vxd, IOCTL_FERRICWT_ALL_OFF, NULL, 0, NULL, 0, &ret, NULL);
  }
}

static void vxd_free_all(void) {
  if (g_vxd != INVALID_HANDLE_VALUE) {
    DWORD ret = 0;
    DeviceIoControl(g_vxd, IOCTL_FERRICWT_FREE_ALL, NULL, 0, NULL, 0, &ret, NULL);
  }
}

/* Upload all referenced SF2 samples into contiguous DMA slabs on FERRICWT.VXD.
 * If `filterOnly` is non-zero, only uploads samples marked `s->used == 2`. */
static int upload_sf2_samples(const u8 *sf2Buf, Sf2Bank *bank, int filterOnly) {
  vxd_free_all();

  u32 curSlabId = 0xFFFFFFFFu;
  u32 curSlabPhys = 0;
  u32 curSlabSize = 0;
  u32 curSlabPos = 0;
  u32 slabCount = 0;
  u32 uploadedSamples = 0;
  u32 uploadedBytes = 0;

  /* Reusable staging buffer for WRITE_SLAB IOCTL */
  u32 tmpCap = sizeof(FerricWtWriteIn) + WRITE_CHUNK_MAX;
  u8 *tmp = (u8 *)VirtualAlloc(NULL, tmpCap, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (!tmp)
    return 0;

  for (u32 i = 0; i < bank->sampleCount; i++) {
    Sf2Sample *s = &bank->samples[i];
    if (filterOnly ? (s->used != 2u) : (s->used == 0u))
      continue;
    if (s->end <= s->start + 4u)
      continue;

    u32 lenSamples = s->end - s->start;
    u32 byteLen = lenSamples * 2u;
    u32 alignedLen = (byteLen + 15u) & ~15u;
    if (byteLen > FERRICWT_MAX_SLAB_BYTES)
      continue;

    if (curSlabId == 0xFFFFFFFFu || curSlabPos + alignedLen > curSlabSize) {
      u32 req = (alignedLen > SLAB_CHUNK_SIZE) ? alignedLen : SLAB_CHUNK_SIZE;
      FerricWtAllocIn ain;
      FerricWtAllocOut aout;
      ain.sizeBytes = req;
      DWORD ret = 0;
      if (!DeviceIoControl(g_vxd, IOCTL_FERRICWT_ALLOC_SLAB,
                           &ain, sizeof(ain), &aout, sizeof(aout), &ret, NULL)) {
        /* Fallback to exact sample size if 512 KiB contiguous failed */
        ain.sizeBytes = alignedLen;
        if (!DeviceIoControl(g_vxd, IOCTL_FERRICWT_ALLOC_SLAB,
                             &ain, sizeof(ain), &aout, sizeof(aout), &ret, NULL)) {
          out_str("ERROR: DMA slab allocation failed after ");
          out_u32(uploadedBytes);
          out_str(" bytes.\r\n");
          VirtualFree(tmp, 0, MEM_RELEASE);
          return 0;
        }
      }
      curSlabId = aout.slabId;
      curSlabPhys = aout.physAddr;
      curSlabSize = aout.sizeBytes;
      curSlabPos = 0;
      slabCount = aout.totalSlabs;
    }

    const u8 *srcPcm = sf2Buf + bank->sdtaOffset + s->start * 2u;
    u32 dstOff = curSlabPos;
    u32 rem = byteLen;
    u32 srcOff = 0;
    while (rem > 0) {
      u32 chunk = (rem > WRITE_CHUNK_MAX) ? WRITE_CHUNK_MAX : rem;
      FerricWtWriteIn *wh = (FerricWtWriteIn *)tmp;
      wh->slabId = curSlabId;
      wh->offset = dstOff + srcOff;
      wh->length = chunk;
      fwt_copy(tmp + sizeof(FerricWtWriteIn), srcPcm + srcOff, chunk);
      DWORD ret = 0;
      if (!DeviceIoControl(g_vxd, IOCTL_FERRICWT_WRITE_SLAB,
                           tmp, sizeof(FerricWtWriteIn) + chunk,
                           NULL, 0, &ret, NULL)) {
        out_str("ERROR: WRITE_SLAB failed.\r\n");
        VirtualFree(tmp, 0, MEM_RELEASE);
        return 0;
      }
      srcOff += chunk;
      rem -= chunk;
    }

    s->dmaPhys = curSlabPhys + dstOff;
    s->dmaLenSamples = lenSamples;
    curSlabPos += alignedLen;
    uploadedSamples++;
    uploadedBytes += byteLen;
  }

  VirtualFree(tmp, 0, MEM_RELEASE);
  out_str("Uploaded ");
  out_u32(uploadedSamples);
  out_str(" samples (");
  out_u32(uploadedBytes / 1024u);
  out_str(" KiB) into ");
  out_u32(slabCount);
  out_str(" contiguous DMA slabs.\r\n");
  return uploadedSamples > 0;
}

/* -------------------------------------------------------------------------
 * 16-voice GM Hardware Synth Engine (M5451 channels 16..31)
 * ------------------------------------------------------------------------- */
typedef struct {
  u8  active;
  u8  sustained;
  u8  ch;
  u8  note;
  u8  vel;
  u8  extraAtten;
  i16 zonePan;
  u32 sampleRate;
  u8  rootKey;
  i16 tuneCents;
  u32 age;
} HwVoice;

typedef struct {
  u8  prog[16];
  u8  vol[16];
  u8  expr[16];
  u8  pan[16];
  u8  sustain[16];
  i16 bend[16];
  HwVoice v[FERRICWT_VOICE_COUNT];
  u32 ageSeq;
  u32 notesPlayed;
} SynthState;

static u8 calc_atten(u8 vel, u8 chVol, u8 chExpr, u8 extraAtten) {
  /* Scale 0..127 -> 0..127 effective velocity */
  u32 eff = ((u32)vel * (u32)chVol) >> 7;
  eff = (eff * (u32)chExpr) >> 7;
  /* Comfortable headroom (24..148) + SF2 zone attenuation */
  u32 a = (eff < 124u) ? (148u - eff) : 24u;
  a += (u32)extraAtten;
  if (a > 240u) a = 240u;
  return (u8)a;
}

static u8 calc_pan(u8 chPan, i16 zonePanTenths) {
  i32 p = (i32)chPan + ((i32)zonePanTenths * 64) / 500;
  if (p < 0) p = 0;
  if (p > 127) p = 127;
  /* 4DWAVE-DX PAN: bit 6 = direction (0=attenuate left, 1=attenuate right) */
  if (p >= 64)
    return (u8)(((p - 64) >> 1) & 0x3F);
  return (u8)(0x40 | (((64 - p) >> 1) & 0x3F));
}

static void synth_init(SynthState *st) {
  fwt_zero(st, sizeof(*st));
  for (u32 c = 0; c < 16; c++) {
    st->vol[c] = 100u;
    st->expr[c] = 127u;
    st->pan[c] = 64u;
  }
  st->ageSeq = 1u;
}

static void synth_voice_stop(SynthState *st, u32 slot) {
  if (!st->v[slot].active)
    return;
  FerricWtVoiceOff off;
  off.voice = FERRICWT_VOICE_MIN + slot;
  DWORD ret = 0;
  DeviceIoControl(g_vxd, IOCTL_FERRICWT_VOICE_OFF, &off, sizeof(off), NULL, 0, &ret, NULL);
  st->v[slot].active = 0;
  st->v[slot].sustained = 0;
}

static void synth_note_off(SynthState *st, u8 ch, u8 note) {
  for (u32 i = 0; i < FERRICWT_VOICE_COUNT; i++) {
    if (st->v[i].active && st->v[i].ch == ch && st->v[i].note == note) {
      if (st->sustain[ch]) {
        st->v[i].sustained = 1;
      } else {
        synth_voice_stop(st, i);
      }
    }
  }
}

static void synth_note_on(SynthState *st, const Sf2Bank *bank,
                          u8 ch, u8 note, u8 vel) {
  if (vel == 0) {
    synth_note_off(st, ch, note);
    return;
  }
  const Sf2Zone *z = sf2_find_zone(bank, ch, st->prog[ch], note, vel);
  if (!z)
    return;
  Sf2VoiceParams vp;
  if (!sf2_resolve_voice(bank, z, note, st->bend[ch], ch == 9u, &vp))
    return;

  /* Re-trigger same (ch, note) if already active, else free slot, else oldest */
  u32 slot = 0;
  int found = 0;
  for (u32 i = 0; i < FERRICWT_VOICE_COUNT; i++) {
    if (st->v[i].active && st->v[i].ch == ch && st->v[i].note == note) {
      slot = i;
      found = 1;
      break;
    }
  }
  if (!found) {
    for (u32 i = 0; i < FERRICWT_VOICE_COUNT; i++) {
      if (!st->v[i].active) {
        slot = i;
        found = 1;
        break;
      }
    }
  }
  if (!found) {
    u32 bestAge = 0xFFFFFFFFu;
    for (u32 i = 0; i < FERRICWT_VOICE_COUNT; i++) {
      if (st->v[i].age < bestAge) {
        bestAge = st->v[i].age;
        slot = i;
      }
    }
  }

  const Sf2Sample *s = &bank->samples[z->sampleId];
  HwVoice *hv = &st->v[slot];
  hv->active = 1;
  hv->sustained = 0;
  hv->ch = ch;
  hv->note = note;
  hv->vel = vel;
  hv->extraAtten = vp.extraAtten;
  hv->zonePan = vp.panTenths;
  hv->sampleRate = s->sampleRate;
  hv->rootKey = z->rootKey;
  hv->tuneCents = z->tuneCents;
  hv->age = st->ageSeq++;
  st->notesPlayed++;

  FerricWtVoiceOn on;
  on.voice = FERRICWT_VOICE_MIN + slot;
  on.lbaPhys = vp.lbaPhys;
  on.cso = vp.cso;
  on.eso = vp.eso;
  on.delta = vp.delta;
  on.volAtten = calc_atten(vel, st->vol[ch], st->expr[ch], vp.extraAtten);
  on.pan = calc_pan(st->pan[ch], vp.panTenths);
  on.looping = vp.looping;
  DWORD ret = 0;
  DeviceIoControl(g_vxd, IOCTL_FERRICWT_VOICE_ON, &on, sizeof(on), NULL, 0, &ret, NULL);
}

static void synth_update_ch_vol_pan(SynthState *st, u8 ch) {
  for (u32 i = 0; i < FERRICWT_VOICE_COUNT; i++) {
    HwVoice *hv = &st->v[i];
    if (!hv->active || hv->ch != ch)
      continue;
    FerricWtVoiceUpdate u;
    u.voice = FERRICWT_VOICE_MIN + i;
    u.flags = FERRICWT_UPD_VOL_PAN;
    u.delta = 0;
    u.volAtten = calc_atten(hv->vel, st->vol[ch], st->expr[ch], hv->extraAtten);
    u.pan = calc_pan(st->pan[ch], hv->zonePan);
    DWORD ret = 0;
    DeviceIoControl(g_vxd, IOCTL_FERRICWT_VOICE_UPDATE, &u, sizeof(u), NULL, 0, &ret, NULL);
  }
}

static void synth_update_ch_pitch(SynthState *st, u8 ch) {
  if (ch == 9u)
    return;
  for (u32 i = 0; i < FERRICWT_VOICE_COUNT; i++) {
    HwVoice *hv = &st->v[i];
    if (!hv->active || hv->ch != ch)
      continue;
    FerricWtVoiceUpdate u;
    u.voice = FERRICWT_VOICE_MIN + i;
    u.flags = FERRICWT_UPD_DELTA;
    u.delta = sf2_compute_delta(hv->sampleRate, hv->rootKey, hv->note,
                                st->bend[ch], hv->tuneCents);
    u.volAtten = 0;
    u.pan = 0;
    DWORD ret = 0;
    DeviceIoControl(g_vxd, IOCTL_FERRICWT_VOICE_UPDATE, &u, sizeof(u), NULL, 0, &ret, NULL);
  }
}

static void synth_handle_midi(SynthState *st, const Sf2Bank *bank,
                              u8 status, u8 d1, u8 d2) {
  u8 kind = status & 0xF0u;
  u8 ch = status & 0x0Fu;
  switch (kind) {
  case 0x80u:
    synth_note_off(st, ch, d1);
    break;
  case 0x90u:
    synth_note_on(st, bank, ch, d1, d2);
    break;
  case 0xB0u:
    if (d1 == 7u) {
      st->vol[ch] = d2;
      synth_update_ch_vol_pan(st, ch);
    } else if (d1 == 11u) {
      st->expr[ch] = d2;
      synth_update_ch_vol_pan(st, ch);
    } else if (d1 == 10u) {
      st->pan[ch] = d2;
      synth_update_ch_vol_pan(st, ch);
    } else if (d1 == 64u) {
      u8 on = (d2 >= 64u) ? 1u : 0u;
      st->sustain[ch] = on;
      if (!on) {
        for (u32 i = 0; i < FERRICWT_VOICE_COUNT; i++) {
          if (st->v[i].active && st->v[i].ch == ch && st->v[i].sustained)
            synth_voice_stop(st, i);
        }
      }
    } else if (d1 == 120u || d1 == 123u) {
      for (u32 i = 0; i < FERRICWT_VOICE_COUNT; i++) {
        if (st->v[i].active && st->v[i].ch == ch)
          synth_voice_stop(st, i);
      }
    } else if (d1 == 121u) {
      st->vol[ch] = 100u;
      st->expr[ch] = 127u;
      st->pan[ch] = 64u;
      st->sustain[ch] = 0u;
      st->bend[ch] = 0;
    }
    break;
  case 0xC0u:
    st->prog[ch] = d1 & 0x7Fu;
    break;
  case 0xE0u:
    st->bend[ch] = (i16)((((i32)d2 << 7) | (i32)d1) - 8192);
    synth_update_ch_pitch(st, ch);
    break;
  default:
    break;
  }
}

static void sleep_until(u32 startMs, u32 targetRelMs) {
  while (!g_abort) {
    u32 elapsed = now_ms() - startMs;
    if (elapsed >= targetRelMs)
      return;
    u32 rem = targetRelMs - elapsed;
    Sleep(rem > 10u ? 8u : 1u);
  }
}

static int cmd_info(const char *sf2Path) {
  u32 sz = 0;
  u8 *buf = read_entire_file(sf2Path, &sz);
  if (!buf) {
    out_str("ERROR: Cannot read SF2 file: ");
    out_str(sf2Path);
    out_str("\r\n");
    return 1;
  }
  Sf2Bank *bank = (Sf2Bank *)VirtualAlloc(NULL, sizeof(Sf2Bank),
                                          MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (!bank || !sf2_parse(buf, sz, bank)) {
    out_str("ERROR: Invalid SF2 file.\r\n");
    if (bank) VirtualFree(bank, 0, MEM_RELEASE);
    VirtualFree(buf, 0, MEM_RELEASE);
    return 1;
  }
  u32 usedSamples = 0, usedBytes = 0;
  for (u32 i = 0; i < bank->sampleCount; i++) {
    if (bank->samples[i].used && bank->samples[i].end > bank->samples[i].start) {
      usedSamples++;
      usedBytes += (bank->samples[i].end - bank->samples[i].start) * 2u;
    }
  }
  out_str("SF2: ");
  out_str(sf2Path);
  out_str(" (");
  out_u32(sz / 1024u);
  out_str(" KiB)\r\n");
  out_str("  sdta PCM:       ");
  out_u32(bank->sdtaBytes / 1024u);
  out_str(" KiB (");
  out_u32(bank->sampleCount);
  out_str(" samples, ");
  out_u32(usedSamples);
  out_str(" used = ");
  out_u32(usedBytes / 1024u);
  out_str(" KiB)\r\n");
  out_str("  GM melodic:     ");
  out_u32(bank->melodicPresetCount);
  out_str(" presets, ");
  out_u32(bank->zoneCount - bank->drumZoneCount);
  out_str(" zones\r\n");
  out_str("  GM percussion:  ");
  out_u32(bank->drumZoneCount);
  out_str(" drum zones\r\n");
  VirtualFree(bank, 0, MEM_RELEASE);
  VirtualFree(buf, 0, MEM_RELEASE);
  return 0;
}

static int cmd_test(const char *sf2Path, u8 prog) {
  u32 sz = 0;
  u8 *buf = read_entire_file(sf2Path, &sz);
  if (!buf) {
    out_str("ERROR: Cannot read SF2 file.\r\n");
    return 1;
  }
  Sf2Bank *bank = (Sf2Bank *)VirtualAlloc(NULL, sizeof(Sf2Bank),
                                          MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (!bank || !sf2_parse(buf, sz, bank)) {
    out_str("ERROR: Invalid SF2 file.\r\n");
    if (bank) VirtualFree(bank, 0, MEM_RELEASE);
    VirtualFree(buf, 0, MEM_RELEASE);
    return 1;
  }
  if (!vxd_open()) {
    VirtualFree(bank, 0, MEM_RELEASE);
    VirtualFree(buf, 0, MEM_RELEASE);
    return 1;
  }

  /* Mark only samples referenced by `prog` and GM drum 36/38/42 as used=2 */
  u16 head = bank->melodicHead[prog & 0x7Fu];
  u16 len = bank->melodicLen[prog & 0x7Fu];
  for (u16 i = 0; i < len; i++)
    bank->samples[bank->zones[head + i].sampleId].used = 2u;
  for (u16 i = 0; i < bank->drumLen; i++) {
    const Sf2Zone *dz = &bank->zones[bank->drumHead + i];
    if ((36u >= dz->keyLo && 36u <= dz->keyHi) ||
        (38u >= dz->keyLo && 38u <= dz->keyHi))
      bank->samples[dz->sampleId].used = 2u;
  }

  if (!upload_sf2_samples(buf, bank, 1)) {
    vxd_free_all();
    CloseHandle(g_vxd);
    VirtualFree(bank, 0, MEM_RELEASE);
    VirtualFree(buf, 0, MEM_RELEASE);
    return 1;
  }

  SynthState st;
  synth_init(&st);
  st.prog[0] = prog & 0x7Fu;
  out_str("Playing hardware synth test (Program ");
  out_u32(prog);
  out_str(" C-major arpeggio + chord + drums on voices 16..20)...\r\n");

  static const u8 notes[4] = { 60, 64, 67, 72 };
  for (int i = 0; i < 4 && !g_abort; i++) {
    synth_note_on(&st, bank, 0, notes[i], 110);
    synth_note_on(&st, bank, 9, (i & 1) ? 38 : 36, 110);
    Sleep(350);
    synth_note_off(&st, 0, notes[i]);
    Sleep(50);
  }
  if (!g_abort) {
    /* Hold C-major chord for 1.2s */
    for (int i = 0; i < 4; i++)
      synth_note_on(&st, bank, 0, notes[i], 105);
    Sleep(1200);
  }

  vxd_all_off();
  vxd_free_all();
  CloseHandle(g_vxd);
  VirtualFree(bank, 0, MEM_RELEASE);
  VirtualFree(buf, 0, MEM_RELEASE);
  out_str("Hardware synth test complete (");
  out_u32(st.notesPlayed);
  out_str(" notes triggered).\r\n");
  return 0;
}

static int cmd_play(const char *sf2Path, const char *midPath) {
  u32 sf2Sz = 0, midSz = 0;
  u8 *sf2Buf = read_entire_file(sf2Path, &sf2Sz);
  if (!sf2Buf) {
    out_str("ERROR: Cannot read SF2 file: ");
    out_str(sf2Path);
    out_str("\r\n");
    return 1;
  }
  u8 *midBuf = read_entire_file(midPath, &midSz);
  if (!midBuf) {
    out_str("ERROR: Cannot read MIDI file: ");
    out_str(midPath);
    out_str("\r\n");
    VirtualFree(sf2Buf, 0, MEM_RELEASE);
    return 1;
  }

  Sf2Bank *bank = (Sf2Bank *)VirtualAlloc(NULL, sizeof(Sf2Bank),
                                          MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  SmfPlayer *smf = (SmfPlayer *)VirtualAlloc(NULL, sizeof(SmfPlayer),
                                             MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (!bank || !smf || !sf2_parse(sf2Buf, sf2Sz, bank) ||
      !smf_init(smf, midBuf, midSz)) {
    out_str("ERROR: Failed to parse SF2 or MIDI file.\r\n");
    if (smf) VirtualFree(smf, 0, MEM_RELEASE);
    if (bank) VirtualFree(bank, 0, MEM_RELEASE);
    VirtualFree(midBuf, 0, MEM_RELEASE);
    VirtualFree(sf2Buf, 0, MEM_RELEASE);
    return 1;
  }

  if (!vxd_open()) {
    VirtualFree(smf, 0, MEM_RELEASE);
    VirtualFree(bank, 0, MEM_RELEASE);
    VirtualFree(midBuf, 0, MEM_RELEASE);
    VirtualFree(sf2Buf, 0, MEM_RELEASE);
    return 1;
  }

  out_str("Loading SF2 bank into M5451 DMA RAM...\r\n");
  if (!upload_sf2_samples(sf2Buf, bank, 0)) {
    vxd_free_all();
    CloseHandle(g_vxd);
    VirtualFree(smf, 0, MEM_RELEASE);
    VirtualFree(bank, 0, MEM_RELEASE);
    VirtualFree(midBuf, 0, MEM_RELEASE);
    VirtualFree(sf2Buf, 0, MEM_RELEASE);
    return 1;
  }

  /* Free host SF2 copy now that PCM is in M5451 DMA slabs */
  VirtualFree(sf2Buf, 0, MEM_RELEASE);
  sf2Buf = NULL;

  out_str("Playing MIDI: ");
  out_str(midPath);
  out_str(" (format=");
  out_u32(smf->format);
  out_str(" tracks=");
  out_u32(smf->trackCount);
  out_str(" tpqn=");
  out_u32(smf->division);
  out_str(") -- Ctrl+C to stop\r\n");

  if (g_timeBeginPeriod)
    g_timeBeginPeriod(1);

  SynthState st;
  synth_init(&st);
  u32 startMs = now_ms();
  SmfEvent ev;
  fwt_zero(&ev, sizeof(ev));
  u32 lastTimeMs = 0;

  while (!g_abort && smf_next_event(smf, &ev)) {
    if (ev.timeMs > lastTimeMs) {
      sleep_until(startMs, ev.timeMs);
      lastTimeMs = ev.timeMs;
    }
    if (g_abort)
      break;
    synth_handle_midi(&st, bank, ev.status, ev.data1, ev.data2);
  }

  if (!g_abort)
    Sleep(400);

  vxd_all_off();
  vxd_free_all();
  if (g_timeEndPeriod)
    g_timeEndPeriod(1);
  CloseHandle(g_vxd);
  VirtualFree(smf, 0, MEM_RELEASE);
  VirtualFree(bank, 0, MEM_RELEASE);
  VirtualFree(midBuf, 0, MEM_RELEASE);

  out_str("Playback finished (");
  out_u32(st.notesPlayed);
  out_str(" notes, ");
  out_u32(lastTimeMs / 1000u);
  out_str(" s).\r\n");
  return 0;
}

void __stdcall start(void) {
  g_stdout = GetStdHandle(STD_OUTPUT_HANDLE);
  SetConsoleCtrlHandler(ctrl_handler, TRUE);

  HMODULE hWinmm = LoadLibraryA("WINMM.DLL");
  if (hWinmm) {
    g_timeGetTime = (PFN_timeGetTime)GetProcAddress(hWinmm, "timeGetTime");
    g_timeBeginPeriod = (PFN_timeBeginPeriod)GetProcAddress(hWinmm, "timeBeginPeriod");
    g_timeEndPeriod = (PFN_timeEndPeriod)GetProcAddress(hWinmm, "timeEndPeriod");
  }

  char args[8][260];
  int argc = split_args(GetCommandLineA(), args);
  int rc = 0;

  if (argc >= 3 && str_eq_ci(args[1], "info")) {
    rc = cmd_info(args[2]);
  } else if (argc >= 3 && str_eq_ci(args[1], "test")) {
    u8 prog = (argc >= 4) ? (u8)parse_u32(args[3]) : 0u;
    rc = cmd_test(args[2], prog);
  } else if (argc >= 4 && str_eq_ci(args[1], "play")) {
    rc = cmd_play(args[2], args[3]);
  } else {
    out_str("ALISF2 0.2.0 - ALi M5451 Hardware Wavetable SF2/MIDI Player\r\n");
    out_str("Usage:\r\n");
    out_str("  ALISF2 info <bank.sf2>             Inspect SF2 presets and DMA size\r\n");
    out_str("  ALISF2 test <bank.sf2> [prog]      Play hardware synth arpeggio + drums\r\n");
    out_str("  ALISF2 play <bank.sf2> <song.mid>  Play Standard MIDI file via M5451 HW\r\n");
    rc = 1;
  }

  if (hWinmm)
    FreeLibrary(hWinmm);
  ExitProcess((UINT)rc);
}
