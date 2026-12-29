/* Safe DOS auto-release heuristics for Ferric Audio Manager.
 *
 * The two DOS bridges are intentionally asymmetric:
 * - FERRIMPU (DOS MIDI) receives explicit reset events (0xFF or GM/GS/XG
 *   SysEx reset) when games exit to a DOS prompt. Auto-release requires
 *   reset-seen followed by sustained silence so quiet passages mid-game
 *   never disarm playback.
 * - FERRICFM (DOS FM) has no explicit reset command. Auto-release requires
 *   both zero new OPL register writes and zero rendered PCM output (peak==0)
 *   for a conservative window so sustained notes or decays never cut off.
 *
 * Both respect an explicit off switch (AutoRelease=0 in FAM.INI). */
#ifndef AUTORELEASE_CORE_H
#define AUTORELEASE_CORE_H
#include "ferricwt_proto.h"

#define AR_MIN_SEC        5
#define AR_MAX_SEC        120
#define AR_MIDI_DEFAULT_S 10
#define AR_FM_DEFAULT_S   15
#define AR_FM_BLOCKS_PER_SEC 100u /* 10 ms per 480-frame 48 kHz block */

static int ar_clamp_sec(int sec, int defSec) {
  if (sec <= 0) return defSec;
  if (sec < AR_MIN_SEC) return AR_MIN_SEC;
  if (sec > AR_MAX_SEC) return AR_MAX_SEC;
  return sec;
}

typedef struct {
  u8  seenReset;
  u32 lastTick;
  u32 releases;
} MidiAutoRelease;

static void midi_ar_reset(MidiAutoRelease *a) {
  a->seenReset = 0;
  a->lastTick = 0;
}

/* Any non-reset MIDI event clears seenReset so a reset between tracks
 * never triggers a release once the next track begins. */
static void midi_ar_on_event(MidiAutoRelease *a, int isReset, u32 nowMs) {
  a->lastTick = nowMs;
  a->seenReset = isReset ? 1u : 0u;
}

static int midi_ar_should_release(const MidiAutoRelease *a, int enabled,
                                  int dosActive, u32 nowMs, u32 timeoutMs) {
  if (!enabled || !dosActive || !a->seenReset || !timeoutMs) return 0;
  return (u32)(nowMs - a->lastTick) >= timeoutMs;
}

typedef struct {
  u32 lastWrites;
  u32 silentBlocks;
  u32 releases;
} FmAutoRelease;

static void fm_ar_reset(FmAutoRelease *a) {
  a->lastWrites = 0;
  a->silentBlocks = 0;
}

/* Called once per rendered 10 ms FM block when playing (not during Test FM).
 * Returns 1 when both writes have stopped and rendered PCM has been silent
 * for limitBlocks consecutive blocks. */
static int fm_ar_step(FmAutoRelease *a, int enabled, int playing,
                      u32 writes, u32 peak, u32 limitBlocks) {
  if (!enabled || !playing || !limitBlocks) {
    a->silentBlocks = 0;
    a->lastWrites = writes;
    return 0;
  }
  if (writes != a->lastWrites || peak > 0) {
    a->lastWrites = writes;
    a->silentBlocks = 0;
    return 0;
  }
  ++a->silentBlocks;
  if (a->silentBlocks >= limitBlocks) {
    a->silentBlocks = 0;
    ++a->releases;
    return 1;
  }
  return 0;
}
#endif
