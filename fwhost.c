#define FWT_HOST
#include "wt_engine.h"
static HWND combo, label;
static Sf2Bank bank;
static SynthState state;
static int ready, active, busy;
static void reset(void) {
  vxd_all_off();
  synth_init(&state);
}
static void unload(void) {
  ready=0;
  reset();
  vxd_free_all();
}
static HANDLE loader;
static char path[MAX_PATH];
static WORD session;
static DWORD WINAPI load_bank(void *unused) {
  (void)unused;
  unload();
  u32 size;
  u8 *data=read_entire_file(path,&size);
  if (data) {
    ready=sf2_parse(data,size,&bank) && upload_sf2_samples(data,&bank,0);
    VirtualFree(data,0,MEM_RELEASE);
  }
  if (!ready) unload();
  return 0;
}
static void join_loader(void) {
  if (!loader) return;
  WaitForSingleObject(loader,INFINITE);
  CloseHandle(loader);
  loader=NULL;
}
static void select_bank(void) {
  int idx=SendMessageA(combo,CB_GETCURSEL,0,0);
  if (active || busy || idx<0) return;
  lstrcpyA(path,"C:\\SF2\\");
  if (SendMessageA(combo,CB_GETLBTEXTLEN,idx,0)>=MAX_PATH-7) return;
  SendMessageA(combo,CB_GETLBTEXT,idx,(LPARAM)(path+7));
  busy=1;
  EnableWindow(combo,FALSE);
  SetWindowTextA(label,"Loading bank...");
  DWORD tid=0;
  loader=CreateThread(NULL,0,load_bank,NULL,0,&tid);
  if (!loader) {
    DWORD err=GetLastError();
    char line[96];
    wsprintfA(line,"Cannot start bank loader (error %lu)",err);
    unload();
    SetWindowTextA(label,line);
    EnableWindow(combo,TRUE);
    busy=0;
  }
}
static LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM w,LPARAM l) {
  switch(msg) {
    case WM_TIMER:
      if (loader && WaitForSingleObject(loader,0)==WAIT_OBJECT_0) {
        join_loader();
        busy=0;
        EnableWindow(combo,TRUE);
        SetWindowTextA(label,ready?"Ready for MIDI":"Cannot load bank. Pick another.");
      }
      return 0;
    case WM_USER+0x77:
    case WM_USER+0x79:
    case WM_USER+0x70:
      if (busy || !ready) return 0;
      if (msg!=WM_USER+0x70) {
        if (w!=session) return 0;
        w=msg-0x470;
      } else if (w!=3 && (w!=4 || (WORD)l!=session)) return 0;
      if (w==3 && !active) {
        active=1;
        reset();
        EnableWindow(combo,FALSE);
        SetWindowTextA(label,"MIDI client connected");
        if (!++session) ++session;
        return session;
      }
      if (!active) return 0;
      if (w==7) {
        u8 s=(u8)l;
        if (s==255) reset();
        else if (s>=128 && s<240)
          synth_handle_midi(&state,&bank,s,(l>>8)&127,(l>>16)&127);
      } else if (w==9 || w==4) {
        reset();
        if (w==4) {
          active=0;
          EnableWindow(combo,TRUE);
          SetWindowTextA(label,"Ready for MIDI");
        }
      } else return 0;
      return 1;
    case WM_COMMAND:
      if ((HWND)l==combo && HIWORD(w)==CBN_SELCHANGE) select_bank();
      return 0;
    case WM_CLOSE:
      if (busy) return 0;
      DestroyWindow(h);
      return 0;
    case WM_ENDSESSION:
      if (!w) return 0;
      /* fall through */
    case WM_DESTROY:
      InterlockedExchange(&g_abort,1);
      join_loader();
      unload();
      vxd_close();
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcA(h,msg,w,l);
}
void __stdcall start(void) {
  WNDCLASSA wc;
  MSG m;
  WIN32_FIND_DATAA f;
  fwt_zero(&wc,sizeof(wc));
  wc.lpszClassName="FerricWT.M2";
  wc.hInstance=GetModuleHandleA(NULL);
  wc.lpfnWndProc=proc;
  wc.hCursor=LoadCursorA(NULL,IDC_ARROW);
  wc.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1);
  if (!RegisterClassA(&wc) || !vxd_open()) {
    MessageBoxA(NULL,"Synth busy or FERRICWT.VXD unavailable","FerricWT",MB_OK);
    ExitProcess(1);
  }
  HWND h=CreateWindowA(wc.lpszClassName,"FerricWT MIDI",WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,
    CW_USEDEFAULT,CW_USEDEFAULT,320,122,NULL,NULL,wc.hInstance,NULL);
  if (!h) { vxd_close(); ExitProcess(1); }
  combo=CreateWindowA("COMBOBOX","",WS_CHILD|WS_VISIBLE|CBS_DROPDOWNLIST|CBS_SORT|WS_VSCROLL,
    10,10,290,200,h,NULL,wc.hInstance,NULL);
  label=CreateWindowA("STATIC","No banks in C:\\SF2",WS_CHILD|WS_VISIBLE,
    10,50,290,26,h,NULL,wc.hInstance,NULL);
  HANDLE search=FindFirstFileA("C:\\SF2\\*.SF2",&f);
  if (search!=INVALID_HANDLE_VALUE) {
    do {
      int len=lstrlenA(f.cFileName);
      if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && len>4 &&
          !lstrcmpiA(f.cFileName+len-4,".SF2"))
        SendMessageA(combo,CB_ADDSTRING,0,(LPARAM)f.cFileName);
    } while (FindNextFileA(search,&f));
    FindClose(search);
  }
  int idx=SendMessageA(combo,CB_FINDSTRINGEXACT,-1,(LPARAM)"SC55.SF2");
  SendMessageA(combo,CB_SETCURSEL,idx<0?0:idx,0);
  session=(WORD)GetTickCount();
  if (!SetTimer(h,1,100,NULL)) { DestroyWindow(h); ExitProcess(1); }
  ShowWindow(h,SW_SHOW);
  select_bank();
  while (GetMessageA(&m,NULL,0,0)>0) {
    TranslateMessage(&m);
    DispatchMessageA(&m);
  }
  ExitProcess(0);
}
