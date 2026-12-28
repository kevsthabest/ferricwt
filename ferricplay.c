/* FerricPlay 0.1. One worker owns the synth. No synchronous calls to
 * the UI from the worker, so joining on Stop/close is safe. */
#define COBJMACROS
#include "wt_engine.h"
#include <commctrl.h>
#include <shlobj.h>

enum { BANK=101, SONG, FOLDER, PLAY, STOP };
static HWND win, banks, songs, status, clockText, pathLabel, volume, play, stop;
static char folder[MAX_PATH], ini[MAX_PATH], file[MAX_PATH], name[MAX_PATH];
static const char root[] = "C:\\SF2";
static HANDLE worker;
static int loading, available, saved = 1;
static u8 *pcm;
static Sf2Bank bank;
static SmfPlayer midi;
static const char *result;
static volatile LONG playing;
static DWORD began, duration;

static void release_device(void) {
  if (g_vxd == INVALID_HANDLE_VALUE) return;
  vxd_all_off();
  vxd_free_all();
  CloseHandle(g_vxd);
  g_vxd = INVALID_HANDLE_VALUE;
}

static DWORD WINAPI load_bank(void *unused) {
  u32 size;
  (void)unused;
  pcm = read_entire_file(file, &size);
  if (!pcm) result = too_large ? "Bank too large for memory" : "Cannot read this bank";
  else if (!sf2_parse(pcm, size, &bank)) {
    VirtualFree(pcm, 0, MEM_RELEASE);
    pcm = NULL;
    result = "Invalid or unsupported SoundFont";
  }
  return 0;
}

static void perform(void) {
  SynthState st;
  SmfEvent e;
  LONG last = master_atten;
  synth_init(&st);
  began = now_ms();
  InterlockedExchange(&playing, 1);
  int more = smf_next_event(&midi, &e);
  while (!g_abort) {
    DWORD elapsed = now_ms() - began;
    if (last != master_atten) {
      last = master_atten;
      for (int i=0; i<16; ++i) synth_update_ch_vol_pan(&st, i);
    }
    if (more && elapsed >= e.timeMs) {
      synth_handle_midi(&st, &bank, e.status, e.data1, e.data2);
      more = smf_next_event(&midi, &e);
    } else if (!more && elapsed >= duration) break;
    else Sleep(1);
  }
}

static DWORD WINAPI play_song(void *unused) {
  u32 size;
  SmfEvent e;
  int notes = 0;
  (void)unused;
  u8 *data = read_entire_file(file, &size);
  if (!data) {
    result = too_large ? "Song too large for memory" : "Cannot read this song";
    return 0;
  }
  result = "Not a MIDI file";
  if (!smf_init(&midi, data, size)) goto done;
  while (!g_abort && smf_next_event(&midi, &e)) {
    if ((e.status & 0xf0)==0x90 && e.data2) notes = 1;
  }
  if (g_abort) goto done;
  if (!notes) { result = "No playable notes"; goto done; }
  if (midi.curTimeUs / 1000ull > 0xfffff000u) {
    result = "Song is too long"; goto done;
  }
  duration = (DWORD)(midi.curTimeUs / 1000ull) + 400;
  if (midi.title[0]) lstrcpyA(name, midi.title);
  smf_init(&midi, data, size);
  if (!vxd_open()) { result = "FERRICWT.VXD unavailable"; goto done; }
  result = "Cannot fit bank in synth memory";
  if (!g_abort && upload_sf2_samples(pcm, &bank, 0)) {
    BOOL precise = g_timeBeginPeriod && g_timeEndPeriod && !g_timeBeginPeriod(1);
    result = NULL;
    perform();
    if (precise) g_timeEndPeriod(1);
  }
  release_device();
done:
  VirtualFree(data, 0, MEM_RELEASE);
  return 0;
}

