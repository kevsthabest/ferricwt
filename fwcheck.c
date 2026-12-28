#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
static void log_result(const char *s,UINT rc) {
  char line[128];
  DWORD n;
  int len=wsprintfA(line,"%s = %u\r\n",s,rc);
  WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),line,len,&n,NULL);
}
static volatile LONG opened,done,closed;
static MIDIHDR header;
static BYTE gm[]={0xf0,0x7e,0x7f,9,1,0xf7};
static void CALLBACK callback(HMIDIOUT h,UINT msg,DWORD_PTR ctx,DWORD_PTR a,DWORD_PTR b) {
  (void)h; (void)ctx; (void)b;
  if (msg==MOM_OPEN) opened=1;
  if (msg==MOM_DONE && a==(DWORD_PTR)&header) done=1;
  if (msg==MOM_CLOSE) closed=1;
}
static int wait_flag(volatile LONG *flag) {
  for (int i=0;i<200 && !*flag;i++) Sleep(10);
  return *flag!=0;
}
static int check_callback(UINT id) {
  HMIDIOUT out;
  UINT r=midiOutOpen(&out,id,(DWORD_PTR)callback,0,CALLBACK_FUNCTION);
  log_result("Callback open",r);
  if (r) return 1;
  int fail=!wait_flag(&opened);
  header.lpData=(LPSTR)gm;
  header.dwBufferLength=sizeof gm;
  r=midiOutPrepareHeader(out,&header,sizeof header);
  log_result("Prepare",r);
  if (!r) {
    r=midiOutLongMsg(out,&header,sizeof header);
    log_result("GM reset",r);
    fail |= r || !wait_flag(&done);
    midiOutReset(out);
    r=midiOutUnprepareHeader(out,&header,sizeof header);
    log_result("Unprepare",r);
  }
  fail |= r!=0;
  r=midiOutClose(out);
  log_result("Callback close",r);
  fail |= r || !wait_flag(&closed);
  log_result("MOM_OPEN",opened);
  log_result("MOM_DONE",done);
  log_result("MOM_CLOSE",closed);
  return fail;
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
  ExitProcess(r||a||b||check_callback(id));
}
