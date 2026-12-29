/* sf2_core.h - Freestanding SoundFont 2 (RIFF sfbk) parser and ALi M5451
 * hardware voice parameter resolver. Zero libc/floating-point dependencies. */
#ifndef SF2_CORE_H
#define SF2_CORE_H

#include "ferricwt_proto.h"

#define SF2_MAX_ZONES    12288u
#define SF2_MAX_SAMPLES  2048u
#define SF2_MAX_PRESETS  1024u

typedef struct {
  u32 start;        /* sample index relative to sdta/smpl start */
  u32 end;          /* exclusive end sample index */
  u32 loopStart;    /* relative to sdta/smpl start */
  u32 loopEnd;      /* relative to sdta/smpl start */
  u32 sampleRate;
  u8  origPitch;
  i8  pitchCorr;
  u16 sampleType;
  u32 dmaPhys;      /* physical byte address of sample[start] in M5451 DMA */
  u32 dmaLenSamples;/* number of 16-bit samples uploaded for this shdr */
  u8  used;         /* 1 if referenced by any parsed zone */
} Sf2Sample;

typedef struct {
  u16 sampleId;
  u8  keyLo;
  u8  keyHi;
  u8  velLo;
  u8  velHi;
  u8  rootKey;
  u8  loopMode;     /* 0=none, 1=loop, 3=loop+release */
  i16 tuneCents;    /* coarseTune*100 + fineTune + pitchCorr */
  u16 attenCb;      /* initialAttenuation in centibels (0.1 dB) */
  i16 panTenths;    /* -500..+500 (0.1%) */
  i32 startOff;     /* generator sample offset relative to shdr.start */
  i32 endOff;       /* generator sample offset relative to shdr.end */
  i32 loopStartOff; /* generator sample offset relative to shdr.loopStart */
  i32 loopEndOff;   /* generator sample offset relative to shdr.loopEnd */
} Sf2Zone;

typedef struct {
  u16 bank;
  u8  prog;
  u8  pad;
  u16 head;
  u16 len;
} Sf2Preset;

typedef struct {
  u32 sdtaOffset;       /* file byte offset of smpl PCM data */
  u32 sdtaBytes;        /* byte length of smpl PCM data */
  u32 sampleCount;
  u32 zoneCount;
  u32 presetCount;
  u32 melodicPresetCount;
  u32 drumZoneCount;
  Sf2Sample samples[SF2_MAX_SAMPLES];
  Sf2Zone   zones[SF2_MAX_ZONES];
  Sf2Preset presets[SF2_MAX_PRESETS];
  u16 melodicHead[128];
  u16 melodicLen[128];
  u16 drumHead;
  u16 drumLen;
} Sf2Bank;

typedef struct {
  u32 lbaPhys;
  u16 cso;
  u16 eso;
  u16 delta;
  u8  looping;
  u8  extraAtten;   /* 0.375 dB steps */
  i16 panTenths;
} Sf2VoiceParams;

static u16 sf2_rd16(const u8 *p) {
  return (u16)((u16)p[0] | ((u16)p[1] << 8));
}

static i16 sf2_rds16(const u8 *p) {
  return (i16)sf2_rd16(p);
}