static void say(const char *s) {
  SetWindowTextA(status, s);
  SetWindowTextA(clockText, "");
}
static void show_time(DWORD ms) {
  char buf[64];
  DWORD a = ms/1000, b = duration/1000;
  wsprintfA(buf,"%lu:%02lu / %lu:%02lu",a/60,a%60,b/60,b%60);
  SetWindowTextA(status, name);
  SetWindowTextA(clockText, buf);
}
static void ready(void) {
  if (!available) say("FERRICWT.VXD not loaded or unavailable");
  else if (!pcm) say("Choose a bank from C:\\SF2");
  else if (!saved) say("Could not save folder beside the player");
  else if (!SendMessageA(songs,LB_GETCOUNT,0,0)) say("No MIDI files here. Choose Folder...");
  else say("Ready");
}
static void buttons(void) {
  EnableWindow(play, available && !worker && pcm &&
               SendMessageA(songs,LB_GETCURSEL,0,0)!=LB_ERR);
  EnableWindow(GetDlgItem(win,FOLDER), !worker || !loading);
  EnableWindow(stop, worker && !loading);
}
static void finish(int cancel) {
  if (!worker) return;
  if (cancel) InterlockedExchange(&g_abort,1);
  WaitForSingleObject(worker,INFINITE);
  CloseHandle(worker);
  worker = NULL;
  if (cancel) say("Stopped");
  else if (result) say(result);
  else if (loading) ready();
  else show_time(duration);
  buttons();
}
static void begin(int isBank) {
  HWND list = isBank ? banks : songs;
  int idx = SendMessageA(list,isBank ? CB_GETCURSEL : LB_GETCURSEL,0,0);
  if (idx < 0 || (!isBank && (worker || !pcm || !available))) return;
  finish(1);
  loading = isBank;
  if (loading && pcm) { VirtualFree(pcm,0,MEM_RELEASE); pcm=NULL; }
  SendMessageA(list,isBank ? CB_GETLBTEXT : LB_GETTEXT,idx,(LPARAM)name);
  lstrcpyA(file,loading ? root : folder);
  int n = lstrlenA(file);
  if (n + lstrlenA(name) + 2 > MAX_PATH) {
    say("File path too long"); buttons(); return;
  }
  if (n && file[n-1]!='\\') lstrcatA(file,"\\");
  lstrcatA(file,name);
  g_abort = playing = load_percent = 0;
  result = NULL;
  say(loading ? "Loading bank..." : "Preparing song...");
  DWORD tid = 0;
  /* Win9x/Me require a non-NULL lpThreadId pointer for CreateThread. */
  worker = CreateThread(NULL,0,loading ? load_bank : play_song,NULL,0,&tid);
  if (!worker) {
    DWORD err = GetLastError();
    char buf[64];
    wsprintfA(buf,"Cannot start player (error %lu)",err);
    say(buf);
  }
  buttons();
}
static void scan(int isBank) {
  WIN32_FIND_DATAA f;
  char pattern[MAX_PATH+10];
  HWND list = isBank ? banks : songs;
  SendMessageA(list,isBank ? CB_RESETCONTENT : LB_RESETCONTENT,0,0);
  lstrcpyA(pattern,isBank ? root : folder);
  int n = lstrlenA(pattern);
  if (n && pattern[n-1]!='\\') lstrcatA(pattern,"\\");
  lstrcatA(pattern,isBank ? "*.SF2" : "*.MID");
  HANDLE h = FindFirstFileA(pattern,&f);
  if (h!=INVALID_HANDLE_VALUE) {
    do {
      int len = lstrlenA(f.cFileName);
      if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && len>4 &&
          !lstrcmpiA(f.cFileName+len-4,isBank ? ".SF2" : ".MID"))
        SendMessageA(list,isBank ? CB_ADDSTRING : LB_ADDSTRING,0,(LPARAM)f.cFileName);
    } while (FindNextFileA(h,&f));
    FindClose(h);
  }
  if (isBank) {
    int idx = SendMessageA(banks,CB_FINDSTRINGEXACT,-1,(LPARAM)"SC55.SF2");
    SendMessageA(banks,CB_SETCURSEL,idx<0 ? 0 : idx,0);
  } else {
    SetWindowTextA(pathLabel,folder);
    SendMessageA(songs,LB_SETCURSEL,0,0);
  }
}
static void choose_folder(void) {
  BROWSEINFOA bi;
  char display[MAX_PATH], path[MAX_PATH];
  LPMALLOC alloc;
  if (FAILED(SHGetMalloc(&alloc))) { say("Cannot open folder chooser"); return; }
  fwt_zero(&bi,sizeof(bi));
  bi.hwndOwner=win;
  bi.pszDisplayName=display;
  bi.lpszTitle="Choose a folder containing MIDI files";
  bi.ulFlags=BIF_RETURNONLYFSDIRS;
  LPITEMIDLIST id=SHBrowseForFolderA(&bi);
  if (id) {
    if (SHGetPathFromIDListA(id,path)) {
      finish(1);
      lstrcpyA(folder,path);
      saved = ini[0] && WritePrivateProfileStringA("Player","Folder",folder,ini);
      scan(0);
      ready();
      buttons();
    }
    IMalloc_Free(alloc,id);
  }
  IMalloc_Release(alloc);
}

