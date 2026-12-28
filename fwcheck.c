#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
static void log_result(const char *s,UINT rc) {
  char line[128];
  DWORD n;
  int len=wsprintfA(line,"%s = %u\r\n",s,rc);
  WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),line,len,&n,NULL);
}
void __stdcall start(void) {
  MIDIOUTCAPSA caps;
  HMIDIOUT out;
  UINT count=midiOutGetNumDevs(), id=count;
  log_result("Devices",count);
  for (UINT i=0;i<count;++i) {
    UINT r=midiOutGetDevCapsA(i,&caps,sizeof caps);
    if (r) { log_result("Capabilities failed",r); continue; }
    log_result(caps.szPname,i);
    if (!lstrcmpA(caps.szPname,"FerricWT ALi M5451")) id=i;
  }
  if (id==count) ExitProcess(2);
  UINT r=midiOutOpen(&out,id,0,0,CALLBACK_NULL);
  log_result("Open",r);
  if (r) ExitProcess(3);
  r=midiOutShortMsg(out,0x503c90);
  log_result("Single test tone",r);
  Sleep(2500);
  UINT a=midiOutReset(out);
  log_result("Reset",a);
  UINT b=midiOutClose(out);
  log_result("Close",b);
  ExitProcess(r||a||b);
}
