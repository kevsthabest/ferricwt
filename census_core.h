/* census_core.h - Pure C 32-channel telemetry accumulator and CLI parser
 * for the read-only ALi M5451 channel census (CENSUS.EXE). */
#ifndef CENSUS_CORE_H
#define CENSUS_CORE_H

#include "ferricwt_proto.h"

typedef struct {
  u32 samples;
  u32 startUnion;
  u32 aintenUnion;
  u32 aintUnion;
  u32 hits[32];
} CensusStats;

static void census_init(CensusStats *s) {
  fwt_zero(s, sizeof(*s));
}

static void census_record(CensusStats *s, u32 regStart, u32 regAinten, u32 regAint) {
  s->samples++;
  s->startUnion |= regStart;
  s->aintenUnion |= regAinten;
  s->aintUnion |= regAint;
  u32 active = regStart | regAinten;
  for (u32 ch = 0; ch < 32u; ch++) {
    if (active & (1u << ch))
      s->hits[ch]++;
  }
}

static u32 census_touched(const CensusStats *s) {
  return s->startUnion | s->aintenUnion | s->aintUnion;
}

static void census_merge(CensusStats *dst, const CensusStats *src) {
  dst->samples += src->samples;
  dst->startUnion |= src->startUnion;
  dst->aintenUnion |= src->aintenUnion;
  dst->aintUnion |= src->aintUnion;
  for (u32 ch = 0; ch < 32u; ch++)
    dst->hits[ch] += src->hits[ch];
}

/* Parse command line after program name:
 *   ""             -> 0  (automated 4-leg WinMM/Capture/DirectSound census)
 *   "/W"           -> 30 (passive watch mode, 30 seconds)
 *   "/W <1..300>"  -> N  (passive watch mode, N seconds)
 *   anything else  -> -1 (invalid arguments; fail closed) */
static int census_parse_args(const char *cmd) {
  if (!cmd) return 0;
  /* Skip executable token (quoted or unquoted). */
  while (*cmd == ' ' || *cmd == '\t') cmd++;
  if (*cmd == '"') {
    cmd++;
    while (*cmd && *cmd != '"') cmd++;
    if (*cmd == '"') cmd++;
  } else {
    while (*cmd && *cmd != ' ' && *cmd != '\t') cmd++;
  }
  while (*cmd == ' ' || *cmd == '\t') cmd++;
  if (!*cmd) return 0;

  if ((cmd[0] != '/' && cmd[0] != '-') || (cmd[1] != 'W' && cmd[1] != 'w'))
    return -1;
  cmd += 2;
  if (*cmd && *cmd != ' ' && *cmd != '\t')
    return -1;
  while (*cmd == ' ' || *cmd == '\t') cmd++;
  if (!*cmd) return 30;

  u32 secs = 0;
  if (*cmd < '0' || *cmd > '9') return -1;
  while (*cmd >= '0' && *cmd <= '9') {
    secs = secs * 10u + (u32)(*cmd - '0');
    if (secs > 300u) return -1;
    cmd++;
  }
  while (*cmd == ' ' || *cmd == '\t') cmd++;
  if (*cmd || secs < 1u) return -1;
  return (int)secs;
}

#endif /* CENSUS_CORE_H */
