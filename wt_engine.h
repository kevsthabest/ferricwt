/* Shared Win98 synth implementation. Include once per executable. */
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
#ifndef FWT_HOST
static PFN_timeBeginPeriod g_timeBeginPeriod;
static PFN_timeEndPeriod g_timeEndPeriod;
#endif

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
  if (!g_stdout) return;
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

static volatile LONG load_percent;
static int too_large;
static u8 *read_entire_file(const char *path, u32 *outSize) {
  too_large = 0;
  *outSize = 0;
  HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
  if (h == INVALID_HANDLE_VALUE)
    return NULL;
  DWORD hi = 0;
  DWORD lo = GetFileSize(h, &hi);
  if (lo == INVALID_FILE_SIZE || hi != 0 || lo == 0 || lo > 48u * 1024u * 1024u) {
    too_large = hi || lo > 48u * 1024u * 1024u;
    CloseHandle(h);
    return NULL;
  }
  u8 *buf = (u8 *)VirtualAlloc(NULL, lo, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (!buf) {
    too_large = 1;
    CloseHandle(h);
    return NULL;
  }
  u32 got = 0;
  while (got < lo) {
    DWORD chunk = lo - got;
    if (chunk > 1024u * 1024u)
      chunk = 1024u * 1024u;
    DWORD rd = 0;
    if (g_abort || !ReadFile(h, buf + got, chunk, &rd, NULL) || rd == 0) {
      VirtualFree(buf, 0, MEM_RELEASE);
      CloseHandle(h);
      return NULL;
    }
    got += rd;
    load_percent = (got / 1024u) * 100u / (1u + lo / 1024u);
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

static u32 g_voiceMin = FERRICWT_VOICE_MIN;
static u32 g_voiceCount = FERRICWT_VOICE_COUNT;
static u32 g_voiceMask = FERRICWT_VOICE_MASK;

static void probe_open_set_range(u32 ver) {
  if (ver >= 0x00030000u) {
    g_voiceMin = FERRICWT_VOICE_MIN;
    g_voiceCount = FERRICWT_VOICE_COUNT;
    g_voiceMask = FERRICWT_VOICE_MASK;
  } else {
    /* Legacy 0.2.0 VxD: keep 16..30 (15 voices), excluding capture ch 31. */
    g_voiceMin = 16u;
    g_voiceCount = 15u;
    g_voiceMask = 0x7FFF0000u;
  }
}

static int probe_open(void) {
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
  probe_open_set_range(pr.version);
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

/* The VxD slab pool is global. Keep the named object alive for
 * exactly one session, including probe, teardown and handle close. */
static HANDLE synth_guard;
static void vxd_close(void) {
  if (g_vxd != INVALID_HANDLE_VALUE) CloseHandle(g_vxd);
  g_vxd = INVALID_HANDLE_VALUE;
  if (synth_guard) CloseHandle(synth_guard);
  synth_guard = NULL;
}
static int vxd_open(void) {
  SetLastError(0);
  HANDLE h = CreateMutexA(NULL,FALSE,"FerricWT.SynthOwner");
  DWORD err = GetLastError();
  if (!h || err == ERROR_ALREADY_EXISTS) {
    if (h) CloseHandle(h);
    out_str("Synth is busy or unavailable.\r\n");
    return 0;
  }
  synth_guard = h;
  if (probe_open()) return 1;
  vxd_close();
  return 0;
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
    if (g_abort) { VirtualFree(tmp, 0, MEM_RELEASE); return 0; }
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
      sf2_smooth_loop_chunk(tmp + sizeof(FerricWtWriteIn),
                            srcOff / 2u, chunk / 2u,
                            srcPcm, lenSamples,
                            (s->loopStart >= s->start) ? (s->loopStart - s->start) : 0u,
                            (s->loopEnd >= s->start) ? (s->loopEnd - s->start) : 0u);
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
 * 30-voice GM/GS/XG Hardware Synth Engine (M5451 channels 1..30)
 * ------------------------------------------------------------------------- */
#include "voice_alloc.h"

typedef struct {
  u8  valid;
  u8  ch;
  u8  note;
  u8  vel;
  u8  extraAtten;
  u8  isDrum;
  u8  looping;
  u8  rootKey;
  i16 zonePan;
  i16 tuneCents;
  u32 sampleRate;
  u32 lbaPhys;
  u16 cso;
  u16 eso;
  u16 delta;
} PendingVoice;

typedef struct {
  u8  prog[16];
  u8  bankMsb[16];
  u8  bankLsb[16];
  u8  vol[16];
  u8  expr[16];
  u8  pan[16];
  u8  sustain[16];
  u8  nrpnActive[16];
  u8  bendSemi[16];
  u8  bendCents[16];
  u16 rpn[16];
  i16 bend[16];
  HwVoice v[FERRICWT_VOICE_COUNT];
  PendingVoice pending[FERRICWT_VOICE_COUNT];
  u32 ageSeq;
  u32 notesPlayed;
} SynthState;

static u16 synth_bend_range_cents(const SynthState *st, u8 ch) {
  return (u16)st->bendSemi[ch] * 100u + (u16)st->bendCents[ch];
}

static volatile LONG master_atten;
static int g_rampsEnabled;

static u8 calc_atten(u8 vel, u8 chVol, u8 chExpr, u8 extraAtten, u8 polyAtten) {
  /* Scale 0..127 -> 0..127 effective velocity */
  u32 eff = ((u32)vel * (u32)chVol) >> 7;
  eff = (eff * (u32)chExpr) >> 7;
  /* Comfortable headroom (24..148) + SF2 zone + polyphony headroom */
  u32 a = (eff < 124u) ? (148u - eff) : 24u;
  a += (u32)extraAtten + (u32)polyAtten;
  if (a > 240u) a = 240u;
  a += (u32)master_atten;
  return (u8)(a > 255 ? 255 : a);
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
    st->rpn[c] = 0x7F7Fu;
    st->bendSemi[c] = 2u;
    st->bendCents[c] = 0u;
  }
  st->ageSeq = 1u;
}

static void synth_enable_ramps(int enabled) {
  g_rampsEnabled = enabled ? 1 : 0;
}

static int synth_has_active_ramps(const SynthState *st) {
  for (u32 i = 0; i < g_voiceCount; i++) {
    if (st->v[i].active && st->v[i].rampState != RAMP_NONE)
      return 1;
  }
  return 0;
}

static void synth_write_vol_pan(const SynthState *st, u32 slot, u8 atten) {
  const HwVoice *hv = &st->v[slot];
  FerricWtVoiceUpdate u;
  u.voice = g_voiceMin + slot;
  u.flags = FERRICWT_UPD_VOL_PAN;
  u.delta = 0;
  u.volAtten = atten;
  u.pan = calc_pan(st->pan[hv->ch], hv->zonePan);
  DWORD ret = 0;
  DeviceIoControl(g_vxd, IOCTL_FERRICWT_VOICE_UPDATE, &u, sizeof(u), NULL, 0, &ret, NULL);
}

static void synth_update_poly_headroom(SynthState *st, u32 skipSlot) {
  u8 polyAtten = voice_poly_headroom(voice_active_count(st->v, g_voiceCount));
  for (u32 i = 0; i < g_voiceCount; i++) {
    if (i == skipSlot) continue;
    HwVoice *hv = &st->v[i];
    if (!hv->active) continue;
    u8 want = calc_atten(hv->vel, st->vol[hv->ch], st->expr[hv->ch], hv->extraAtten, polyAtten);
    hv->targetAtten = want;
    if (hv->rampState != RAMP_NONE) continue;
    if (want == hv->curAtten) continue;
    hv->curAtten = want;
    synth_write_vol_pan(st, i, want);
  }
}

static void synth_voice_hard_stop(SynthState *st, u32 slot, int updateHeadroom) {
  st->pending[slot].valid = 0;
  if (!st->v[slot].active)
    return;
  FerricWtVoiceOff off;
  off.voice = g_voiceMin + slot;
  DWORD ret = 0;
  DeviceIoControl(g_vxd, IOCTL_FERRICWT_VOICE_OFF, &off, sizeof(off), NULL, 0, &ret, NULL);
  st->v[slot].active = 0;
  st->v[slot].sustained = 0;
  st->v[slot].rampState = RAMP_NONE;
  if (updateHeadroom)
    synth_update_poly_headroom(st, g_voiceCount);
}

static void synth_voice_stop(SynthState *st, u32 slot) {
  HwVoice *hv = &st->v[slot];
  if (!hv->active)
    return;
  if (!g_rampsEnabled || hv->curAtten >= RAMP_SILENT_THRESH) {
    synth_voice_hard_stop(st, slot, 1);
    return;
  }
  if (hv->rampState == RAMP_RELEASE)
    return;
  st->pending[slot].valid = 0;
  hv->sustained = 1;
  hv->rampState = RAMP_RELEASE;
  hv->rampFromAtten = hv->curAtten;
  hv->rampStartMs = now_ms();
  hv->rampDurMs = ramp_release_ms(hv->isDrum);
}

static void synth_note_off(SynthState *st, u8 ch, u8 note) {
  for (u32 i = 0; i < g_voiceCount; i++) {
    if (st->pending[i].valid && st->pending[i].ch == ch && st->pending[i].note == note) {
      if (!st->sustain[ch]) {
        st->pending[i].valid = 0;
        if (st->v[i].active && st->v[i].rampState == RAMP_STEAL)
          st->v[i].rampState = RAMP_RELEASE;
      }
    }
    if (st->v[i].active && st->v[i].rampState != RAMP_RELEASE &&
        st->v[i].rampState != RAMP_STEAL &&
        st->v[i].ch == ch && st->v[i].note == note) {
      if (st->sustain[ch]) {
        st->v[i].sustained = 1;
      } else {
        synth_voice_stop(st, i);
      }
    }
  }
}

static void synth_commit_voice(SynthState *st, u32 slot, const PendingVoice *pv, u32 nowMs) {
  HwVoice *hv = &st->v[slot];
  hv->active = 1;
  hv->sustained = 0;
  hv->ch = pv->ch;
  hv->note = pv->note;
  hv->vel = pv->vel;
  hv->extraAtten = pv->extraAtten;
  hv->isDrum = pv->isDrum;
  hv->zonePan = pv->zonePan;
  hv->sampleRate = pv->sampleRate;
  hv->rootKey = pv->rootKey;
  hv->tuneCents = pv->tuneCents;
  hv->age = st->ageSeq++;
  st->notesPlayed++;

  u8 polyAtten = voice_poly_headroom(voice_active_count(st->v, g_voiceCount));
  u8 targetAtten = calc_atten(pv->vel, st->vol[pv->ch], st->expr[pv->ch],
                              pv->extraAtten, polyAtten);
  hv->targetAtten = targetAtten;

  u8 atkMs = g_rampsEnabled ? ramp_attack_ms(pv->isDrum, pv->looping) : 0u;
  u8 initAtten = targetAtten;
  if (atkMs > 0u && targetAtten < RAMP_MUTE_ATTEN) {
    initAtten = (u8)RAMP_MUTE_ATTEN;
    hv->rampState = RAMP_ATTACK;
    hv->rampFromAtten = (u8)RAMP_MUTE_ATTEN;
    hv->rampStartMs = nowMs;
    hv->rampDurMs = atkMs;
  } else {
    hv->rampState = RAMP_NONE;
  }
  hv->curAtten = initAtten;

  /* Apply updated polyphony headroom to existing voices before starting the new one. */
  synth_update_poly_headroom(st, slot);

  FerricWtVoiceOn on;
  on.voice = g_voiceMin + slot;
  on.lbaPhys = pv->lbaPhys;
  on.cso = pv->cso;
  on.eso = pv->eso;
  on.delta = pv->delta;
  on.volAtten = initAtten;
  on.pan = calc_pan(st->pan[pv->ch], pv->zonePan);
  on.looping = pv->looping;
  DWORD ret = 0;
  DeviceIoControl(g_vxd, IOCTL_FERRICWT_VOICE_ON, &on, sizeof(on), NULL, 0, &ret, NULL);
}

static void synth_tick_ramps(SynthState *st, u32 nowMs) {
  int needHeadroom = 0;
  for (u32 i = 0; i < g_voiceCount; i++) {
    HwVoice *hv = &st->v[i];
    if (!hv->active || hv->rampState == RAMP_NONE)
      continue;
    int done = 0;
    if (hv->rampState == RAMP_ATTACK) {
      u8 atten = ramp_eval(RAMP_ATTACK, hv->rampFromAtten, hv->targetAtten,
                           hv->rampStartMs, hv->rampDurMs, nowMs, &done);
      if (atten != hv->curAtten) {
        hv->curAtten = atten;
        synth_write_vol_pan(st, i, atten);
      }
      if (done)
        hv->rampState = RAMP_NONE;
    } else if (hv->rampState == RAMP_RELEASE) {
      u8 atten = ramp_eval(RAMP_RELEASE, hv->rampFromAtten, (u8)RAMP_MUTE_ATTEN,
                           hv->rampStartMs, hv->rampDurMs, nowMs, &done);
      if (atten != hv->curAtten) {
        hv->curAtten = atten;
        synth_write_vol_pan(st, i, atten);
      }
      if (done) {
        synth_voice_hard_stop(st, i, 0);
        needHeadroom = 1;
      }
    } else if (hv->rampState == RAMP_STEAL) {
      u8 atten = ramp_eval(RAMP_STEAL, hv->rampFromAtten, (u8)RAMP_MUTE_ATTEN,
                           hv->rampStartMs, hv->rampDurMs, nowMs, &done);
      if (atten != hv->curAtten) {
        hv->curAtten = atten;
        synth_write_vol_pan(st, i, atten);
      }
      if (done) {
        if (st->pending[i].valid) {
          PendingVoice pv = st->pending[i];
          st->pending[i].valid = 0;
          synth_commit_voice(st, i, &pv, nowMs);
        } else {
          synth_voice_hard_stop(st, i, 0);
          needHeadroom = 1;
        }
      }
    }
  }
  if (needHeadroom)
    synth_update_poly_headroom(st, g_voiceCount);
}

static void synth_note_on(SynthState *st, const Sf2Bank *bank,
                          u8 ch, u8 note, u8 vel) {
  if (vel == 0) {
    synth_note_off(st, ch, note);
    return;
  }
  int isDrum = (ch == 9u || st->bankMsb[ch] == 127u);
  const Sf2Zone *z = sf2_find_zone_bank(bank, ch, st->bankMsb[ch], st->bankLsb[ch],
                                        st->prog[ch], note, vel);
  if (!z)
    return;
  Sf2VoiceParams vp;
  if (!sf2_resolve_voice_range(bank, z, note, st->bend[ch], isDrum,
                               synth_bend_range_cents(st, ch), &vp))
    return;

  const Sf2Sample *s = &bank->samples[z->sampleId];
  PendingVoice pv;
  pv.valid = 1;
  pv.ch = ch;
  pv.note = note;
  pv.vel = vel;
  pv.extraAtten = vp.extraAtten;
  pv.isDrum = (u8)(isDrum ? 1u : 0u);
  pv.looping = vp.looping;
  pv.rootKey = z->rootKey;
  pv.zonePan = vp.panTenths;
  pv.tuneCents = z->tuneCents;
  pv.sampleRate = s->sampleRate;
  pv.lbaPhys = vp.lbaPhys;
  pv.cso = vp.cso;
  pv.eso = vp.eso;
  pv.delta = vp.delta;

  u32 slot = voice_select_slot(st->v, g_voiceCount, ch, note);
  HwVoice *hv = &st->v[slot];
  u32 nowMs = now_ms();
  if (g_rampsEnabled && hv->active && hv->curAtten < RAMP_SILENT_THRESH) {
    st->pending[slot] = pv;
    if (hv->rampState != RAMP_STEAL) {
      hv->sustained = 1;
      hv->rampState = RAMP_STEAL;
      hv->rampFromAtten = hv->curAtten;
      hv->rampStartMs = nowMs;
      hv->rampDurMs = (u8)RAMP_STEAL_MS;
    }
    return;
  }

  st->pending[slot].valid = 0;
  synth_commit_voice(st, slot, &pv, nowMs);
}

static void synth_update_ch_vol_pan(SynthState *st, u8 ch) {
  u8 polyAtten = voice_poly_headroom(voice_active_count(st->v, g_voiceCount));
  for (u32 i = 0; i < g_voiceCount; i++) {
    HwVoice *hv = &st->v[i];
    if (!hv->active || hv->ch != ch)
      continue;
    u8 want = calc_atten(hv->vel, st->vol[ch], st->expr[ch], hv->extraAtten, polyAtten);
    hv->targetAtten = want;
    if (hv->rampState == RAMP_NONE) {
      hv->curAtten = want;
      synth_write_vol_pan(st, i, want);
    }
  }
}

static void synth_update_ch_pitch(SynthState *st, u8 ch) {
  if (ch == 9u || st->bankMsb[ch] == 127u)
    return;
  u16 rangeCents = synth_bend_range_cents(st, ch);
  for (u32 i = 0; i < g_voiceCount; i++) {
    HwVoice *hv = &st->v[i];
    if (!hv->active || hv->ch != ch)
      continue;
    FerricWtVoiceUpdate u;
    u.voice = g_voiceMin + i;
    u.flags = FERRICWT_UPD_DELTA;
    u.delta = sf2_compute_delta_range(hv->sampleRate, hv->rootKey, hv->note,
                                      st->bend[ch], hv->tuneCents, rangeCents);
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
    if (d1 == 0u) {
      st->bankMsb[ch] = d2 & 0x7Fu;
    } else if (d1 == 32u) {
      st->bankLsb[ch] = d2 & 0x7Fu;
    } else if (d1 == 6u) {
      if (!st->nrpnActive[ch] && st->rpn[ch] == 0x0000u) {
        st->bendSemi[ch] = (d2 > 24u) ? 24u : d2;
        st->bendCents[ch] = 0u;
        synth_update_ch_pitch(st, ch);
      }
    } else if (d1 == 38u) {
      if (!st->nrpnActive[ch] && st->rpn[ch] == 0x0000u) {
        st->bendCents[ch] = (d2 > 99u) ? 99u : d2;
        synth_update_ch_pitch(st, ch);
      }
    } else if (d1 == 98u || d1 == 99u) {
      st->nrpnActive[ch] = 1u;
    } else if (d1 == 100u) {
      st->rpn[ch] = (u16)((st->rpn[ch] & 0xFF00u) | (u16)(d2 & 0x7Fu));
      st->nrpnActive[ch] = 0u;
    } else if (d1 == 101u) {
      st->rpn[ch] = (u16)((st->rpn[ch] & 0x00FFu) | ((u16)(d2 & 0x7Fu) << 8));
      st->nrpnActive[ch] = 0u;
    } else if (d1 == 7u) {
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
        for (u32 i = 0; i < g_voiceCount; i++) {
          if (st->v[i].active && st->v[i].ch == ch && st->v[i].sustained)
            synth_voice_stop(st, i);
        }
      }
    } else if (d1 == 120u || d1 == 123u) {
      for (u32 i = 0; i < g_voiceCount; i++) {
        if (st->v[i].active && st->v[i].ch == ch)
          synth_voice_stop(st, i);
      }
    } else if (d1 == 121u) {
      st->vol[ch] = 100u;
      st->expr[ch] = 127u;
      st->pan[ch] = 64u;
      st->sustain[ch] = 0u;
      st->rpn[ch] = 0x7F7Fu;
      st->nrpnActive[ch] = 0u;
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
