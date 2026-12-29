#include <assert.h>
#include "fm_core.h"
static Bridge b;
static OplBatch r;
static void reg(unsigned index,unsigned v,u32 now) {
  port_io(&b,2,0x388,4,index,now);
  port_io(&b,2,0x389,4,v,now);
}
int main(void) {
  assert(sizeof r==296);
  b.client=1;
  reg(4,96,0); reg(4,128,0);
  reg(2,255,0); reg(4,33,0xffffffd0);
  assert(!port_io(&b,2,0x388,0,0,47));
  assert(port_io(&b,2,0x228,0,0,48)==192);
  reg(4,96,50); reg(4,128,50);
  reg(3,255,50); reg(4,66,50);
  assert(!port_io(&b,2,0x388,0,0,431));
  assert(port_io(&b,2,0x388,0,0,432)==160);
  assert(!b.used);
  for (unsigned i=0;i<OPLIO_RING;i++) reg(32,i,i);
  snapshot(&b,&r,1,1);
  assert(r.count==32 && r.data[31].value==0x201f);
  for (int i=0;i<33;i++) reg(33,i,42);
  assert(b.lost && !b.used && port_io(&b,2,0x388,0,0,1)==255);
  end_vm(&b,2);
  assert(!b.owner && b.exits==1);
}
