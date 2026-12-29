/* Pilot only. One worker owns the VxD handle, chip, wave device and buffers. */
#include "fm_api.h"
#include "fm_render.h"
#define SLOTS 8
#define CAPACITY 4096
#define BLOCK_TICKS 11932u
static HWND fmLabel,fmState;
static HANDLE fmWorker;
static volatile LONG fmQuit,fmCommand,fmLevel=50;
static volatile DWORD fmWrites,fmExits,fmDry,fmDenied,fmError,fmConflict,fmOpenError,fmPeak;
static volatile LONG fmReady,fmPlaying;
static HANDLE fmDevice=INVALID_HANDLE_VALUE;
static HWAVEOUT wave;
static WAVEHDR hdr[SLOTS];
static int16_t audio[SLOTS][2*FRAMES];
static opl3_chip chip;
static OplWrite pending[CAPACITY];
static unsigned first,queued,slot,prepared,inflight,testing,cursor;
static void fmStopWave(void) {
  if (wave) {
    waveOutReset(wave);
    for (unsigned i=0;i<prepared;i++) waveOutUnprepareHeader(wave,&hdr[i],sizeof(WAVEHDR));
    waveOutClose(wave);
    wave=NULL;
  }
  prepared=inflight=slot=testing=first=queued=0;
  fmPlaying=0;
  fmPeak=0;
}
static int fmStartWave(unsigned now) {
  WAVEFORMATEX fmt={WAVE_FORMAT_PCM,2,RATE,RATE*4,4,16,0};
  OPL3_Reset(&chip,RATE);
  cursor=now-SLOTS*BLOCK_TICKS;
  MMRESULT e=waveOutOpen(&wave,WAVE_MAPPER,&fmt,0,0,CALLBACK_NULL);
  if (e) { wave=NULL; fmError=e; return 0; }
  fwt_zero(hdr,sizeof hdr);
  for (;prepared<SLOTS;prepared++) {
    WAVEHDR *h=hdr+prepared;
    h->lpData=(LPSTR)audio[prepared];
    h->dwBufferLength=sizeof audio[0];
    e=waveOutPrepareHeader(wave,h,sizeof *h);
    if (e) { fmError=e; return 0; }
  }
  fmPlaying=1;
  return 1;
}
static void fmBlock(int16_t *dest) {
  unsigned pos=0;
  while (queued) {
    OplWrite *w=pending+first;
    int dt=(int)(w->tick-cursor);
    if (dt>=(int)BLOCK_TICKS) break;
    unsigned offset=dt>0?(unsigned)dt*FRAMES/BLOCK_TICKS:0;
    if (offset>pos) OPL3_GenerateStream(&chip,dest+2*pos,offset-pos);
    if (offset>pos) pos=offset;
    OPL3_WriteRegBuffered(&chip,w->value>>8,(u8)w->value);
    first=(first+1)%CAPACITY;
    --queued;
  }
  OPL3_GenerateStream(&chip,dest+2*pos,FRAMES-pos);
  volume(dest,fmLevel);
  DWORD peak=0;
  for (unsigned i=0;i<2*FRAMES;i++) {
    int s=dest[i];
    DWORD a=(DWORD)(s<0?-s:s);
    if (a>peak) peak=a;
  }
  fmPeak=peak;
  cursor+=BLOCK_TICKS;
}
static void fmPump(unsigned now) {
  /* Reclaim only completed buffers, in submission order. */
  if (inflight) {
    while (inflight && (hdr[(slot+SLOTS-inflight)%SLOTS].dwFlags&WHDR_DONE)) --inflight;
    if (!inflight && testing!=1) ++fmDry;
  }
  if (testing==1 && !inflight) { fmStopWave(); return; }
  if (!testing) {
    int want=(int)(SLOTS-inflight)*(int)BLOCK_TICKS;
    int lead=(int)(now-cursor)-want;
    if (lead>4*(int)BLOCK_TICKS || lead<-2*(int)BLOCK_TICKS)
      cursor=now-(unsigned)want;
  }
  while (inflight<SLOTS && testing!=1) {
    if (testing==21) OPL3_WriteRegBuffered(&chip,0xb0,0x11);
    fmBlock(audio[slot]);
    MMRESULT e=waveOutWrite(wave,hdr+slot,sizeof *hdr);
    if (e) { fmError=e; return; }
    ++inflight;
    slot=(slot+1)%SLOTS;
    if (testing) --testing;
  }
}
static int fmRequest(DWORD code,OplBatch *r) {
  DWORD n=0;
  if (!DeviceIoControl(fmDevice,code,NULL,0,r,sizeof *r,&n,NULL)) {
    fmError=GetLastError();
    return 0;
  }
  if (n!=sizeof *r || r->magic!=OPLIO_MAGIC || r->count>OPLIO_MAX) {
    fmError=13;
    return 0;
  }
  return 1;
}
static void fmDisconnect(void) {
  fmReady=0;
  if (fmDevice!=INVALID_HANDLE_VALUE) CloseHandle(fmDevice);
  fmDevice=INVALID_HANDLE_VALUE;
  fmStopWave();
}
static void fmConnect(void) {
  OplBatch r;
  fmWrites=fmExits=fmDenied=fmConflict=fmError=fmOpenError=fmDry=fmPeak=0;
  fmDevice=CreateFileA("\\\\.\\FERRICFM",0,0,NULL,0,0,NULL);
  if (fmDevice==INVALID_HANDLE_VALUE) { fmOpenError=GetLastError(); return; }
  if (!fmRequest(OPLIO_INFO,&r)) return;
  if (r.installed!=1) { fmConflict=r.installed; fmError=21; return; }
  if (fmRequest(OPLIO_ARM,&r)) fmReady=1;
}
static DWORD WINAPI fmRun(void *arg) {
  (void)arg;
  fmConnect();
  while (!fmQuit) {
    LONG cmd=InterlockedExchange(&fmCommand,0);
    if (cmd==2) { fmDisconnect(); fmConnect(); }
    if (cmd==1 && !wave && !fmError && fmStartWave(0)) {
      testing=81;
      tone(&chip,0);
    }
    OplBatch r;
    r.now=0;
    if (fmReady && !fmError) {
      for (int i=0;i<16;i++) {
        if (!fmRequest(OPLIO_PULL,&r)) break;
        if (r.exits!=fmExits || (testing && r.count)) fmStopWave();
        fmExits=r.exits;
        fmWrites=r.writes;
        fmDenied=r.denied;
        if (r.lost || queued+r.count>CAPACITY) { fmError=111; break; }
        for (unsigned j=0;j<r.count;j++) pending[(first+queued++)%CAPACITY]=r.data[j];
        if (r.count<OPLIO_MAX) break;
      }
      if (!wave && queued && !fmError) fmStartWave(r.now);
    }
    if (wave && !fmError) fmPump(r.now);
    if (fmError && (wave || fmDevice!=INVALID_HANDLE_VALUE)) fmDisconnect();
    Sleep(wave || fmReady?1:20);
  }
  fmDisconnect();
  return 0;
}
static void fmDisplay(void) {
  char line[180];
  wsprintfA(line,"FM volume  %ld%%",fmLevel);
  SetWindowTextA(fmLabel,line);
  if (fmConflict) wsprintfA(line,"FM conflict at %03lXh. %s",fmConflict&65535,
      fmConflict&65536?"Rollback failed!":"Driver inactive.");
  else if (fmError) wsprintfA(line,"FM stopped (error %lu). Check device and reset.",fmError);
  else if (fmReady) wsprintfA(line,"FM %s   Writes %lu   Exits %lu\r\nDenied %lu   Gaps %lu   Peak %lu",
      fmPlaying?"playing":"ready",fmWrites,fmExits,fmDenied,fmDry,fmPeak);
  else wsprintfA(line,"FM %s   Driver unavailable (%lu)\r\nGaps %lu   Peak %lu",
      fmPlaying?"test":"host only",fmOpenError,fmDry,fmPeak);
  SetWindowTextA(fmState,line);
}
