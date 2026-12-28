#include <assert.h>
#include <string.h>
#include "smf_core.h"
int main(void) {
  unsigned char song[]={
    'M','T','h','d',0,0,0,6,0,0,0,1,0,96,
    'M','T','r','k',0,0,0,23,
    0,255,3,7,' ','T','e','s','t',13,10,
    0,176,7,100,96,176,11,90,0,255,47,0
  };
  SmfPlayer p;
  SmfEvent e;
  assert(smf_init(&p,song,sizeof song));
  assert(smf_next_event(&p,&e) && !strcmp(p.title,"Test"));
  assert(smf_next_event(&p,&e) && e.timeMs==500);
  assert(!smf_next_event(&p,&e));
  assert(smf_init(&p,song,sizeof song) && !p.title[0]);
  song[24]=1;
  assert(smf_next_event(&p,&e) && !p.title[0]);
  memset(song+4,255,4);
  assert(!smf_init(&p,song,sizeof song));
  return 0;
}
