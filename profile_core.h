/* profile_core.h - Freestanding per-game SoundFont profile parser and
 * window-title matcher for Ferric Audio Manager (Stage 1.3).
 * Parses GetPrivateProfileSectionA("Profiles", ...) double-NUL buffers:
 *   KEY=BANK.SF2        (switch bank only)
 *   KEY=BANK.SF2,85     (switch bank and MIDI volume 0..100) */
#ifndef PROFILE_CORE_H
#define PROFILE_CORE_H

#include "ferricwt_proto.h"

#define PROFILE_MAX       32u
#define PROFILE_KEY_MAX   48u
#define PROFILE_BANK_MAX  64u

typedef struct {
  char key[PROFILE_KEY_MAX];
  char bank[PROFILE_BANK_MAX];
  int  vol; /* -1 = leave volume unchanged, 0..100 = override MIDI volume */
} ProfileEntry;

typedef struct {
  u32 count;
  ProfileEntry entries[PROFILE_MAX];
} ProfileTable;

static char prof_lower(char c) {
  return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
}

static u32 prof_len(const char *s) {
  u32 n = 0;
  while (s[n]) n++;
  return n;
}

static int prof_contains_ci(const char *haystack, const char *needle) {
  if (!haystack || !needle || !needle[0]) return 0;
  for (u32 i = 0; haystack[i]; i++) {
    u32 j = 0;
    while (needle[j] && haystack[i + j] &&
           prof_lower(haystack[i + j]) == prof_lower(needle[j])) {
      j++;
    }
    if (!needle[j]) return 1;
  }
  return 0;
}

static void prof_trim_copy(char *dst, u32 cap, const char *src, u32 len) {
  while (len && (*src == ' ' || *src == '\t')) { src++; len--; }
  while (len && (src[len - 1] == ' ' || src[len - 1] == '\t')) len--;
  if (len >= cap) len = cap - 1u;
  for (u32 i = 0; i < len; i++) dst[i] = src[i];
  dst[len] = 0;
}

/* Parse a Win32 GetPrivateProfileSectionA double-NUL-terminated buffer. */
static void profile_parse_section(ProfileTable *t, const char *buf) {
  fwt_zero(t, sizeof(*t));
  if (!buf) return;
  const char *p = buf;
  while (*p && t->count < PROFILE_MAX) {
    u32 lineLen = prof_len(p);
    /* Find '=' separator */
    u32 eq = 0;
    while (eq < lineLen && p[eq] != '=') eq++;
    if (eq > 0 && eq + 1u < lineLen) {
      ProfileEntry e;
      fwt_zero(&e, sizeof(e));
      e.vol = -1;
      prof_trim_copy(e.key, PROFILE_KEY_MAX, p, eq);

      const char *val = p + eq + 1u;
      u32 valLen = lineLen - eq - 1u;
      /* Optional ",<vol>" suffix */
      u32 comma = 0;
      while (comma < valLen && val[comma] != ',') comma++;
      prof_trim_copy(e.bank, PROFILE_BANK_MAX, val, comma);

      if (comma + 1u < valLen) {
        const char *vs = val + comma + 1u;
        u32 vlen = valLen - comma - 1u;
        while (vlen && (*vs == ' ' || *vs == '\t')) { vs++; vlen--; }
        while (vlen && (vs[vlen - 1] == ' ' || vs[vlen - 1] == '\t')) vlen--;
        if (vlen > 0) {
          u32 v = 0;
          int ok = 1;
          for (u32 i = 0; i < vlen; i++) {
            if (vs[i] < '0' || vs[i] > '9') { ok = 0; break; }
            v = v * 10u + (u32)(vs[i] - '0');
            if (v > 100u) v = 100u;
          }
          if (ok) e.vol = (int)v;
        }
      }

      if (e.key[0] && e.bank[0])
        t->entries[t->count++] = e;
    }
    p += lineLen + 1u;
  }
}

/* Match a window title against the profile table.
 * Case-insensitive substring match; longest matching key wins (e.g. "DOOM 2" > "DOOM").
 * Returns pointer to matching ProfileEntry or NULL if no match. */
static const ProfileEntry *profile_match_title(const ProfileTable *t, const char *title) {
  if (!t || !title || !title[0]) return 0;
  const ProfileEntry *best = 0;
  u32 bestLen = 0;
  for (u32 i = 0; i < t->count; i++) {
    u32 klen = prof_len(t->entries[i].key);
    if (klen > bestLen && prof_contains_ci(title, t->entries[i].key)) {
      best = &t->entries[i];
      bestLen = klen;
    }
  }
  return best;
}

#endif /* PROFILE_CORE_H */
