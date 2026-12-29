#include "fm_api.h"
#define OPLIO_RING 2048
typedef struct {
  u32 client, writes, denied, lost, exits;
  /* Clear only session state on VM exit. */
  u32 owner, head, used, start[2], period[2];
  u8 index[2], reload[2], control, flags;
  OplWrite queue[OPLIO_RING];
} Bridge;

static void end_vm(Bridge *b,u32 vm) {
  if (vm && b->owner==vm) {
    ++b->exits;
    fwt_zero(&b->owner,(u32)((u8*)b->queue-(u8*)&b->owner));
  }
}
static u32 interval(Bridge *b,unsigned i) {
  /* PIT ticks rounded up for 80/320 us per increment. */
  return ((256u-b->reload[i])*(i?381818u:95455u)+999u)/1000u;
}
static void update(Bridge *b,u32 now) {
  for (unsigned i=0;i<2;i++) {
    u8 bit=0x40u>>i;
    if ((b->control&(1u<<i)) && !(b->control&bit) &&
        now-b->start[i]>=b->period[i]) b->flags|=bit;
  }
}
static void timer(Bridge *b,u8 val,u32 now) {
  update(b,now);
  if (val&128) b->flags=0;
  else b->flags&=~(val&0x60);
  for (unsigned i=0;i<2;i++) {
    u8 run=1u<<i;
    if ((val&128) || ((val&run) && !(b->control&run))) {
      b->start[i]=now;
      b->period[i]=interval(b,i);
    }
  }
  if (!(val&128)) b->control=val;
}
/* Byte writes only. OPL3 status ID is zero. No physical I/O. */
static u8 port_io(Bridge *b,u32 vm,u32 port,u32 out,u8 v,u32 now) {
  if (!b->client || !vm || b->lost || (b->owner && b->owner!=vm)) {
    ++b->denied;
    return out?v:255;
  }
  unsigned high=port>=0x38a;
  if (!out) {
    if (high || (port&1)) return 255;
    update(b,now);
    return b->flags ? (0x80|b->flags) : 0;
  }
  b->owner=vm;
  if (!(port&1)) { b->index[high]=v; return v; }
  u32 reg=(high<<8)|b->index[high];
  if (reg==2 || reg==3) b->reload[reg-2]=v;
  else if (reg==4) timer(b,v,now);
  else if (b->used==OPLIO_RING) {
    ++b->lost;
    b->used=0;
  } else {
    OplWrite *p=&b->queue[(b->head+b->used++)&(OPLIO_RING-1)];
    p->tick=now;
    p->value=(reg<<8)|v;
    ++b->writes;
  }
  return v;
}
static void snapshot(Bridge *b,OplBatch *r,u32 installed,int drain) {
  r->magic=OPLIO_MAGIC;
  r->installed=installed;
  r->armed=b->client!=0;
  r->active=b->owner!=0;
  r->writes=b->writes;
  r->denied=b->denied;
  r->lost=b->lost;
  r->exits=b->exits;
  r->count=0;
  while (drain && b->used && r->count<OPLIO_MAX) {
    r->data[r->count++]=b->queue[b->head];
    b->head=(b->head+1)&(OPLIO_RING-1);
    --b->used;
  }
}