static HWND control(const char *cls,const char *label,DWORD style,
                    int x,int y,int w,int h,int id) {
  HWND c=CreateWindowExA(0,cls,label,WS_CHILD|WS_VISIBLE|style|(id?WS_TABSTOP:0),
                         x,y,w,h,win,(HMENU)id,GetModuleHandleA(NULL),NULL);
  SendMessageA(c,WM_SETFONT,(WPARAM)GetStockObject(DEFAULT_GUI_FONT),TRUE);
  return c;
}
static void layout(void) {
  control("STATIC","&Bank",0,12,16,46,20,0);
  banks=control("COMBOBOX","",CBS_DROPDOWNLIST|CBS_SORT|WS_VSCROLL,60,12,312,200,BANK);
  pathLabel=control("STATIC","",SS_NOPREFIX|SS_PATHELLIPSIS,12,50,266,20,0);
  control("BUTTON","&Folder...",0,284,43,88,26,FOLDER);
  songs=control("LISTBOX","",WS_BORDER|LBS_NOTIFY|LBS_SORT|LBS_NOINTEGRALHEIGHT|WS_VSCROLL,
                12,76,360,154,SONG);
  play=control("BUTTON","&Play",BS_DEFPUSHBUTTON,12,240,176,42,PLAY);
  stop=control("BUTTON","&Stop",0,196,240,176,42,STOP);
  control("STATIC","&Volume",0,12,299,56,20,0);
  volume=control(TRACKBAR_CLASSA,"",TBS_NOTICKS,70,291,302,30,106);
  SendMessageA(volume,TBM_SETRANGE,TRUE,MAKELONG(0,100));
  SendMessageA(volume,TBM_SETPOS,TRUE,100);
  status=control("STATIC","",SS_NOPREFIX|SS_ENDELLIPSIS,12,328,236,20,0);
  clockText=control("STATIC","",SS_RIGHT,250,328,122,20,0);
}
static LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM w,LPARAM l) {
  switch(msg) {
    case WM_COMMAND:
      switch(LOWORD(w)) {
        case BANK: if (HIWORD(w)==CBN_SELCHANGE) begin(1); break;
        case SONG:
          if (HIWORD(w)==LBN_DBLCLK) begin(0);
          else if (HIWORD(w)==LBN_SELCHANGE) buttons();
          break;
        case FOLDER: if (!HIWORD(w)) choose_folder(); break;
        case PLAY: case IDOK: if (!HIWORD(w)) begin(0); break;
        case STOP: case IDCANCEL: if (!loading) finish(1); break;
      }
      return 0;
    case WM_HSCROLL:
      if ((HWND)l==volume) {
        LONG v=SendMessageA(volume,TBM_GETPOS,0,0);
        InterlockedExchange(&master_atten,v ? 100-v : 255);
      }
      return 0;
    case WM_TIMER:
      if (worker) {
        if (WaitForSingleObject(worker,0)==WAIT_OBJECT_0) finish(0);
        else if (loading) {
          char s[64];
          wsprintfA(s,"Loading bank... %ld%%",load_percent);
          say(s);
        } else if (playing) show_time(now_ms()-began);
      }
      return 0;
    case WM_ENDSESSION: if (w) finish(1); return 0;
    case WM_CLOSE: finish(1); DestroyWindow(h); return 0;
    case WM_DESTROY: finish(1); PostQuitMessage(0); return 0;
  }
  return DefWindowProcA(h,msg,w,l);
}
void __stdcall start(void) {
  WNDCLASSA wc;
  MSG msg;
  RECT rect={0,0,384,356};
  DWORD style=WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
  HANDLE guard=CreateMutexA(NULL,FALSE,"FerricPlay.Single");
  if (!guard || GetLastError()==ERROR_ALREADY_EXISTS) ExitProcess(0);
  InitCommonControls();
  HMODULE mm=LoadLibraryA("WINMM.DLL");
  if (mm) {
    g_timeGetTime=(PFN_timeGetTime)GetProcAddress(mm,"timeGetTime");
    g_timeBeginPeriod=(PFN_timeBeginPeriod)GetProcAddress(mm,"timeBeginPeriod");
    g_timeEndPeriod=(PFN_timeEndPeriod)GetProcAddress(mm,"timeEndPeriod");
  }
  DWORD n=GetModuleFileNameA(NULL,ini,MAX_PATH);
  while (n && ini[n-1]!='\\') --n;
  if (n && n+sizeof("FerricPlay.ini")<=MAX_PATH) lstrcpyA(ini+n,"FerricPlay.ini");
  else ini[0]=0;
  if (ini[0]) GetPrivateProfileStringA("Player","Folder","C:\\MUSIC",folder,MAX_PATH,ini);
  if (!folder[0]) lstrcpyA(folder,"C:\\MUSIC");
  fwt_zero(&wc,sizeof(wc));
  wc.hInstance=GetModuleHandleA(NULL);
  wc.lpszClassName="FerricPlay";
  wc.lpfnWndProc=proc;
  wc.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1);
  wc.hCursor=LoadCursorA(NULL,IDC_ARROW);
  if (!RegisterClassA(&wc)) ExitProcess(1);
  AdjustWindowRect(&rect,style,FALSE);
  win=CreateWindowA(wc.lpszClassName,"FerricPlay",style,CW_USEDEFAULT,CW_USEDEFAULT,
                    rect.right-rect.left,rect.bottom-rect.top,NULL,NULL,wc.hInstance,NULL);
  if (!win) ExitProcess(1);
  layout();
  scan(0);
  scan(1);
  available=vxd_open();
  if (available) { CloseHandle(g_vxd); g_vxd=INVALID_HANDLE_VALUE; }
  ready();
  buttons();
  ShowWindow(win,SW_SHOW);
  SetFocus(songs);
  if (!SetTimer(win,1,100,NULL)) ExitProcess(1);
  if (available) begin(1);
  while (GetMessageA(&msg,NULL,0,0)>0) {
    if (!IsDialogMessageA(win,&msg)) {
      TranslateMessage(&msg);
      DispatchMessageA(&msg);
    }
  }
  finish(1);
  if (pcm) VirtualFree(pcm,0,MEM_RELEASE);
  ExitProcess(0);
}
