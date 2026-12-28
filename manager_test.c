#include <assert.h>
#include "manager_core.h"
static u32 calls,last;
static void play(u32 event) { ++calls; last=event; }
int main(void) {
  Router r={0};
  FmBatch p={0};
  p.id=FM_ID; p.installed=p.armed=p.active=1;
  assert(!connect_windows(&r));
  r.mode=LOADING;
  assert(!consume(&r,&p,play));
  r.mode=IDLE;
  p.count=2; p.words[0]=FM_RESET; p.words[1]=0x403c90;
  assert(consume(&r,&p,play) && calls==2 && last==0x403c90);
  assert(!connect_windows(&r) && !available(&r));
  p.active=0; p.count=1; p.exits=1;
  assert(consume(&r,&p,play) && last==FM_RESET && available(&r));
  assert(r.dos==1 && r.resets==2 && r.exits==1);
  r.session=65535;
  assert(connect_windows(&r)==1 && current(&r,1));
  assert(!connect_windows(&r) && !consume(&r,&p,play));
  r.mode=IDLE;
  assert(!current(&r,1) && connect_windows(&r)==2 && !current(&r,1));
  r.mode=IDLE;
  new_arm(&r);
  p.overruns=1;
  assert(!consume(&r,&p,play) && r.overflows==1 && r.exits==2);
  p.count=FM_LIMIT+1;
  assert(!consume(&r,&p,play) && calls==3);
  return 0;
}
