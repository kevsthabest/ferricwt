/* Serialized by the host. The Windows MIDI session cookie is carried by
 * FERRICWT.DRV in every posted message. Never accept late packets. */
#include "mpu_api.h"
enum Mode { EMPTY, LOADING, IDLE, WINDOWS_MIDI, DOS_MIDI, STOPPING };
typedef struct {
  enum Mode mode;
  u16 session;
  u32 windows, dos, exits, denied, overflows, resets;
  u32 lastExits, lastDenied, lastOverflow;
} Router;
static int available(const Router *r) {
  return r->mode==IDLE || r->mode==EMPTY;
}
static u16 connect_windows(Router *r) {
  if (r->mode!=IDLE) return 0;
  if (++r->session==0) ++r->session;
  r->mode=WINDOWS_MIDI;
  return r->session;
}
static int current(const Router *r,u32 cookie) {
  return r->mode==WINDOWS_MIDI && cookie==r->session;
}
static void new_arm(Router *r) {
  r->lastExits=r->lastDenied=r->lastOverflow=0;
}
static int valid_batch(const FmBatch *p) {
  return p->id==FM_ID && p->installed==1 && p->armed && p->count<=FM_LIMIT;
}
/* Each B1 reset is delivered ahead of any subsequent note. */
static int consume(Router *r,const FmBatch *p,void (*play)(u32)) {
  if ((r->mode!=IDLE && r->mode!=DOS_MIDI) || !valid_batch(p)) return 0;
  r->exits+=p->exits-r->lastExits;
  r->denied+=p->denied-r->lastDenied;
  r->overflows+=p->overruns-r->lastOverflow;
  r->lastExits=p->exits;
  r->lastDenied=p->denied;
  r->lastOverflow=p->overruns;
  if (p->overruns) return 0;
  for (u32 i=0;i<p->count;++i) {
    u32 v=p->words[i];
    if (v==FM_RESET) ++r->resets;
    else ++r->dos;
    play(v);
  }
  r->mode=p->active?DOS_MIDI:IDLE;
  return 1;
}
static int vol_clamp(int pct) {
  if (pct<0) return 0;
  if (pct>100) return 100;
  return pct;
}
static u32 vol_to_atten(int pct) {
  pct=vol_clamp(pct);
  return pct ? (u32)((100-pct)*2) : 255u;
}
static int winmm_to_pct(u32 vol) {
  u32 avg=((vol&0xffffu)+(vol>>16))>>1;
  u32 pct=(avg*100u+32767u)/65535u;
  return vol_clamp((int)pct);
}
static u32 pct_to_winmm(int pct) {
  u32 s=((u32)vol_clamp(pct)*65535u+50u)/100u;
  return s|(s<<16);
}

