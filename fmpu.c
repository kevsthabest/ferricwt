/* Win98 foreground relay. Single MIDI client, single DOS VM. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include "mpu_api.h"
static volatile LONG quit;
static HANDLE dev;
static HMIDIOUT midi;
static FmBatch batch;
static char line[384];
static void logline(void) {
  DWORD n;
  WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),line,lstrlenA(line),&n,NULL);
}
static int fail(const char *what,DWORD err) {
  wsprintfA(line,"%s failed (%lu)\r\n",what,err);
  logline();
  return 0;
}
static BOOL WINAPI stop(DWORD reason) {
  (void)reason;
  InterlockedExchange(&quit,1);
  return TRUE;
}
static int request(DWORD code) {
  DWORD n=0;
  if (!DeviceIoControl(dev,code,NULL,0,&batch,sizeof batch,&n,NULL))
    return fail("FERRIMPU IOCTL",GetLastError());
  if (n!=sizeof batch || batch.id!=FM_ID || batch.count>FM_LIMIT)
    return fail("Bridge protocol",n);
  return 1;
}
static int connect_midi(void) {
  UINT count=midiOutGetNumDevs();
  for (UINT i=0;i<count;i++) {
    MIDIOUTCAPSA caps;
    if (midiOutGetDevCapsA(i,&caps,sizeof caps)) continue;
    caps.szPname[MAXPNAMELEN-1]=0;
    if (lstrcmpA(caps.szPname,"FerricWT ALi M5451")) continue;
    UINT e=midiOutOpen(&midi,i,0,0,CALLBACK_NULL);
    if (e) return fail("FerricWT open (check FWHOST ready and no other client)",e);
    return 1;
  }
  return fail("FerricWT output missing",count);
}
static void report(void) {
  wsprintfA(line,"ms=%lu owner=%u reads=%u cmds=%u last=%02X bytes=%u midi=%u resets=%u exits=%u denied=%u overflow=%u\r\n",
    GetTickCount(),batch.active,batch.reads,batch.commands,batch.last_command,
    batch.data,batch.events,batch.resets,batch.exits,batch.denied,batch.overruns);
  logline();
}
static int relay(void) {
  if (!request(FM_INFO)) return 1;
  wsprintfA(line,"Registration=%04X (0001 required, 0330/0331 conflict, 1331 rollback failure)\r\n",batch.installed);
  logline();
  if (batch.installed!=1 || batch.armed) return 2;
  if (!connect_midi()) return 3;
  if (!request(FM_ARM)) return 4;
  lstrcpyA(line,"FerricMPU armed. Ctrl+C to stop after closing DOS session.\r\n");
  logline();
  DWORD last=GetTickCount()-1000;
  while (!quit) {
    if (!request(FM_PULL)) return 5;
    for (u32 i=0;i<batch.count;i++) {
      u32 event=batch.words[i];
      UINT e=event==FM_RESET?midiOutReset(midi):midiOutShortMsg(midi,event);
      if (e) { fail("WinMM delivery",e); return 6; }
    }
    if (GetTickCount()-last>=1000 || batch.overruns) {
      report();
      last=GetTickCount();
      if (batch.overruns) return 7;
    }
    if (batch.count<FM_LIMIT) Sleep(1);
  }
  report();
  return 0;
}
void __stdcall start(void) {
  if (!SetConsoleCtrlHandler(stop,TRUE)) {
    fail("Console handler",GetLastError());
    ExitProcess(1);
  }
  dev=CreateFileA("\\\\.\\FERRIMPU",0,0,NULL,0,0,NULL);
  if (dev==INVALID_HANDLE_VALUE) {
    fail("Open FERRIMPU.VXD",GetLastError());
    ExitProcess(1);
  }
  UINT timer=timeBeginPeriod(1);
  int rc=relay();
  DWORD n;
  if (!DeviceIoControl(dev,FM_STOP,NULL,0,NULL,0,&n,NULL)) {
    fail("Disarm",GetLastError()); rc=8;
  }
  CloseHandle(dev);
  if (midi) {
    UINT e=midiOutReset(midi);
    if (e) { fail("Final reset",e); rc=9; }
    e=midiOutClose(midi);
    if (e) { fail("MIDI close",e); rc=10; }
  }
  if (!timer) timeEndPeriod(1);
  ExitProcess(rc);
}
