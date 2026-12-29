/* One instance per DOS VM. No host calls or direct hardware access.
 * Single producer/consumer under caller serialization. Overflow invalidates
 * the queue and schedules a reset so a dropped note-off cannot leave a voice.
 * Supports both UART mode (0x3F) and Intelligent-mode MPU-401 command/response
 * + direct MIDI/SysEx send (0xD0..0xD7, 0xDF, 0xAC/AD/AF, 0xE0..0xEF). */
#ifndef VMMPU_H
#define VMMPU_H
#include "ferricwt_proto.h"
#define MPU_DEPTH    128u
#define MPU_RX_DEPTH 16u
#define MPU_SILENCE  0x1000000u
typedef struct {
  u32 queue[MPU_DEPTH], head, count, overruns;
  u8  rx[MPU_RX_DEPTH], rxHead, rxCount;
  u8  uart, status, first, partial, silence, gm;
  u8  cmdParam, wantData, wantSysex, tempo, timebase, activeTracks;
} VmMpu;

static void mpu_rx_push(VmMpu *m,u8 v) {
  if (m->rxCount<MPU_RX_DEPTH) {
    m->rx[(m->rxHead+m->rxCount++)&(MPU_RX_DEPTH-1u)]=v;
  }
}

static void mpu_reset(VmMpu *m) {
  m->head=m->count=0;
  m->rxHead=m->rxCount=0;
  m->gm=m->uart=m->status=m->partial=0;
  m->cmdParam=m->wantData=m->wantSysex=m->activeTracks=0;
  m->tempo=100u;
  m->timebase=120u;
  m->silence=1;
}

static void mpu_command(VmMpu *m,u8 cmd) {
  if (cmd==0xff) {
    mpu_reset(m);
    mpu_rx_push(m,0xfe);
    return;
  }
  if (cmd==0x3f) {
    m->uart=1;
    m->cmdParam=m->wantData=m->wantSysex=0;
    mpu_rx_push(m,0xfe);
    return;
  }
  if (m->uart) return;
  m->cmdParam=m->wantData=m->wantSysex=m->partial=0;
  if (cmd>=0xd0 && cmd<=0xd7) {
    m->wantData=1;
    mpu_rx_push(m,0xfe);
  } else if (cmd==0xdf) {
    m->wantSysex=1;
    mpu_rx_push(m,0xfe);
  } else if ((cmd>=0xe0 && cmd<=0xe2) || cmd==0xe4 ||
             cmd==0xe6 || cmd==0xe7 || (cmd>=0xec && cmd<=0xef)) {
    m->cmdParam=cmd;
    mpu_rx_push(m,0xfe);
  } else if (cmd==0xac) {
    mpu_rx_push(m,0xfe);
    mpu_rx_push(m,0x15); /* Roland MPU-401 v1.5 */
  } else if (cmd==0xad) {
    mpu_rx_push(m,0xfe);
    mpu_rx_push(m,0x01); /* Revision 1 */
  } else if (cmd==0xaf) {
    mpu_rx_push(m,0xfe);
    mpu_rx_push(m,m->tempo ? m->tempo : 100u);
  } else if ((cmd>=0xa0 && cmd<=0xa7) || cmd==0xab) {
    mpu_rx_push(m,0xfe);
    mpu_rx_push(m,0x00);
  } else if (cmd>=0xc2 && cmd<=0xc8) {
    m->timebase=(u8)((cmd-0xc0)*24u);
    mpu_rx_push(m,0xfe);
  } else if (cmd==0x05 || cmd==0x15 || cmd==0x30 || cmd==0xb9) {
    m->silence=1;
    mpu_rx_push(m,0xfe);
  } else if (cmd<=0x3e || (cmd>=0x80 && cmd<=0x97) || cmd==0xb8) {
    mpu_rx_push(m,0xfe);
  }
}

static u8 mpu_status(const VmMpu *m) { return m->rxCount ? 0u : 0x80u; }

static u8 mpu_input(VmMpu *m) {
  if (!m->rxCount) return 0xff;
  u8 v=m->rx[m->rxHead];
  m->rxHead=(u8)((m->rxHead+1u)&(MPU_RX_DEPTH-1u));
  --m->rxCount;
  return v;
}

/* Feed one byte into the GM/GS/XG SysEx recognizer. Returns 1 if consumed. */
static int mpu_sysex_step(VmMpu *m,u8 b) {
  static const u8 gm_s[]={0x7e,0x80,0x09,0x01,0xf7};
  static const u8 gs_s[]={0x41,0x80,0x42,0x12,0x40,0x00,0x7f,0x00,0x41,0xf7};
  static const u8 xg_s[]={0x43,0x80,0x4c,0x00,0x00,0x7e,0x00,0xf7};
  if (b==0xf0) {
    m->status=m->partial=0;
    m->gm=1;
    return 1;
  }
  if (!m->gm) return 0;
  if (m->gm==1) {
    if (b==0x7e) { m->gm=0x11; return 1; }
    if (b==0x41) { m->gm=0x21; return 1; }
    if (b==0x43) { m->gm=0x31; return 1; }
    m->gm=0;
    return 0;
  }
  u8 mode=m->gm>>4, pos=m->gm&15;
  const u8 *seq=(mode==1)?gm_s:(mode==2)?gs_s:xg_s;
  u8 len=(mode==1)?5u:(mode==2)?10u:8u;
  u8 want=seq[pos];
  if ((want==0x80 && b<128) || b==want) {
    if ((u8)(pos+1)==len) {
      u8 keepUart=m->uart;
      mpu_reset(m);
      m->uart=keepUart;
      return 1;
    }
    m->gm=(u8)((mode<<4)|(pos+1));
    return 1;
  }
  m->gm=0;
  return 0;
}

/* Queue one MIDI channel byte. Returns 1 when a complete event was enqueued. */
static int mpu_midi_byte(VmMpu *m,u8 b) {
  if (b&128) {
    m->status=b<0xf0 ? b : 0;
    m->partial=0;
    return 0;
  }
  if (!m->status) return 0;
  if (m->count==MPU_DEPTH) {
    ++m->overruns;
    u8 keepUart=m->uart;
    mpu_reset(m);
    m->uart=keepUart;
    return 1;
  }
  u32 event=m->status;
  if ((m->status&0xe0)==0xc0) event|=(u32)b<<8;
  else if (!m->partial) { m->first=b; m->partial=1; return 0; }
  else {
    event|=((u32)m->first<<8)|((u32)b<<16);
    m->partial=0;
  }
  m->queue[(m->head+m->count++)%MPU_DEPTH]=event;
  return 1;
}

static void mpu_data(VmMpu *m,u8 b) {
  if (!m->uart) {
    if (m->cmdParam) {
      if (m->cmdParam==0xe0) m->tempo=b;
      else if (m->cmdParam==0xec) m->activeTracks=b;
      m->cmdParam=0;
      return;
    }
    if (m->wantSysex) {
      if (b>=0xf8) return;
      mpu_sysex_step(m,b);
      if (b==0xf7) m->wantSysex=0;
      return;
    }
    if (m->wantData) {
      if (b>=0xf8) return;
      if (mpu_midi_byte(m,b)) m->wantData=0;
      return;
    }
    return;
  }
  if (b==0xff) { mpu_reset(m); m->uart=1; return; }
  if (b>=0xf8) return;
  if (mpu_sysex_step(m,b)) return;
  mpu_midi_byte(m,b);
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
