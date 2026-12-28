/* Observe DOS game tests from Windows without owning the synth. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include "ferricwt_proto.h"
static char line[512];
static void emit(void) {
  DWORD wrote;
  WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),line,lstrlenA(line),&wrote,NULL);
}
static int read_probe(HANDLE h,FerricWtProbe *p) {
  DWORD n=0;
  if (!DeviceIoControl(h,IOCTL_FERRICWT_PROBE,NULL,0,p,sizeof(*p),&n,NULL)) {
    DWORD e=GetLastError();
    wsprintfA(line,"Probe failed, error %lu\r\n",e);
    emit();
    return 0;
  }
  if (n<sizeof(*p) || p->magic!=FERRICWT_MAGIC || !p->found || !p->bar0) {
    lstrcpyA(line,"Invalid probe or missing ALi controller\r\n"); emit();
    return 0;
  }
  return 1;
}
void __stdcall start(void) {
  UINT count=midiOutGetNumDevs();
  wsprintfA(line,"WinMM outputs=%u FWHOST window=%u\r\n",count,
            FindWindowA("FerricWT.M2",NULL)!=NULL);
  emit();
  for (UINT i=0;i<count;i++) {
    MIDIOUTCAPSA cap;
    UINT err=midiOutGetDevCapsA(i,&cap,sizeof cap);
    if (err) wsprintfA(line,"ID %u caps error %u\r\n",i,err);
    else {
      cap.szPname[MAXPNAMELEN-1]=0;
      wsprintfA(line,"ID %u %s\r\n",i,cap.szPname);
    }
    emit();
  }
  HANDLE h=CreateFileA("\\\\.\\FERRICWT",0,0,NULL,0,0,NULL);
  if (h==INVALID_HANDLE_VALUE) {
    DWORD e=GetLastError();
    wsprintfA(line,"FERRICWT open failed, error %lu\r\n",e); emit();
    ExitProcess(1);
  }
  lstrcpyA(line,"60 seconds. ms samples START_union START_last simultaneous_low0_upper\r\n");
  emit();
  DWORD start=GetTickCount(), epoch=start, samples=0, mask=0, both=0;
  for (;;) {
    FerricWtProbe p;
    if (!read_probe(h,&p)) { CloseHandle(h); ExitProcess(2); }
    DWORD now=GetTickCount();
    mask|=p.regStart;
    ++samples;
    if ((p.regStart&1) && (p.regStart&FERRICWT_UPPER_MASK)) ++both;
    if (now-epoch>=1000 || now-start>=60000) {
      wsprintfA(line,"%lu %lu %08lX %08lX %lu\r\n",now-start,samples,mask,
                (DWORD)p.regStart,both);
      emit();
      mask=samples=both=0;
      epoch=now;
    }
    if (now-start>=60000) break;
    Sleep(10);
  }
  CloseHandle(h);
  ExitProcess(0);
}
