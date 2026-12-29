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
  /* Intelligent-mode MPU-401: reset exits UART, version/rev/tempo queries */
  mpu_command(&port,0xff);
  assert(mpu_status(&port)==0 && mpu_input(&port)==0xfe && !port.uart);
  assert(take()==MPU_SILENCE && !take());
  mpu_command(&port,0xac);
  assert(mpu_input(&port)==0xfe && mpu_input(&port)==0x15 && mpu_status(&port)==0x80);
  mpu_command(&port,0xad);
  assert(mpu_input(&port)==0xfe && mpu_input(&port)==0x01);
  mpu_command(&port,0xe0);
  assert(mpu_input(&port)==0xfe);
  mpu_data(&port,120);
  mpu_command(&port,0xaf);
  assert(mpu_input(&port)==0xfe && mpu_input(&port)==120);
  /* 0xD0 Want to Send Data: short MIDI note on + program change */
  mpu_command(&port,0xd0);
  assert(mpu_input(&port)==0xfe);
  mpu_data(&port,0x90); mpu_data(&port,64); mpu_data(&port,100);
  mpu_data(&port,99); /* stray byte after wantData completes is ignored */
  assert(take()==0x644090 && !take());
  mpu_command(&port,0xd1);
  assert(mpu_input(&port)==0xfe);
  mpu_data(&port,0xc2); mpu_data(&port,48);
  assert(take()==0x30c2 && !take());
  /* 0xDF Want to Send SysEx (GS Reset) + 0x30 All Notes Off */
  mpu_command(&port,0xdf);
  assert(mpu_input(&port)==0xfe);
  for(unsigned i=0;i<sizeof gs;i++) mpu_data(&port,gs[i]);
  assert(take()==MPU_SILENCE && !take());
  mpu_command(&port,0x30);
  assert(mpu_input(&port)==0xfe && take()==MPU_SILENCE && !take());
  return 0;
}
