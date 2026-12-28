/* One instance per DOS VM. No host calls or direct hardware access.
 * Single producer/consumer under caller serialization. Overflow invalidates
 * the queue and schedules a reset so a dropped note-off cannot leave a voice. */
#ifndef VMMPU_H
#define VMMPU_H
#include "ferricwt_proto.h"
#define MPU_DEPTH 128u
#define MPU_SILENCE 0x1000000u
typedef struct {
  u32 queue[MPU_DEPTH], head, count, overruns;
  u8 uart, ack, status, first, partial, silence, gm;
} VmMpu;
static void mpu_reset(VmMpu *m) {
  m->head=m->count=0;
  m->gm=m->uart=m->ack=m->status=m->partial=0;
  m->silence=1;
}
static void mpu_command(VmMpu *m,u8 cmd) {
  if (cmd==0xff) mpu_reset(m);
  else if (cmd==0x3f) m->uart=1;
  else return;
  m->ack=1;
}
static u8 mpu_status(const VmMpu *m) { return m->ack ? 0 : 0x80; }
static u8 mpu_input(VmMpu *m) {
  if (!m->ack) return 0xff;
  m->ack=0;
  return 0xfe;
}
static void mpu_data(VmMpu *m,u8 b) {
  if (!m->uart) return;
  if (b==0xff) { mpu_reset(m); m->uart=1; return; }
  if (b>=0xf8) return;
  /* Universal non-realtime GM System On. Ignore interleaved clocks. */
  if (b==0xf0) {
    m->status=m->partial=0;
    m->gm=1;
    return;
  }
  if (m->gm) {
    if (m->gm==5 && b==0xf7) {
      mpu_reset(m);
      m->uart=1;
      return;
    }
    if ((m->gm==1 && b==0x7e) || (m->gm==2 && b<128) ||
        (m->gm==3 && b==9) || (m->gm==4 && b==1)) {
      ++m->gm;
      return;
    }
    m->gm=0;
  }
  if (b&128) {
    m->status=b<0xf0 ? b : 0;
    m->partial=0;
    return;
  }
  if (!m->status) return;
  if (m->count==MPU_DEPTH) {
    ++m->overruns;
    mpu_reset(m);
    m->uart=1;
    return;
  }
  u32 event=m->status;
  if ((m->status&0xe0)==0xc0) event|=(u32)b<<8;
  else if (!m->partial) { m->first=b; m->partial=1; return; }
  else {
    event|=((u32)m->first<<8)|((u32)b<<16);
    m->partial=0;
  }
  m->queue[(m->head+m->count++)%MPU_DEPTH]=event;
}
static int mpu_take(VmMpu *m,u32 *out) {
  if (m->silence) { m->silence=0; *out=MPU_SILENCE; return 1; }
  if (!m->count) return 0;
  *out=m->queue[m->head];
  m->head=(m->head+1)%MPU_DEPTH;
  --m->count;
  return 1;
}
#endif
