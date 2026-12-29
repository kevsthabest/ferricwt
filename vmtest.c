#include <assert.h>
#include "vmmpu.h"
static VmMpu port;
void init(void) { fwt_zero(&port,sizeof port); }
unsigned read_port(unsigned addr) {
  assert(addr==0x330 || addr==0x331);
  return addr==0x330 ? mpu_input(&port) : mpu_status(&port);
}
void write_port(unsigned addr,unsigned value) {
  assert(addr==0x330 || addr==0x331);
  if (addr==0x330) mpu_data(&port,value);
  else mpu_command(&port,value);
}
unsigned take(void) {
  u32 event;
  return mpu_take(&port,&event)?event:0;
}
int main(void) {
  VmMpu other={0};
  init();
  mpu_command(&port,0x3f);
  assert(mpu_input(&port)==0xfe && mpu_input(&port)==0xff);
  u8 bytes[]={0x90,60,0xf8,100,61,0,0xc1,5,6,0xf0,1,2,0xf7,7};
  for(unsigned i=0;i<sizeof bytes;i++) mpu_data(&port,bytes[i]);
  assert(take()==0x643c90 && take()==0x3d90);
  assert(take()==0x5c1 && take()==0x6c1 && !take());
  mpu_data(&port,0xd0);
  for(unsigned i=0;i<=MPU_DEPTH;i++) mpu_data(&port,3);
  assert(port.overruns==1 && take()==MPU_SILENCE && !take());
  assert(!other.uart && !other.count && !other.silence);
  mpu_data(&port,0x90);
  mpu_data(&port,60);
  mpu_reset(&port);
  assert(take()==MPU_SILENCE && !take() && !port.partial);
  mpu_command(&port,0x3f);
  assert(mpu_input(&port)==0xfe);
  u8 gs[]={0xf0,0x41,0x10,0x42,0xf8,0x12,0x40,0x00,0x7f,0x00,0x41,0xf7};
  for(unsigned i=0;i<sizeof gs;i++) mpu_data(&port,gs[i]);
  assert(take()==MPU_SILENCE && !take());
  u8 xg[]={0xf0,0x43,0x10,0x4c,0x00,0x00,0x7e,0x00,0xf7};
  for(unsigned i=0;i<sizeof xg;i++) mpu_data(&port,xg[i]);
  assert(take()==MPU_SILENCE && !take());
  return 0;
}
