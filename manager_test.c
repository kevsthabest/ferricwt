#include <assert.h>
#include "manager_core.h"
#include "autorelease_core.h"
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
  assert(vol_clamp(-5)==0 && vol_clamp(0)==0 && vol_clamp(50)==50 && vol_clamp(150)==100);
  assert(vol_to_atten(0)==255u && vol_to_atten(1)==198u && vol_to_atten(10)==180u &&
         vol_to_atten(30)==140u && vol_to_atten(50)==100u && vol_to_atten(100)==0u);
  for (int v=1;v<100;++v) assert(vol_to_atten(v)>vol_to_atten(v+1));
  assert(pct_to_winmm(0)==0u && pct_to_winmm(100)==0xffffffffu);
  assert(winmm_to_pct(0u)==0 && winmm_to_pct(0xffffffffu)==100);
  assert(winmm_to_pct(0x80008000u)==50 && winmm_to_pct(0xffff0000u)==50);
  for (int v=0;v<=100;++v) assert(winmm_to_pct(pct_to_winmm(v))==v);

  /* Stage 1.5: Safe DOS auto-release heuristics */
  assert(ar_clamp_sec(0,10)==10 && ar_clamp_sec(-3,15)==15);
  assert(ar_clamp_sec(2,10)==5 && ar_clamp_sec(30,10)==30 && ar_clamp_sec(999,10)==120);

  /* MIDI: quiet passage without reset never releases */
  MidiAutoRelease mar={0};
  midi_ar_on_event(&mar,0,1000u);
  assert(!midi_ar_should_release(&mar,1,1,100000u,10000u));

  /* MIDI: reset followed by new note clears seenReset */
  midi_ar_on_event(&mar,1,2000u);
  assert(!midi_ar_should_release(&mar,1,1,11999u,10000u));
  midi_ar_on_event(&mar,0,5000u);
  assert(!midi_ar_should_release(&mar,1,1,50000u,10000u));

  /* MIDI: reset followed by sustained silence releases; respects off-switch & wrap */
  midi_ar_on_event(&mar,1,0xfffff000u);
  assert(!midi_ar_should_release(&mar,0,1,0x00003000u,10000u)); /* off-switch */
  assert(!midi_ar_should_release(&mar,1,0,0x00003000u,10000u)); /* not DOS */
  assert(!midi_ar_should_release(&mar,1,1,0x0000170fu,10000u)); /* 9999 ms */
  assert(midi_ar_should_release(&mar,1,1,0x00001710u,10000u));  /* 10000 ms across wrap */

  /* FM: active writes or non-zero PCM peak reset silent counter */
  FmAutoRelease far={0};
  for (int i=0;i<5;++i) assert(!fm_ar_step(&far,1,1,100u,0u,10u));
  assert(!fm_ar_step(&far,1,1,100u,42u,10u) && far.silentBlocks==0);
  for (int i=0;i<9;++i) assert(!fm_ar_step(&far,1,1,100u,0u,10u));
  assert(!fm_ar_step(&far,1,1,101u,0u,10u) && far.silentBlocks==0);
  /* Off-switch prevents release */
  for (int i=0;i<20;++i) assert(!fm_ar_step(&far,0,1,101u,0u,10u));
  /* 10 consecutive silent blocks with unchanged writes trigger release */
  for (int i=0;i<9;++i) assert(!fm_ar_step(&far,1,1,101u,0u,10u));
  assert(fm_ar_step(&far,1,1,101u,0u,10u) && far.releases==1 && far.silentBlocks==0);
  return 0;
}
