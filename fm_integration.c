/* Execute the pilot worker against a deterministic WinMM and IOCTL harness.
 * Simulate a completed buffer every 10 ms and advance the VTD clock.
 * Win98 scheduling and wave-device coexistence still require the laptop. */
#include <assert.h>
#include <stdio.h>
#include "fm_core.h"
typedef void *HANDLE,*HWAVEOUT,*HWND;
typedef unsigned DWORD,MMRESULT;
typedef int LONG;
typedef char *LPSTR;
typedef struct { int format,ch,rate,bytes,align,bits,extra; } WAVEFORMATEX;
typedef struct { LPSTR lpData; unsigned dwBufferLength,dwFlags; } WAVEHDR;
#define WINAPI
#define INVALID_HANDLE_VALUE ((void*)-1)
#define WHDR_DONE 1
#define WAVE_FORMAT_PCM 1
#define WAVE_MAPPER -1
#define CALLBACK_NULL 0
#define CreateFileA(...) ((void*)1)
#define GetLastError() 87
#define SetWindowTextA(...) ((void)0)
#define wsprintfA(...) ((void)0)
static Bridge sim;
static unsigned now,submitted,signal,openCount,failWrite;
static WAVEHDR *buffers[8];
static LONG InterlockedExchange(volatile LONG *v,LONG next) {
  LONG old=*v; *v=next; return old;
}
static int DeviceIoControl(HANDLE h,DWORD op,void *in,unsigned len,OplBatch *r,
                           unsigned size,DWORD *n,void *over) {
  assert(h && !in && !len && !over && size==sizeof *r);
  if (op==OPLIO_ARM) sim.client=1;
  snapshot(&sim,r,1,op==OPLIO_PULL);
  r->now=now;
  *n=size;
  return 1;
}
static void CloseHandle(HANDLE h) { assert(h); fwt_zero(&sim,sizeof sim); }
static int waveOutOpen(HWAVEOUT *out,int id,WAVEFORMATEX *f,int a,int b,int c) {
  assert(!openCount && id==-1 && f->rate==48000 && f->align==4 && !a && !b && !c);
  *out=(void*)1;
  openCount++;
  return 0;
}
static int waveOutPrepareHeader(HWAVEOUT h,WAVEHDR *w,unsigned len) {
  assert(h && w->dwBufferLength==1920 && len==sizeof *w);
  return 0;
}
static void waveOutUnprepareHeader(HWAVEOUT h,WAVEHDR *w,unsigned len) {
  assert(h && w && len==sizeof *w);
}
static void waveOutReset(HWAVEOUT h) {
  assert(h);
  fwt_zero(buffers,sizeof buffers);
}
static void waveOutClose(HWAVEOUT h) { assert(h && openCount); openCount--; }
static int waveOutWrite(HWAVEOUT h,WAVEHDR *w,unsigned len) {
  assert(h && len==sizeof *w);
  if (failWrite) return 7;
  assert(!buffers[submitted%8]);
  buffers[submitted++%8]=w;
  w->dwFlags=0;
  for (unsigned i=0;i<w->dwBufferLength;i++) signal+=w->lpData[i]!=0;
  return 0;
}
static void Sleep(int ms);
#include "fm_host.h"
static void Sleep(int ms) {
  static int step;
  static unsigned done;
  assert(ms>0 && step<1200);
  ++step;
  now+=1193;
  if (step%10==0 && done<submitted) {
    if (buffers[done%8]) buffers[done%8]->dwFlags=WHDR_DONE;
    buffers[done++%8]=NULL;
  }
  if (step==1) fmCommand=1;
  if (step==860) {
    assert(!wave && submitted==80 && signal && !fmDry && !fmPeak);
    signal=0;
    static const u8 regs[][2]={{0x20,33},{0x23,33},{0x40,32},{0x43,12},
      {0x60,240},{0x63,240},{0x80,7},{0x83,7},{0xc0,0x30},{0xa0,152},{0xb0,49}};
    for (unsigned i=0;i<sizeof regs/2;i++) {
      port_io(&sim,2,0x388,4,regs[i][0],now);
      port_io(&sim,2,0x389,4,regs[i][1],now);
    }
  }
  if (step==960) {
    assert(wave && signal && fmPeak>0 && fmWrites==11 && !fmDry);
    end_vm(&sim,2);
  }
  if (step==961) {
    assert(!wave && !queued && !openCount && fmExits==1 && !fmPeak);
    failWrite=1;
    fmCommand=1;
  }
  if (step==962) {
    assert(fmError==7 && !openCount && !fmReady && !sim.client);
    fmCommand=2;
  }
  if (step==963) {
    assert(fmReady && !fmError);
    sim.lost=1;
  }
  if (step==964) {
    assert(fmError==111 && !fmReady && !sim.client);
    fmQuit=1;
  }
}
int main(void) {
  fmRun(NULL);
  assert(!openCount && !sim.client);
  puts("FM pilot tone, guest PCM, VM exit, wave failure, reset and overflow passed");
}
