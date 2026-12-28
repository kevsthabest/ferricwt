#include <assert.h>
#include "mpu_core.h"
static Bridge b;
static FmBatch r;
void init(void) {
  fwt_zero(&b,sizeof b);
  b.client=1;
}
unsigned read_port(unsigned p) { return port_io(&b,17,p,0,0); }
void write_port(unsigned p,unsigned v) { port_io(&b,17,p,4,v); }
unsigned take(void) {
  u32 v;
  return mpu_take(&b.uart,&v)?v:0;
}
static void send(const u8 *bytes,unsigned n) {
  while(n--) write_port(0x330,*bytes++);
}
int main(void) {
  assert(read_port(0x331)==255);
  init();
  assert(read_port(0x331)==128);
  write_port(0x331,0x3f);
  assert(read_port(0x330)==0xfe);
  assert(port_io(&b,18,0x331,0,0)==255);
  port_io(&b,18,0x331,4,0xff);
  end_vm(&b,18);
  assert(b.owner==17 && b.denied==2);
  const u8 note[]={0x90,60,99};
  const u8 gm[]={0xf0,0x7e,0x7f,9,1,0xf7};
  const u8 other[]={0xf0,0x7e,0x7f,9,2,0xf7};
  send(note,sizeof note);
  send(other,sizeof other);
  assert(take()==0x633c90 && !take());
  send(note,sizeof note);
  send(gm,sizeof gm);
  send(note,sizeof note);
  snapshot(&b,&r,1,0);
  assert(!r.count && r.active);
  snapshot(&b,&r,1,1);
  assert(r.count==2 && r.words[0]==FM_RESET && r.words[1]==0x633c90);
  for(unsigned i=0;i<64;i++) send(note,sizeof note);
  snapshot(&b,&r,1,1);
  assert(r.count==FM_LIMIT);
  end_vm(&b,17);
  end_vm(&b,17);
  snapshot(&b,&r,1,1);
  assert(r.count==1 && r.words[0]==FM_RESET && r.exits==1 && !r.active);
  assert(read_port(0x331)==128);
  port_io(&b,18,0x331,4,0x3f);
  assert(b.owner==18);
  return 0;
}
