/* smf_core.h - Freestanding Standard MIDI File (.MID Format 0/1) parser and
 * multi-track chronological event merger. Zero libc/floating-point dependencies. */
#ifndef SMF_CORE_H
#define SMF_CORE_H

#include "ferricwt_proto.h"

#define SMF_MAX_TRACKS 32u

typedef struct {
  const u8 *data;
  u32 len;
  u32 pos;
  u32 nextTick;
  u8  runningStatus;
  u8  ended;
} SmfTrack;

typedef struct {
  u16 format;
  u16 trackCount;
  u16 division;       /* ticks per quarter note */
  u32 usPerQuarter;   /* current tempo, default 500000 (120 BPM) */
  u32 curTick;
  unsigned long long curTimeUs;
  char title[96];
  SmfTrack tracks[SMF_MAX_TRACKS];
} SmfPlayer;

typedef struct {
  u32 timeMs;
  u8  status;         /* MIDI status byte (0x80..0xEF) */
  u8  data1;
  u8  data2;
} SmfEvent;

static u16 smf_be16(const u8 *p) {
  return (u16)(((u16)p[0] << 8) | (u16)p[1]);
}

static u32 smf_be32(const u8 *p) {
  return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | (u32)p[3];
}

static int smf_read_vlq(SmfTrack *t, u32 *out) {
  u32 v = 0;
  for (u32 i = 0; i < 4; i++) {
    if (t->pos >= t->len) {
      t->ended = 1;
      return 0;
    }
    u8 b = t->data[t->pos++];
    v = (v << 7) | (u32)(b & 0x7Fu);
    if (!(b & 0x80u)) {
      *out = v;
      return 1;
    }
  }
  t->ended = 1;
  return 0;
}

static int smf_init(SmfPlayer *p, const u8 *buf, u32 len) {
  fwt_zero(p, sizeof(*p));
  if (!buf || len < 14)
    return 0;
  if (buf[0] != 'M' || buf[1] != 'T' || buf[2] != 'h' || buf[3] != 'd')
    return 0;
  u32 hdrLen = smf_be32(buf + 4);
  if (hdrLen < 6 || hdrLen > len - 8u)
    return 0;

  p->format = smf_be16(buf + 8);
  u16 nTracks = smf_be16(buf + 10);
  p->division = smf_be16(buf + 12);
  if (p->format > 1u || nTracks == 0 || (p->division & 0x8000u) || p->division == 0)
    return 0;
  p->usPerQuarter = 500000u;

  u32 pos = 8u + hdrLen;
  u32 loaded = 0;
  while (pos + 8 <= len && loaded < SMF_MAX_TRACKS && loaded < nTracks) {
    u32 ckLen = smf_be32(buf + pos + 4);
    u32 dataPos = pos + 8;
    if (dataPos > len || ckLen > len - dataPos)
      break;
    if (buf[pos] == 'M' && buf[pos + 1] == 'T' &&
        buf[pos + 2] == 'r' && buf[pos + 3] == 'k') {
      SmfTrack *t = &p->tracks[loaded++];
      t->data = buf + dataPos;
      t->len = ckLen;
      t->pos = 0;
      t->runningStatus = 0;
      t->ended = 0;
      u32 dt = 0;
      if (smf_read_vlq(t, &dt))
        t->nextTick = dt;
    }
    pos = dataPos + ckLen;
  }

  p->trackCount = (u16)loaded;
  return loaded > 0;
}

/* Yield the next chronological MIDI channel event.
 * Returns 1 if an event was produced, 0 when all tracks have ended. */
static int smf_next_event(SmfPlayer *p, SmfEvent *ev) {
  for (;;) {
    int best = -1;
    u32 bestTick = 0xFFFFFFFFu;
    for (u32 i = 0; i < p->trackCount; i++) {
      if (!p->tracks[i].ended && p->tracks[i].nextTick < bestTick) {
        bestTick = p->tracks[i].nextTick;
        best = (int)i;
      }
    }
    if (best < 0)
      return 0;

    if (bestTick > p->curTick) {
      u32 dt = bestTick - p->curTick;
      p->curTimeUs += ((unsigned long long)dt * (unsigned long long)p->usPerQuarter) /
                      (unsigned long long)p->division;
      p->curTick = bestTick;
    }

    SmfTrack *t = &p->tracks[best];
    if (t->pos >= t->len) {
      t->ended = 1;
      continue;
    }

    u8 b = t->data[t->pos];
    u8 status;
    if (b & 0x80u) {
      status = b;
      t->pos++;
      if (status < 0xF0u)
        t->runningStatus = status;
    } else {
      status = t->runningStatus;
      if (status < 0x80u) {
        t->ended = 1;
        continue;
      }
    }

    int emit = 0;
    if (status == 0xFFu) {
      /* Meta event */
      if (t->pos >= t->len) { t->ended = 1; continue; }
      u8 mtype = t->data[t->pos++];
      u32 mlen = 0;
      if (!smf_read_vlq(t, &mlen) || mlen > t->len - t->pos) {
        t->ended = 1;
        continue;
      }
      if (mtype == 3 && !p->title[0]) {
        u32 n = 0;
        for (u32 i = 0; i < mlen && n < sizeof(p->title)-1; ++i) {
          u8 c = t->data[t->pos+i];
          if (c >= 32 && (n || c != ' ')) p->title[n++] = (char)c;
        }
        p->title[n] = 0;
      }
      if (mtype == 0x2Fu) {
        t->ended = 1;
        continue;
      }
      if (mtype == 0x51u && mlen == 3u) {
        u32 tempo = ((u32)t->data[t->pos] << 16) |
                    ((u32)t->data[t->pos + 1] << 8) |
                    (u32)t->data[t->pos + 2];
        if (tempo >= 10000u && tempo <= 5000000u)
          p->usPerQuarter = tempo;
      }
      t->pos += mlen;
    } else if (status == 0xF0u || status == 0xF7u) {
      /* SysEx */
      u32 slen = 0;
      if (!smf_read_vlq(t, &slen) || slen > t->len - t->pos) {
        t->ended = 1;
        continue;
      }
      t->pos += slen;
    } else if (status >= 0x80u && status <= 0xEFu) {
      u8 kind = status & 0xF0u;
      u8 d1 = 0, d2 = 0;
      if (t->pos >= t->len) { t->ended = 1; continue; }
      d1 = t->data[t->pos++] & 0x7Fu;
      if (kind != 0xC0u && kind != 0xD0u) {
        if (t->pos >= t->len) { t->ended = 1; continue; }
        d2 = t->data[t->pos++] & 0x7Fu;
      }
      ev->timeMs = (u32)(p->curTimeUs / 1000ull);
      ev->status = status;
      ev->data1 = d1;
      ev->data2 = d2;
      emit = 1;
    } else {
      t->ended = 1;
      continue;
    }

    if (!t->ended) {
      u32 dt = 0;
      if (smf_read_vlq(t, &dt))
        t->nextTick += dt;
    }

    if (emit)
      return 1;
  }
}

#endif /* SMF_CORE_H */
