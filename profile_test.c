#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "profile_core.h"

int main(void) {
  static const char sec[] =
      "DOOM=SC55.SF2\0"
      "DOOM 2 = YAMAHA.SF2, 85\0"
      "DESCENT=YAMAHA.SF2,120\0"
      "BADVOL=SC55.SF2,abc\0"
      "EMPTYVAL=\0"
      "=NOKEY.SF2\0"
      "MEDIA PLAYER=SC55.SF2,0\0"
      "\0";

  ProfileTable t;
  profile_parse_section(&t, sec);
  assert(t.count == 5u);
  assert(strcmp(t.entries[0].key, "DOOM") == 0);
  assert(strcmp(t.entries[0].bank, "SC55.SF2") == 0);
  assert(t.entries[0].vol == -1);

  assert(strcmp(t.entries[1].key, "DOOM 2") == 0);
  assert(strcmp(t.entries[1].bank, "YAMAHA.SF2") == 0);
  assert(t.entries[1].vol == 85);

  assert(strcmp(t.entries[2].key, "DESCENT") == 0);
  assert(t.entries[2].vol == 100); /* clamped */

  assert(strcmp(t.entries[3].key, "BADVOL") == 0);
  assert(strcmp(t.entries[3].bank, "SC55.SF2") == 0);
  assert(t.entries[3].vol == -1); /* malformed volume ignored safely */

  assert(strcmp(t.entries[4].key, "MEDIA PLAYER") == 0);
  assert(t.entries[4].vol == 0); /* mute allowed */

  /* Case-insensitive substring match */
  const ProfileEntry *m = profile_match_title(&t, "MS-DOS Prompt - doom");
  assert(m && strcmp(m->bank, "SC55.SF2") == 0);

  /* Longest match wins: "DOOM 2" beats "DOOM" */
  m = profile_match_title(&t, "MS-DOS Prompt - DOOM 2: Hell on Earth");
  assert(m && strcmp(m->key, "DOOM 2") == 0 && strcmp(m->bank, "YAMAHA.SF2") == 0 && m->vol == 85);

  m = profile_match_title(&t, "Windows Media Player");
  assert(m && strcmp(m->key, "MEDIA PLAYER") == 0 && m->vol == 0);

  assert(profile_match_title(&t, "Notepad") == NULL);
  assert(profile_match_title(&t, "") == NULL);
  assert(profile_match_title(&t, NULL) == NULL);

  printf("PASS: profile_core\n");
  return 0;
}