static u32 sf2_rd32(const u8 *p) {
  return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static int sf2_tag_eq(const u8 *p, const char t[4]) {
  return p[0] == (u8)t[0] && p[1] == (u8)t[1] &&
         p[2] == (u8)t[2] && p[3] == (u8)t[3];
}

typedef struct {
  u8  keyLo, keyHi;
  u8  velLo, velHi;
  i16 rootKey;       /* -1 if not overridden */
  i16 coarseTune;
  i16 fineTune;
  i16 attenCb;
  i16 panTenths;
  u8  loopMode;
  i32 startOff, endOff, loopStartOff, loopEndOff;
  i32 instId;        /* -1 if none */
  i32 sampleId;      /* -1 if none */
} Sf2GenState;

static void sf2_gen_init_inst(Sf2GenState *g) {
  g->keyLo = 0; g->keyHi = 127;
  g->velLo = 0; g->velHi = 127;
  g->rootKey = -1;
  g->coarseTune = 0; g->fineTune = 0;
  g->attenCb = 0; g->panTenths = 0;
  g->loopMode = 0;
  g->startOff = 0; g->endOff = 0;
  g->loopStartOff = 0; g->loopEndOff = 0;
  g->instId = -1; g->sampleId = -1;
}

static void sf2_gen_init_preset(Sf2GenState *g) {
  sf2_gen_init_inst(g);
}

static void sf2_apply_gen(Sf2GenState *g, u16 oper, u16 raw, int isPreset) {
  i16 sval = (i16)raw;
  switch (oper) {
  case 0:  g->startOff += sval; break;
  case 1:  g->endOff += sval; break;
  case 2:  g->loopStartOff += sval; break;
  case 3:  g->loopEndOff += sval; break;
  case 4:  g->startOff += (i32)sval * 32768; break;
  case 12: g->endOff += (i32)sval * 32768; break;
  case 17:
    if (isPreset) g->panTenths += sval;
    else g->panTenths = sval;
    break;
  case 41: g->instId = (i32)raw; break;
  case 43: g->keyLo = (u8)(raw & 0x7Fu); g->keyHi = (u8)((raw >> 8) & 0x7Fu); break;
  case 44: g->velLo = (u8)(raw & 0x7Fu); g->velHi = (u8)((raw >> 8) & 0x7Fu); break;
  case 45: g->loopStartOff += (i32)sval * 32768; break;
  case 48:
    if (isPreset) g->attenCb += sval;
    else g->attenCb = sval;
    break;
  case 50: g->loopEndOff += (i32)sval * 32768; break;
  case 51:
    if (isPreset) g->coarseTune += sval;
    else g->coarseTune = sval;
    break;
  case 52:
    if (isPreset) g->fineTune += sval;
    else g->fineTune = sval;
    break;
  case 53: g->sampleId = (i32)raw; break;
  case 54: g->loopMode = (u8)(raw & 3u); break;
  case 58: g->rootKey = sval; break;
  default: break;
  }
}

/* Parse an SF2 file buffer (or header+pdta) into `bank`.
 * `fileData` may be the entire SF2 file in memory, or if `fileLen` only
 * needs header/pdta, pass full file buffer. Returns 1 on success, 0 on error. */
static int sf2_parse(const u8 *buf, u32 len, Sf2Bank *bank) {
  fwt_zero(bank, sizeof(*bank));
  if (!buf || len < 12)
    return 0;
  if (!sf2_tag_eq(buf, "RIFF") || !sf2_tag_eq(buf + 8, "sfbk"))
    return 0;

  const u8 *phdr = 0, *pbag = 0, *pgen = 0;
  const u8 *inst = 0, *ibag = 0, *igen = 0, *shdr = 0;
  u32 phdrSz = 0, pbagSz = 0, pgenSz = 0;
  u32 instSz = 0, ibagSz = 0, igenSz = 0, shdrSz = 0;

  u32 pos = 12;
  while (pos + 8 <= len) {
    const u8 *ck = buf + pos;
    u32 ckSz = sf2_rd32(ck + 4);
    u32 dataPos = pos + 8;
    if (dataPos > len || ckSz > len - dataPos)
      break;
    if (sf2_tag_eq(ck, "LIST") && ckSz >= 4) {
      const u8 *lt = buf + dataPos;
      u32 sub = dataPos + 4;
      u32 end = dataPos + ckSz;
      if (sf2_tag_eq(lt, "sdta")) {
        while (sub + 8 <= end) {
          u32 ssz = sf2_rd32(buf + sub + 4);
          if (sub + 8 + ssz > end)
            break;
          if (sf2_tag_eq(buf + sub, "smpl")) {
            bank->sdtaOffset = sub + 8;
            bank->sdtaBytes = ssz;
          }
          sub += 8 + ssz + (ssz & 1u);
        }
      } else if (sf2_tag_eq(lt, "pdta")) {
        while (sub + 8 <= end) {
          u32 ssz = sf2_rd32(buf + sub + 4);
          if (sub + 8 + ssz > end)
            break;
          const u8 *sp = buf + sub + 8;
          if (sf2_tag_eq(buf + sub, "phdr")) { phdr = sp; phdrSz = ssz; }
          else if (sf2_tag_eq(buf + sub, "pbag")) { pbag = sp; pbagSz = ssz; }
          else if (sf2_tag_eq(buf + sub, "pgen")) { pgen = sp; pgenSz = ssz; }
          else if (sf2_tag_eq(buf + sub, "inst")) { inst = sp; instSz = ssz; }
          else if (sf2_tag_eq(buf + sub, "ibag")) { ibag = sp; ibagSz = ssz; }
          else if (sf2_tag_eq(buf + sub, "igen")) { igen = sp; igenSz = ssz; }
          else if (sf2_tag_eq(buf + sub, "shdr")) { shdr = sp; shdrSz = ssz; }
          sub += 8 + ssz + (ssz & 1u);
        }
      }
    }
    pos = dataPos + ckSz + (ckSz & 1u);
  }

  if (!bank->sdtaBytes || !phdr || !pbag || !pgen || !inst || !ibag || !igen || !shdr)
    return 0;

  u32 nPhdr = phdrSz / 38u;
  u32 nPbag = pbagSz / 4u;
  u32 nPgen = pgenSz / 4u;
  u32 nInst = instSz / 22u;
  u32 nIbag = ibagSz / 4u;
  u32 nIgen = igenSz / 4u;
  u32 nShdr = shdrSz / 46u;
  if (nPhdr < 2 || nInst < 2 || nShdr < 2)
    return 0;

  u32 totalSmpl = bank->sdtaBytes / 2u;
  u32 sc = nShdr - 1u; /* last entry is EOS */
  if (sc > SF2_MAX_SAMPLES)
    sc = SF2_MAX_SAMPLES;
  bank->sampleCount = sc;

  for (u32 i = 0; i < sc; i++) {
    const u8 *e = shdr + i * 46u;
    Sf2Sample *s = &bank->samples[i];
    s->start = sf2_rd32(e + 20);
    s->end = sf2_rd32(e + 24);
    s->loopStart = sf2_rd32(e + 28);
    s->loopEnd = sf2_rd32(e + 32);
    s->sampleRate = sf2_rd32(e + 36);
    s->origPitch = e[40];
    s->pitchCorr = (i8)e[41];
    s->sampleType = sf2_rd16(e + 44);
    if (s->end > totalSmpl) s->end = totalSmpl;
    if (s->start > s->end) s->start = s->end;
    if (s->sampleRate == 0) s->sampleRate = 44100u;
    if (s->origPitch > 127u) s->origPitch = 60u;
  }

  /* Two-pass preset walk:
   * Pass 0: GM bank 0 (0..127) and standard GM drum kit (bank 128, prog 0)
   *         so core GM voices are never starved by variation banks.
   * Pass 1: all GS/XG variation banks (1..127) and extra drum kits (128, 1..127). */
  for (int pass = 0; pass < 2; pass++)
  for (u32 pi = 0; pi + 1u < nPhdr; pi++) {
    const u8 *pe = phdr + pi * 38u;
    const u8 *peNext = phdr + (pi + 1u) * 38u;
    u16 presetNum = sf2_rd16(pe + 20);
    u16 bankNum = sf2_rd16(pe + 22);
    u16 pb0 = sf2_rd16(pe + 24);
    u16 pb1 = sf2_rd16(peNext + 24);
    if (pb1 > nPbag || pb0 >= pb1)
      continue;
    if (presetNum >= 128u || bankNum > 128u)
      continue;

    int isCoreDrum = (bankNum == 128u && presetNum == 0u);
    int isCoreMelodic = (bankNum == 0u);
    int isCore = isCoreDrum || isCoreMelodic;
    if ((pass == 0 && !isCore) || (pass == 1 && isCore))
      continue;

    int dup = 0;
    for (u32 k = 0; k < bank->presetCount; k++) {
      if (bank->presets[k].bank == bankNum && bank->presets[k].prog == (u8)presetNum) {
        dup = 1;
        break;
      }
    }
    if (dup || bank->presetCount >= SF2_MAX_PRESETS)
      continue;

    u16 zoneHead = (u16)bank->zoneCount;

    Sf2GenState pGlobal;
    sf2_gen_init_preset(&pGlobal);
    int hasPGlobal = 0;

    for (u32 pb = pb0; pb < pb1; pb++) {
      u16 pg0 = sf2_rd16(pbag + pb * 4u);
      u16 pg1 = (pb + 1u < nPbag) ? sf2_rd16(pbag + (pb + 1u) * 4u) : (u16)nPgen;
      if (pg1 > nPgen || pg0 > pg1)
        continue;

      Sf2GenState pz = hasPGlobal ? pGlobal : pGlobal;
      if (!hasPGlobal)
        sf2_gen_init_preset(&pz);
      pz.instId = -1;

      for (u32 pg = pg0; pg < pg1; pg++) {
        u16 oper = sf2_rd16(pgen + pg * 4u);
        u16 raw = sf2_rd16(pgen + pg * 4u + 2u);
        sf2_apply_gen(&pz, oper, raw, 1);
      }

      if (pz.instId < 0) {
        if (pb == pb0) {
          pGlobal = pz;
          hasPGlobal = 1;
        }
        continue;
      }

      u32 ii = (u32)pz.instId;
      if (ii + 1u >= nInst)
        continue;
      u16 ib0 = sf2_rd16(inst + ii * 22u + 20u);
      u16 ib1 = sf2_rd16(inst + (ii + 1u) * 22u + 20u);
      if (ib1 > nIbag || ib0 >= ib1)
        continue;

      Sf2GenState iGlobal;
      sf2_gen_init_inst(&iGlobal);
      int hasIGlobal = 0;

      for (u32 ib = ib0; ib < ib1; ib++) {
        u16 ig0 = sf2_rd16(ibag + ib * 4u);
        u16 ig1 = (ib + 1u < nIbag) ? sf2_rd16(ibag + (ib + 1u) * 4u) : (u16)nIgen;
        if (ig1 > nIgen || ig0 > ig1)
          continue;

        Sf2GenState iz = hasIGlobal ? iGlobal : iGlobal;
        if (!hasIGlobal)
          sf2_gen_init_inst(&iz);
        iz.sampleId = -1;

        for (u32 ig = ig0; ig < ig1; ig++) {
          u16 oper = sf2_rd16(igen + ig * 4u);
          u16 raw = sf2_rd16(igen + ig * 4u + 2u);
          sf2_apply_gen(&iz, oper, raw, 0);
        }

        if (iz.sampleId < 0) {
          if (ib == ib0) {
            iGlobal = iz;
            hasIGlobal = 1;
          }
          continue;
        }

        u32 sid = (u32)iz.sampleId;
        if (sid >= sc || bank->zoneCount >= SF2_MAX_ZONES)
          continue;
        Sf2Sample *s = &bank->samples[sid];
        /* Skip ROM samples and right-channel duplicates (keep mono=1, left=4) */
        if ((s->sampleType & 0x8000u) || s->sampleType == 2u)
          continue;

        /* Intersect preset and instrument key/vel ranges */
        u8 kLo = (iz.keyLo > pz.keyLo) ? iz.keyLo : pz.keyLo;
        u8 kHi = (iz.keyHi < pz.keyHi) ? iz.keyHi : pz.keyHi;
        u8 vLo = (iz.velLo > pz.velLo) ? iz.velLo : pz.velLo;
        u8 vHi = (iz.velHi < pz.velHi) ? iz.velHi : pz.velHi;
        if (kLo > kHi || vLo > vHi)
          continue;

        Sf2Zone *z = &bank->zones[bank->zoneCount++];
        z->sampleId = (u16)sid;
        z->keyLo = kLo;
        z->keyHi = kHi;
        z->velLo = vLo;
        z->velHi = vHi;
        z->rootKey = (iz.rootKey >= 0 && iz.rootKey <= 127)
                         ? (u8)iz.rootKey
                         : s->origPitch;
        z->loopMode = iz.loopMode;
        i32 tc = ((i32)iz.coarseTune + (i32)pz.coarseTune) * 100 +
                 (i32)iz.fineTune + (i32)pz.fineTune + (i32)s->pitchCorr;
        if (tc < -12000) tc = -12000;
        if (tc > 12000) tc = 12000;
        z->tuneCents = (i16)tc;
        i32 att = (i32)iz.attenCb + (i32)pz.attenCb;
        if (att < 0) att = 0;
        if (att > 1440) att = 1440;
        z->attenCb = (u16)att;
        i32 pan = (i32)iz.panTenths + (i32)pz.panTenths;
        if (pan < -500) pan = -500;
        if (pan > 500) pan = 500;
        z->panTenths = (i16)pan;
        z->startOff = iz.startOff;
        z->endOff = iz.endOff;
        z->loopStartOff = iz.loopStartOff;
        z->loopEndOff = iz.loopEndOff;
        s->used = 1;
      }
    }

    u16 added = (u16)(bank->zoneCount - zoneHead);
    if (added > 0) {
      Sf2Preset *pr = &bank->presets[bank->presetCount++];
      pr->bank = bankNum;
      pr->prog = (u8)presetNum;
      pr->pad = 0;
      pr->head = zoneHead;
      pr->len = added;
      if (isCoreDrum) {
        bank->drumHead = zoneHead;
        bank->drumLen = added;
        bank->drumZoneCount = added;
      } else if (isCoreMelodic) {
        bank->melodicHead[presetNum] = zoneHead;
        bank->melodicLen[presetNum] = added;
        bank->melodicPresetCount++;
      }
    }
  }

  return bank->zoneCount > 0;
}

/* 2^(k/12) * 65536 for k = 0..11 */
static const u32 SF2_SEMITONE_FP16[12] = {
  65536u, 69433u, 73562u, 77936u, 82570u, 87480u,
  92682u, 98193u, 104032u, 110218u, 116772u, 123715u
};

/* Compute ALi M5451 4.12 fixed-point phase step (delta = rate * 4096 / 48000).
 * `bend14` is signed 14-bit MIDI pitch bend (-8192..+8191).
 * `bendRangeCents` is half-range in cents (default 200 = +/-2 semitones). */
static u16 sf2_compute_delta_range(u32 sampleRate, u8 rootKey, u8 note,
                                   i16 bend14, i16 tuneCents,
                                   u16 bendRangeCents) {
  if (bendRangeCents > 4800u) bendRangeCents = 4800u;
  i32 bendCents = ((i32)bend14 * (i32)bendRangeCents) / 8192;
  i32 totalCents = ((i32)note - (i32)rootKey) * 100 + (i32)tuneCents + bendCents;

  i32 semitones = totalCents / 100;
  i32 remCents = totalCents - semitones * 100;
  if (remCents < 0) {
    remCents += 100;
    semitones -= 1;
  }

  i32 octs = semitones / 12;
  i32 st = semitones - octs * 12;
  if (st < 0) {
    st += 12;
    octs -= 1;
  }

  unsigned long long d = (((unsigned long long)sampleRate << 12) + 24000ull) / 48000ull;
  d = (d * (unsigned long long)SF2_SEMITONE_FP16[st] + 32768ull) >> 16;
  unsigned long long centFp16 = 65536ull + (unsigned long long)remCents * 38ull;
  d = (d * centFp16 + 32768ull) >> 16;

  if (octs > 0) {
    u32 sh = (octs > 8) ? 8u : (u32)octs;
    d <<= sh;
  } else if (octs < 0) {
    u32 sh = (-octs > 12) ? 12u : (u32)(-octs);
    d >>= sh;
  }

  if (d < 1ull) return 1u;
  if (d > 0xFFFEull) return 0xFFFEu;
  return (u16)d;
}

static u16 sf2_compute_delta(u32 sampleRate, u8 rootKey, u8 note,
                             i16 bend14, i16 tuneCents) {
  return sf2_compute_delta_range(sampleRate, rootKey, note, bend14, tuneCents, 200u);
}

static const Sf2Preset *sf2_find_preset(const Sf2Bank *bank, u16 bankNum, u8 prog) {
  for (u32 i = 0; i < bank->presetCount; i++) {
    if (bank->presets[i].bank == bankNum && bank->presets[i].prog == prog)
      return &bank->presets[i];
  }
  return 0;
}

/* Resolve preset using explicit GM/GS/XG bank and drum-kit rules:
 * - XG drum bank (CC0=127): try (127, prog) -> (128, prog) -> (127, 0) -> (128, 0).
 * - Channel 10 (ch=9): try (128, prog) -> (bankMsb, prog) -> (127, prog) -> (128, 0).
 * - Melodic channels: try (bankMsb, prog) -> (bankLsb, prog) -> (0, prog) -> (0, 0). */
static const Sf2Zone *sf2_find_zone_bank(const Sf2Bank *bank, u8 ch,
                                         u8 bankMsb, u8 bankLsb, u8 prog,
                                         u8 note, u8 vel) {
  u8 p = prog & 0x7Fu;
  u8 msb = bankMsb & 0x7Fu;
  u8 lsb = bankLsb & 0x7Fu;
  int isDrum = (ch == 9u || msb == 127u);
  const Sf2Preset *pr = 0;

  if (msb == 127u) {
    pr = sf2_find_preset(bank, 127u, p);
    if (!pr) pr = sf2_find_preset(bank, 128u, p);
    if (!pr) pr = sf2_find_preset(bank, 127u, 0u);
    if (!pr) pr = sf2_find_preset(bank, 128u, 0u);
  } else if (ch == 9u) {
    pr = sf2_find_preset(bank, 128u, p);
    if (!pr && msb) pr = sf2_find_preset(bank, msb, p);
    if (!pr) pr = sf2_find_preset(bank, 127u, p);
    if (!pr) pr = sf2_find_preset(bank, 128u, 0u);
  } else {
    if (msb) pr = sf2_find_preset(bank, msb, p);
    if (!pr && lsb) pr = sf2_find_preset(bank, lsb, p);
    if (!pr) pr = sf2_find_preset(bank, 0u, p);
    if (!pr) pr = sf2_find_preset(bank, 0u, 0u);
  }

  u16 head = pr ? pr->head : 0u;
  u16 len = pr ? pr->len : 0u;
  if (len == 0) {
    if (isDrum) {
      head = bank->drumHead;
      len = bank->drumLen;
    } else {
      head = bank->melodicHead[p];
      len = bank->melodicLen[p];
      if (len == 0) {
        head = bank->melodicHead[0];
        len = bank->melodicLen[0];
      }
    }
  }
  if (len == 0)
    return 0;

  /* Pass 1: exact key + velocity match */
  for (u16 i = 0; i < len; i++) {
    const Sf2Zone *z = &bank->zones[head + i];
    if (note >= z->keyLo && note <= z->keyHi &&
        vel >= z->velLo && vel <= z->velHi)
      return z;
  }
  /* Pass 2: exact key match (any velocity) */
  for (u16 i = 0; i < len; i++) {
    const Sf2Zone *z = &bank->zones[head + i];
    if (note >= z->keyLo && note <= z->keyHi)
      return z;
  }
  if (isDrum)
    return 0; /* don't substitute wrong percussion sound */

  /* Pass 3: closest melodic key */
  const Sf2Zone *best = &bank->zones[head];
  u8 bestDist = 255u;
  for (u16 i = 0; i < len; i++) {
    const Sf2Zone *z = &bank->zones[head + i];
    u8 dist = (note < z->keyLo) ? (u8)(z->keyLo - note) : (u8)(note - z->keyHi);
    if (dist < bestDist) {
      bestDist = dist;
      best = z;
    }
  }
  return best;
}

static const Sf2Zone *sf2_find_zone(const Sf2Bank *bank, u8 ch, u8 prog,
                                    u8 note, u8 vel) {
  return sf2_find_zone_bank(bank, ch, 0u, 0u, prog, note, vel);
}

static int sf2_resolve_voice_range(const Sf2Bank *bank, const Sf2Zone *z,
                                   u8 note, i16 bend14, int isDrum,
                                   u16 bendRangeCents, Sf2VoiceParams *out) {
  if (!z || z->sampleId >= bank->sampleCount)
    return 0;
  const Sf2Sample *s = &bank->samples[z->sampleId];
  if (!s->dmaPhys || s->dmaLenSamples < 4u)
    return 0;

  i32 relStart = z->startOff;
  i32 relEnd = (i32)s->dmaLenSamples + z->endOff;
  if (relStart < 0) relStart = 0;
  if (relEnd > (i32)s->dmaLenSamples) relEnd = (i32)s->dmaLenSamples;
  if (relEnd <= relStart + 4)
    return 0;

  i32 relLoopS = (i32)(s->loopStart - s->start) + z->loopStartOff;
  i32 relLoopE = (i32)(s->loopEnd - s->start) + z->loopEndOff;
  int looping = !isDrum && (z->loopMode == 1u || z->loopMode == 3u) &&
                relLoopS >= relStart && relLoopE > relLoopS + 8 &&
                relLoopE <= relEnd;

#define SF2_MAX_LOOP_SAMPLES 65535u
#define SF2_XFADE_MAX        512u
#define SF2_XFADE_MIN        32u
#define SF2_SEAM_THRESH      128

  u32 baseOff, lenSamples;
  if (looping) {
    baseOff = (u32)relLoopS;
    lenSamples = (u32)(relLoopE - relLoopS);
  } else {
    baseOff = (u32)relStart;
    lenSamples = (u32)(relEnd - relStart);
  }
  if (lenSamples > SF2_MAX_LOOP_SAMPLES)
    lenSamples = SF2_MAX_LOOP_SAMPLES;
  if (lenSamples < 4u)
    return 0;

  out->lbaPhys = s->dmaPhys + baseOff * 2u;
  out->cso = 0;
  out->eso = (u16)(lenSamples - 1u);
  out->delta = sf2_compute_delta_range(s->sampleRate, z->rootKey, note, bend14,
                                       z->tuneCents, bendRangeCents);
  out->looping = (u8)(looping ? 1u : 0u);
  u32 ea = ((u32)z->attenCb * 4u) / 15u;
  out->extraAtten = (u8)(ea > 120u ? 120u : ea);
  out->panTenths = z->panTenths;
  return 1;
}

static int sf2_resolve_voice(const Sf2Bank *bank, const Sf2Zone *z,
                             u8 note, i16 bend14, int isDrum,
                             Sf2VoiceParams *out) {
  return sf2_resolve_voice_range(bank, z, note, bend14, isDrum, 200u, out);
}

/* Smooth the effective hardware loop seam for a 16-bit PCM upload chunk.
 *
 * The ALi M5451 ESO register is 16-bit (max 65535 samples), so any SF2 loop
 * longer than 65535 samples wraps at relLoopS + 65535 rather than relLoopE,
 * producing a hard single-sample amplitude step. Native SF2 loops with a
 * seam step > SF2_SEAM_THRESH are also smoothed.
 *
 * Strategy (preserving full sample rate and exact pitch):
 * 1. If relLoopS >= 32: crossfade the last xfade samples before effLoopE
 *    from src[effLoopE - xfade + k] into src[relLoopS - xfade + k], which
 *    flows continuously into src[relLoopS] at the hardware wrap.
 * 2. Else if effLoopE + 32 <= lenSamples: crossfade the first xfade samples
 *    at relLoopS from src[effLoopE + k] into src[relLoopS + k], so
 *    src[effLoopE - 1] flows continuously into dst[relLoopS].
 * 3. Fallback: linearly distribute the seam delta across the last xfade
 *    samples before effLoopE. */
static void sf2_smooth_loop_chunk(u8 *dstChunk, u32 chunkStart, u32 chunkSamples,
                                  const u8 *srcPcm, u32 lenSamples,
                                  u32 relLoopS, u32 relLoopE) {
  if (!dstChunk || !srcPcm || !chunkSamples || lenSamples < 256u)
    return;
  if (relLoopS >= lenSamples || relLoopE > lenSamples || relLoopE <= relLoopS + 8u)
    return;

  u32 origLoopLen = relLoopE - relLoopS;
  u32 effLoopLen = (origLoopLen > SF2_MAX_LOOP_SAMPLES) ? SF2_MAX_LOOP_SAMPLES : origLoopLen;
  if (effLoopLen < 256u)
    return;

  u32 effLoopE = relLoopS + effLoopLen;
  i32 endVal = (i32)sf2_rds16(srcPcm + (effLoopE - 1u) * 2u);
  i32 startVal = (i32)sf2_rds16(srcPcm + relLoopS * 2u);
  i32 seamDiff = startVal - endVal;
  if (seamDiff < 0) seamDiff = -seamDiff;
  if (origLoopLen <= SF2_MAX_LOOP_SAMPLES && seamDiff <= SF2_SEAM_THRESH)
    return;

  u32 maxFade = effLoopLen / 8u;
  if (maxFade > SF2_XFADE_MAX) maxFade = SF2_XFADE_MAX;

  u32 chunkEnd = chunkStart + chunkSamples;
  if (relLoopS >= SF2_XFADE_MIN) {
    u32 xfade = (relLoopS < maxFade) ? relLoopS : maxFade;
    u32 winS = effLoopE - xfade;
    u32 winE = effLoopE;
    u32 lo = (chunkStart > winS) ? chunkStart : winS;
    u32 hi = (chunkEnd < winE) ? chunkEnd : winE;
    for (u32 idx = lo; idx < hi; idx++) {
      u32 k = idx - winS;
      u32 w = k + 1u;
      i32 a = (i32)sf2_rds16(srcPcm + idx * 2u);
      i32 b = (i32)sf2_rds16(srcPcm + (relLoopS - xfade + k) * 2u);
      i32 out = (a * (i32)(xfade + 1u - w) + b * (i32)w) / (i32)(xfade + 1u);
      u32 o = (idx - chunkStart) * 2u;
      dstChunk[o] = (u8)(out & 0xFF);
      dstChunk[o + 1u] = (u8)((out >> 8) & 0xFF);
    }
  } else if (effLoopE + SF2_XFADE_MIN <= lenSamples) {
    u32 avail = lenSamples - effLoopE;
    u32 xfade = (avail < maxFade) ? avail : maxFade;
    u32 winS = relLoopS;
    u32 winE = relLoopS + xfade;
    u32 lo = (chunkStart > winS) ? chunkStart : winS;
    u32 hi = (chunkEnd < winE) ? chunkEnd : winE;
    for (u32 idx = lo; idx < hi; idx++) {
      u32 k = idx - winS;
      u32 w = k + 1u;
      i32 a = (i32)sf2_rds16(srcPcm + (effLoopE + k) * 2u);
      i32 b = (i32)sf2_rds16(srcPcm + idx * 2u);
      i32 out = (a * (i32)(xfade + 1u - w) + b * (i32)w) / (i32)(xfade + 1u);
      u32 o = (idx - chunkStart) * 2u;
      dstChunk[o] = (u8)(out & 0xFF);
      dstChunk[o + 1u] = (u8)((out >> 8) & 0xFF);
    }
  } else {
    u32 xfade = maxFade;
    u32 winS = effLoopE - xfade;
    u32 winE = effLoopE;
    i32 delta = startVal - endVal;
    u32 lo = (chunkStart > winS) ? chunkStart : winS;
    u32 hi = (chunkEnd < winE) ? chunkEnd : winE;
    for (u32 idx = lo; idx < hi; idx++) {
      u32 k = idx - winS;
      u32 w = k + 1u;
      i32 a = (i32)sf2_rds16(srcPcm + idx * 2u);
      i32 out = a + (delta * (i32)w) / (i32)(xfade + 1u);
      if (out > 32767) out = 32767;
      if (out < -32768) out = -32768;
      u32 o = (idx - chunkStart) * 2u;
      dstChunk[o] = (u8)(out & 0xFF);
      dstChunk[o + 1u] = (u8)((out >> 8) & 0xFF);
    }
  }
}

#endif /* SF2_CORE_H */
