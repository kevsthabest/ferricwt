/* Ferric Audio Manager. Host the existing Win16 adapter and consume
 * FerricMPU directly. No WinMM loopback and no permanent MIDI open. */
#define FWT_HOST
#include "wt_engine.h"
#include <shellapi.h>
#include <mmsystem.h>
#include <commctrl.h>
#include "manager_core.h"
#include "profile_core.h"
#include "autorelease_core.h"

enum { BANK=101, VOL, AUTO, RELEASE, EXIT_APP, HIDE_APP, TRAY=WM_APP+1,
       HOTKEY_RESET=1, TRAY_RESET_ALL=206, TRAY_AUTORELEASE=207 };
static HWND win, banks, status, meter, counts, more, volBar, volText, autostart, release;
static NOTIFYICONDATAA icon;
static UINT restartShell;
static BOOL inTray, hotkeyActive;
static char exe[MAX_PATH], ini[MAX_PATH], path[MAX_PATH], saved[MAX_PATH];
static const char title[]="Ferric Audio Manager";
static const char runkey[]="Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static char startup[MAX_PATH+16];
static Router router;
static CRITICAL_SECTION lock;
static HANDLE worker, mpu=INVALID_HANDLE_VALUE;
static Sf2Bank bank;
static SynthState synth;
static int saveBank, saveVol, volDirty, volPct=100, failed, shutting;
static int autoRelease=1;
static DWORD autoReleaseMs=AR_MIDI_DEFAULT_S*1000u;
static DWORD bridgeError;
static const char *bridge="Waiting for bank";
static ProfileTable profiles;
static int autoProfile;
static HWND profMatchedWin;
static char activeProfile[PROFILE_KEY_MAX];

#define FM_DYNAMIC
#include "fm_host.h"
static MidiAutoRelease midiAr;
static void silence(void) {
  vxd_all_off();
  synth_init(&synth);
}
static void play(u32 v) {
  u8 s=(u8)v;
  if (v==FM_RESET || s==255) silence();
  else if (s>=128 && s<240)
    synth_handle_midi(&synth,&bank,s,(v>>8)&127,(v>>16)&127);
}
static void play_dos(u32 v) {
  midi_ar_on_event(&midiAr,v==FM_RESET || (u8)v==255,GetTickCount());
  play(v);
}
static void disarm(void) {
  if (mpu!=INVALID_HANDLE_VALUE) {
    DWORD n;
    DeviceIoControl(mpu,FM_STOP,NULL,0,NULL,0,&n,NULL);
    CloseHandle(mpu);
    mpu=INVALID_HANDLE_VALUE;
  }
}
static int request(DWORD op,FmBatch *p) {
  DWORD n=0;
  if (!DeviceIoControl(mpu,op,NULL,0,p,sizeof(*p),&n,NULL)) {
    bridgeError=GetLastError();
    return 0;
  }
  if (n!=sizeof(*p) || p->id!=FM_ID) {
    bridgeError=ERROR_INVALID_DATA;
    return 0;
  }
  return 1;
}
static void arm(void) {
  FmBatch p;
  bridgeError=0;
  mpu=CreateFileA("\\\\.\\FERRIMPU",0,0,NULL,0,0,NULL);
  if (mpu==INVALID_HANDLE_VALUE) {
    bridgeError=GetLastError();
    bridge="DOS bridge unavailable";
    return;
  }
  if (!request(FM_INFO,&p)) bridge="Cannot read DOS bridge";
  else if (p.installed!=1) {
    bridge="MPU port registration failed";
    bridgeError=p.installed;
  } else if (p.armed) bridge="DOS bridge busy";
  else if (!request(FM_ARM,&p) || !valid_batch(&p)) bridge="Cannot arm DOS bridge";
  else {
    new_arm(&router);
    midi_ar_reset(&midiAr);
    bridge="Windows and DOS ready";
    return;
  }
  CloseHandle(mpu);
  mpu=INVALID_HANDLE_VALUE;
}
static int poll_dos(void) {
  if (mpu==INVALID_HANDLE_VALUE) return 0;
  FmBatch p;
  if (!request(FM_PULL,&p) || !consume(&router,&p,play_dos)) {
    disarm();
    silence();
    router.mode=IDLE;
    midi_ar_reset(&midiAr);
    bridge="DOS stopped. Use Reset MIDI";
    return 0;
  }
  if (router.mode!=DOS_MIDI) {
    midi_ar_reset(&midiAr);
  } else if (midi_ar_should_release(&midiAr,autoRelease,1,GetTickCount(),autoReleaseMs)) {
    disarm();
    silence();
    router.mode=IDLE;
    ++midiAr.releases;
    arm();
    return 0;
  }
  return p.count==FM_LIMIT;
}

/* Only this worker accesses the bank while LOADING. No UI calls here. */
static DWORD WINAPI pump(void *unused) {
  (void)unused;
  for (;;) {
    EnterCriticalSection(&lock);
    if (router.mode==STOPPING) { LeaveCriticalSection(&lock); return 0; }
    if (router.mode==LOADING) {
      LeaveCriticalSection(&lock);
      silence();
      vxd_free_all();
      u32 len;
      u8 *data=read_entire_file(path,&len);
      int ok=data && sf2_parse(data,len,&bank) && upload_sf2_samples(data,&bank,0);
      if (data) VirtualFree(data,0,MEM_RELEASE);
      if (!ok) vxd_free_all();
      EnterCriticalSection(&lock);
      if (router.mode==LOADING) {
        router.mode=ok?IDLE:EMPTY;
        failed=!ok;
        if (ok) {
          lstrcpyA(saved,path+7);
          saveBank=1;
          arm();
        }
      }
    }
    int again=poll_dos();
    if (router.mode==WINDOWS_MIDI || router.mode==DOS_MIDI)
      synth_tick_ramps(&synth,now_ms());
    int ramping=synth_has_active_ramps(&synth);
    int delay=ramping?1:(mpu==INVALID_HANDLE_VALUE?15:(router.mode==DOS_MIDI?1:5));
    LeaveCriticalSection(&lock);
    Sleep(again?0:delay);
  }
}

static void choose(void) {
  int idx=SendMessageA(banks,CB_GETCURSEL,0,0);
  if (idx<0) return;
  char name[MAX_PATH];
  SendMessageA(banks,CB_GETLBTEXT,idx,(LPARAM)name);
  EnterCriticalSection(&lock);
  if (available(&router)) poll_dos();
  int allowed=available(&router);
  if (allowed) {
    disarm();
    lstrcpyA(path,"C:\\SF2\\");
    lstrcatA(path,name);
    router.mode=LOADING;
    failed=0;
    load_percent=0;
  }
  LeaveCriticalSection(&lock);
  if (allowed) EnableWindow(banks,FALSE);
  else SendMessageA(banks,CB_SELECTSTRING,-1,(LPARAM)(path+7));
}

static void apply_volume_locked(int pct,int persist) {
  pct=vol_clamp(pct);
  volPct=pct;
  InterlockedExchange(&master_atten,(LONG)vol_to_atten(pct));
  if (persist) saveVol=1;
  if (router.mode==WINDOWS_MIDI || router.mode==DOS_MIDI) {
    for (u8 c=0;c<16;++c) synth_update_ch_vol_pan(&synth,c);
  }
}

/* Same window class and packet ABI as the hardware-tested FWHOST. */
static LRESULT midi(UINT msg,WPARAM w,LPARAM l) {
  LRESULT response=0;
  EnterCriticalSection(&lock);
  if (msg==0x47a) {
    response=(LRESULT)((pct_to_winmm(volPct)&0xffffu)|0x10000u);
  } else if (msg==0x47b) {
    apply_volume_locked(winmm_to_pct((u32)l),1);
    volDirty=1;
    response=1;
  } else if (msg==0x470 && w==3 && router.mode==IDLE) {
    poll_dos();
    response=connect_windows(&router);
    if (response) {
      disarm();
      silence();
    }
  } else if (msg==0x470 && w==4 && current(&router,(WORD)l)) {
    silence();
    router.mode=IDLE;
    arm();
    response=1;
  } else if (msg!=0x470 && current(&router,w)) {
    if (msg==0x479) silence();
    else { ++router.windows; play((u32)l); }
    response=1;
  }
  LeaveCriticalSection(&lock);
  return response;
}

/* Return -1 for a different value with our name. Never overwrite it. */
static int startup_state(void) {
  HKEY k;
  char buf[MAX_PATH+16];
  DWORD type,n=sizeof buf;
  LONG e=RegOpenKeyExA(HKEY_CURRENT_USER,runkey,0,KEY_QUERY_VALUE,&k);
  if (e) return e==ERROR_FILE_NOT_FOUND?0:-1;
  e=RegQueryValueExA(k,"FerricAudioManager",NULL,&type,(BYTE*)buf,&n);
  RegCloseKey(k);
  if (e==ERROR_FILE_NOT_FOUND) return 0;
  if (e || type!=REG_SZ || !n || buf[n-1]) return -1;
  return lstrcmpiA(buf,startup)==0?1:-1;
}
static void startup_click(void) {
  HKEY k;
  int prev=startup_state();
  LONG e=ERROR_ACCESS_DENIED;
  if (prev>=0 && lstrlenA(startup)<260) {
    e=RegCreateKeyA(HKEY_CURRENT_USER,runkey,&k);
    if (!e) {
      if (prev) e=RegDeleteValueA(k,"FerricAudioManager");
      else e=RegSetValueExA(k,"FerricAudioManager",0,REG_SZ,
                            (BYTE*)startup,lstrlenA(startup)+1);
      RegCloseKey(k);
    }
  }
  SendMessageA(autostart,BM_SETCHECK,startup_state()==1,0);
  if (e) MessageBoxA(win,"Could not update this user's startup entry.",title,MB_OK);
}
static void restore(void) {
  ShowWindow(win,SW_RESTORE);
  SetForegroundWindow(win);
}
static void tray(void) {
  inTray=Shell_NotifyIconA(NIM_ADD,&icon);
  if (!inTray) restore();
}
static void hide(void) {
  if (inTray) ShowWindow(win,SW_HIDE);
  else ShowWindow(win,SW_MINIMIZE);
}
static void settext(HWND h,const char *s) {
  char old[192];
  GetWindowTextA(h,old,sizeof old);
  if (lstrcmpA(old,s)) SetWindowTextA(h,s);
}
static void show_volume(int pct) {
  char buf[16];
  if (pct<=0) lstrcpyA(buf,"Mute");
  else wsprintfA(buf,"%d%%",pct);
  settext(volText,buf);
  if (SendMessageA(volBar,TBM_GETPOS,0,0)!=pct)
    SendMessageA(volBar,TBM_SETPOS,TRUE,pct);
}
static void write_volume_ini(int pct) {
  char buf[16];
  wsprintfA(buf,"%d",vol_clamp(pct));
  WritePrivateProfileStringA("Manager","Volume",buf,ini);
}
static void load_profiles(void) {
  static char secBuf[2048];
  fwt_zero(secBuf,sizeof secBuf);
  GetPrivateProfileSectionA("Profiles",secBuf,sizeof secBuf-2,ini);
  profile_parse_section(&profiles,secBuf);
}
static HWND profBestHwnd;
static const ProfileEntry *profBestEntry;
static u32 profBestLen;
static BOOL CALLBACK prof_enum_cb(HWND hwnd,LPARAM unused) {
  (void)unused;
  if (hwnd==win || !IsWindowVisible(hwnd)) return TRUE;
  char wt[160];
  if (!GetWindowTextA(hwnd,wt,sizeof wt)) return TRUE;
  const ProfileEntry *m=profile_match_title(&profiles,wt);
  if (m) {
    u32 kl=prof_len(m->key);
    if (kl>profBestLen) {
      profBestLen=kl;
      profBestHwnd=hwnd;
      profBestEntry=m;
    }
  }
  return TRUE;
}
static void check_profiles(enum Mode mode) {
  if (!autoProfile || !profiles.count || mode!=IDLE) return;
  profBestHwnd=NULL;
  profBestEntry=NULL;
  profBestLen=0;
  EnumWindows(prof_enum_cb,0);
  if (!profBestHwnd || !profBestEntry) {
    profMatchedWin=NULL;
    activeProfile[0]=0;
    return;
  }
  if (profBestHwnd==profMatchedWin) return;
  profMatchedWin=profBestHwnd;
  lstrcpyA(activeProfile,profBestEntry->key);
  int idx=SendMessageA(banks,CB_FINDSTRINGEXACT,-1,(LPARAM)profBestEntry->bank);
  int cur=SendMessageA(banks,CB_GETCURSEL,0,0);
  if (idx>=0 && idx!=cur) {
    SendMessageA(banks,CB_SETCURSEL,idx,0);
    choose();
  }
  if (profBestEntry->vol>=0 && profBestEntry->vol!=volPct) {
    EnterCriticalSection(&lock);
    apply_volume_locked(profBestEntry->vol,0);
    LeaveCriticalSection(&lock);
    show_volume(profBestEntry->vol);
  }
}
static void refresh(void) {
  fmDisplay();
  char buf[192],name[MAX_PATH];
  int visible=IsWindowVisible(win);
  FerricWtProbe p;
  DWORD n=0;
  EnterCriticalSection(&lock);
  Router r=router;
  int save=saveBank, saveV=saveVol, dirtyV=volDirty, vp=volPct, bad=failed;
  if (save) { lstrcpyA(name,saved); saveBank=0; }
  saveVol=0;
  volDirty=0;
  DWORD err=bridgeError;
  const char *msg=bridge;
  int live=r.mode!=LOADING && r.mode!=EMPTY && visible &&
    DeviceIoControl(g_vxd,IOCTL_FERRICWT_PROBE,NULL,0,&p,sizeof p,&n,NULL)
    && n==sizeof p && p.magic==FERRICWT_MAGIC && p.found;
  LeaveCriticalSection(&lock);
  if (dirtyV) show_volume(vp);
  if (save && !WritePrivateProfileStringA("Manager","Bank",name,ini))
    MessageBoxA(win,"Could not save the SoundFont selection beside the EXE.",title,MB_OK);
  if (saveV) write_volume_ini(vp);
  check_profiles(r.mode);
  EnableWindow(banks,available(&r));
  settext(release,r.mode==EMPTY?"&Retry bank":"&Reset MIDI");
  EnableWindow(release,r.mode==DOS_MIDI || r.mode==IDLE || r.mode==EMPTY);
  if (r.mode==LOADING) wsprintfA(buf,"Loading bank... %ld%%",load_percent);
  else if (r.mode==EMPTY) lstrcpyA(buf,bad?"Bank failed. Choose another or retry.":"No banks in C:\\SF2");
  else if (r.mode==WINDOWS_MIDI) lstrcpyA(buf,"Windows MIDI connected");
  else if (r.mode==DOS_MIDI) lstrcpyA(buf,"DOS MIDI connected");
  else if (err) wsprintfA(buf,"%s (%lu)",msg,err);
  else if (activeProfile[0]) wsprintfA(buf,"%s [%s]",msg,activeProfile);
  else lstrcpyA(buf,msg);
  settext(status,buf);
  if (live) {
    unsigned total=0;
    for (u32 mask=p.regStart&g_voiceMask;mask;mask>>=1) total+=mask&1;
    wsprintfA(buf,"Synth voices   %u / %u      Wave channel   %s",total,
              g_voiceCount,(p.regStart&1)?"active":"idle");
  } else wsprintfA(buf,"Synth voices   -- / %u",g_voiceCount);
  settext(meter,buf);
  wsprintfA(buf,"MIDI events    Windows  %u      DOS  %u",r.windows,r.dos);
  settext(counts,buf);
  wsprintfA(buf,"VM exits  %u     Denied  %u     Overflows  %u",r.exits,r.denied,r.overflows);
  settext(more,buf);
}
static void shutdown(void) {
  if (shutting) return;
  shutting=1;
  InterlockedExchange(&fmQuit,1);
  if (fmWorker) {
    WaitForSingleObject(fmWorker,INFINITE);
    CloseHandle(fmWorker);
    fmWorker=NULL;
  }
  if (fmDll) { FreeLibrary(fmDll); fmDll=NULL; }
  if (hotkeyActive) { UnregisterHotKey(win,HOTKEY_RESET); hotkeyActive=FALSE; }
  KillTimer(win,1);
  if (inTray) Shell_NotifyIconA(NIM_DELETE,&icon);
  InterlockedExchange(&g_abort,1);
  EnterCriticalSection(&lock);
  router.mode=STOPPING;
  LeaveCriticalSection(&lock);
  if (worker) {
    WaitForSingleObject(worker,INFINITE);
    CloseHandle(worker);
  }
  disarm();
  silence();
  vxd_free_all();
  vxd_close();
  if (saveBank) WritePrivateProfileStringA("Manager","Bank",saved,ini);
  if (saveVol) write_volume_ini(volPct);
  PostQuitMessage(0);
}

static void reset_all(void) {
  EnterCriticalSection(&lock);
  if (router.mode==DOS_MIDI || router.mode==IDLE) {
    disarm();
    silence();
    router.mode=IDLE;
    arm();
  }
  LeaveCriticalSection(&lock);
  if (fmDllReady) InterlockedExchange(&fmCommand,2);
}

static void scan(void);
static LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM w,LPARAM l) {
  if (restartShell && msg==restartShell && !shutting) { tray(); return 0; }
  switch(msg) {
    case 0x470: case 0x477: case 0x479: case 0x47a: case 0x47b:
      return shutting?0:midi(msg,w,l);
    case WM_ACTIVATE:
      if (!shutting && LOWORD(w)!=WA_INACTIVE) load_profiles();
      break;
    case WM_TIMER: if (!shutting) refresh(); return 0;
    case WM_HOTKEY:
      if (!shutting && w==HOTKEY_RESET) reset_all();
      return 0;
    case WM_HSCROLL:
      if (!shutting && (HWND)l==volBar) {
        int pos=vol_clamp((int)SendMessageA(volBar,TBM_GETPOS,0,0));
        int persist=LOWORD(w)!=TB_THUMBTRACK;
        EnterCriticalSection(&lock);
        apply_volume_locked(pos,persist);
        LeaveCriticalSection(&lock);
        show_volume(pos);
      }
      return 0;
    case TRAY:
      if (l==WM_LBUTTONUP) restore();
      if (l==WM_RBUTTONUP) {
        load_profiles();
        POINT p;
        GetCursorPos(&p);
        HMENU menu=CreatePopupMenu();
        AppendMenuA(menu,MF_STRING,200,"Open Ferric Audio Manager");
        HMENU bankMenu=CreatePopupMenu();
        int bcnt=SendMessageA(banks,CB_GETCOUNT,0,0);
        int bcur=SendMessageA(banks,CB_GETCURSEL,0,0);
        int ben=IsWindowEnabled(banks);
        if (bcnt>32) bcnt=32;
        for (int i=0;i<bcnt;i++) {
          char bn[MAX_PATH];
          SendMessageA(banks,CB_GETLBTEXT,i,(LPARAM)bn);
          UINT fl=MF_STRING|(ben?0:MF_GRAYED)|(i==bcur?MF_CHECKED:0);
          AppendMenuA(bankMenu,fl,300+i,bn);
        }
        if (bcnt<=0) AppendMenuA(bankMenu,MF_STRING|MF_GRAYED,0,"(no banks)");
        AppendMenuA(menu,MF_POPUP,(UINT_PTR)bankMenu,"SoundFont");
        AppendMenuA(menu,MF_STRING|(autoProfile?MF_CHECKED:0),205,"Auto-switch by game");
        AppendMenuA(menu,MF_STRING|(autoRelease?MF_CHECKED:MF_UNCHECKED),
                    TRAY_AUTORELEASE,"Auto-release DOS");
        AppendMenuA(menu,MF_SEPARATOR,0,NULL);
        AppendMenuA(menu,MF_STRING|((IsWindowEnabled(release)||fmDllReady)?0:MF_GRAYED),
                    TRAY_RESET_ALL,"Reset All (Ctrl+Alt+F12)");
        AppendMenuA(menu,MF_STRING|(IsWindowEnabled(release)?0:MF_GRAYED),RELEASE,"Reset MIDI");
        AppendMenuA(menu,MF_STRING|(fmDllReady?0:MF_GRAYED),204,"Reset FM");
        AppendMenuA(menu,MF_SEPARATOR,0,NULL);
        AppendMenuA(menu,MF_STRING,EXIT_APP,"Exit");
        SetForegroundWindow(h);
        int cmd=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,0,h,NULL);
        DestroyMenu(menu);
        PostMessageA(h,WM_NULL,0,0);
        if (cmd==200) restore();
        else if (cmd==205) {
          autoProfile=!autoProfile;
          profMatchedWin=NULL;
          activeProfile[0]=0;
          WritePrivateProfileStringA("Manager","AutoProfile",autoProfile?"1":"0",ini);
        } else if (cmd>=300 && cmd<332) {
          SendMessageA(banks,CB_SETCURSEL,cmd-300,0);
          choose();
        } else if (cmd==TRAY_RESET_ALL || cmd==TRAY_AUTORELEASE ||
                   cmd==RELEASE || cmd==204 || cmd==EXIT_APP)
          PostMessageA(h,WM_COMMAND,cmd,0);
      }
      return 0;
    case WM_COMMAND:
      switch(LOWORD(w)) {
        case BANK: if (HIWORD(w)==CBN_SELCHANGE) choose(); break;
        case 201: case 202:
          if (!HIWORD(w) && fmDllReady) {
            char value[12];
            LONG level=fmLevel+(LOWORD(w)==201?-5:5);
            InterlockedExchange(&fmLevel,level<0?0:level>100?100:level);
            wsprintfA(value,"%ld",fmLevel);
            WritePrivateProfileStringA("Manager","FMVolume",value,ini);
            fmDisplay();
          }
          break;
        case 203: if (!HIWORD(w) && fmDllReady) InterlockedExchange(&fmCommand,1); break;
        case 204: if (!HIWORD(w) && fmDllReady) InterlockedExchange(&fmCommand,2); break;
        case TRAY_RESET_ALL: if (!HIWORD(w)) reset_all(); break;
        case TRAY_AUTORELEASE:
          if (!HIWORD(w)) {
            EnterCriticalSection(&lock);
            autoRelease=!autoRelease;
            int ar=autoRelease;
            LeaveCriticalSection(&lock);
            InterlockedExchange(&fmAutoRelease,ar);
            WritePrivateProfileStringA("Manager","AutoRelease",ar?"1":"0",ini);
          }
          break;
        case AUTO: if (!HIWORD(w)) startup_click(); break;
        case RELEASE:
          if (!HIWORD(w)) {
            EnterCriticalSection(&lock);
            int retry=router.mode==EMPTY;
            if (router.mode==DOS_MIDI || router.mode==IDLE) {
              disarm();
              silence();
              router.mode=IDLE;
              arm();
            }
            LeaveCriticalSection(&lock);
            if (retry) {
              if (SendMessageA(banks,CB_GETCOUNT,0,0)==0) scan();
              choose();
            }
          }
          break;
        case HIDE_APP: if (!HIWORD(w)) hide(); break;
        case EXIT_APP: if (!HIWORD(w)) DestroyWindow(h); break;
      }
      return 0;
    case WM_SYSCOMMAND:
      if ((w&0xfff0)==SC_MINIMIZE && inTray) { hide(); return 0; }
      break;
    case WM_CLOSE:
      if (inTray) hide();
      else DestroyWindow(h);
      return 0;
    case WM_ENDSESSION: if (w) shutdown(); return 0;
    case WM_DESTROY: shutdown(); return 0;
  }
  return DefWindowProcA(h,msg,w,l);
}
static HWND control(const char *cls,const char *s,DWORD style,
                    int x,int y,int width,int height,int id) {
  HWND child=CreateWindowA(cls,s,style|WS_VISIBLE|WS_CHILD|(id?WS_TABSTOP:0),
    x,y,width,height,win,(HMENU)id,GetModuleHandleA(NULL),NULL);
  SendMessageA(child,WM_SETFONT,(WPARAM)GetStockObject(DEFAULT_GUI_FONT),TRUE);
  return child;
}
static void layout(void) {
  control("STATIC","&SoundFont",0,14,18,76,20,0);
  banks=control("COMBOBOX","",CBS_DROPDOWNLIST|CBS_SORT|WS_VSCROLL,94,13,258,210,BANK);
  control("BUTTON","Playback",BS_GROUPBOX,12,47,342,124,0);
  status=control("STATIC","Starting...",SS_NOPREFIX,24,67,320,19,0);
  meter=control("STATIC","",0,24,92,318,18,0);
  counts=control("STATIC","",0,24,115,318,18,0);
  more=control("STATIC","",0,24,138,318,18,0);
  control("STATIC","&MIDI vol",0,14,184,58,20,0);
  volBar=control(TRACKBAR_CLASSA,"",TBS_NOTICKS,76,178,228,28,VOL);
  SendMessageA(volBar,TBM_SETRANGE,TRUE,MAKELONG(0,100));
  SendMessageA(volBar,TBM_SETPAGESIZE,0,10);
  volText=control("STATIC","100%",SS_RIGHT,308,184,44,20,0);
  control("BUTTON","FM Synth (OPL3)",BS_GROUPBOX,12,212,342,86,0);
  fmLabel=control("STATIC","FM vol  50%",0,24,234,96,18,0);
  control("BUTTON","-",0,122,229,26,24,201);
  control("BUTTON","+",0,150,229,26,24,202);
  control("BUTTON","Test FM",0,184,229,76,24,203);
  control("BUTTON","Reset FM",0,266,229,78,24,204);
  fmState=control("STATIC","FM starting...",0,24,259,320,34,0);
  autostart=control("BUTTON","Start with &Windows",BS_CHECKBOX,14,306,330,21,AUTO);
  SendMessageA(autostart,BM_SETCHECK,startup_state()==1,0);
  control("BUTTON","&Hide to tray",0,14,336,106,29,HIDE_APP);
  release=control("BUTTON","&Reset MIDI",0,130,336,106,29,RELEASE);
  control("BUTTON","E&xit",0,246,336,106,29,EXIT_APP);
}
static void scan(void) {
  WIN32_FIND_DATAA f;
  HANDLE search=FindFirstFileA("C:\\SF2\\*.SF2",&f);
  if (search!=INVALID_HANDLE_VALUE) {
    do {
      int len=lstrlenA(f.cFileName);
      if (!(f.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) && len>4 && len<MAX_PATH-7 &&
          !lstrcmpiA(f.cFileName+len-4,".SF2"))
        SendMessageA(banks,CB_ADDSTRING,0,(LPARAM)f.cFileName);
    } while (FindNextFileA(search,&f));
    FindClose(search);
  }
  GetPrivateProfileStringA("Manager","Bank","SC55.SF2",saved,sizeof saved,ini);
  int idx=SendMessageA(banks,CB_FINDSTRINGEXACT,-1,(LPARAM)saved);
  if (idx<0) idx=SendMessageA(banks,CB_FINDSTRINGEXACT,-1,(LPARAM)"SC55.SF2");
  SendMessageA(banks,CB_SETCURSEL,idx<0?0:idx,0);
}
/* Embedded icon resource (fam.ico, ID 1): gold eighth notes on a plum
 * badge, in 16/24/32/48 so the tray, taskbar and Explorer each get a
 * size drawn for them. Replaces the runtime-drawn notes. */
static HICON music_icon(void) {
  return LoadIconA(GetModuleHandleA(NULL),MAKEINTRESOURCEA(1));
}
void __stdcall start(void) {
  WNDCLASSA wc;
  MSG m;
  HWND existing=FindWindowA("FerricWT.M2",NULL);
  if (existing) {
    ShowWindow(existing,SW_RESTORE);
    SetForegroundWindow(existing);
    if (!FindWindowA("FerricWT.M2",title))
      MessageBoxA(NULL,"Exit FMPU and FWHOST before running the manager.",title,MB_OK);
    ExitProcess(0);
  }
  char dir[MAX_PATH];
  DWORD n=GetModuleFileNameA(NULL,exe,sizeof exe);
  if (!n || n>=sizeof exe) ExitProcess(1);
  wsprintfA(startup,"\"%s\" /tray",exe);
  lstrcpyA(ini,exe);
  while (n && ini[n-1]!='\\') --n;
  if (!n || n+sizeof("OPLFAST.DLL")>sizeof ini) ExitProcess(1);
  ini[n]=0;
  lstrcpyA(dir,ini);
  lstrcpyA(ini+n,"FAM.INI");
  InitializeCriticalSection(&lock);
  router.session=(u16)GetTickCount();
  fwt_zero(&wc,sizeof wc);
  wc.lpszClassName="FerricWT.M2";
  wc.hInstance=GetModuleHandleA(NULL);
  wc.lpfnWndProc=proc;
  wc.hCursor=LoadCursorA(NULL,IDC_ARROW);
  wc.hIcon=music_icon();
  if (!wc.hIcon) wc.hIcon=LoadIconA(NULL,IDI_APPLICATION);
  wc.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1);
  if (!RegisterClassA(&wc) || !vxd_open()) {
    MessageBoxA(NULL,"Synth busy or FERRICWT.VXD unavailable.",title,MB_OK);
    ExitProcess(1);
  }
  InitCommonControls();
  DWORD style=WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
  RECT r={0,0,366,378};
  AdjustWindowRect(&r,style,FALSE);
  win=CreateWindowA(wc.lpszClassName,title,style,CW_USEDEFAULT,CW_USEDEFAULT,
    r.right-r.left,r.bottom-r.top,NULL,NULL,wc.hInstance,NULL);
  if (!win) { vxd_close(); ExitProcess(1); }
  layout();
  int savedVol=vol_clamp((int)GetPrivateProfileIntA("Manager","Volume",100,ini));
  apply_volume_locked(savedVol,0);
  show_volume(savedVol);
  autoRelease=GetPrivateProfileIntA("Manager","AutoRelease",1,ini)?1:0;
  int arSec=ar_clamp_sec((int)GetPrivateProfileIntA("Manager","AutoReleaseSec",AR_MIDI_DEFAULT_S,ini),AR_MIDI_DEFAULT_S);
  int fmArSec=ar_clamp_sec((int)GetPrivateProfileIntA("Manager","FMAutoReleaseSec",AR_FM_DEFAULT_S,ini),AR_FM_DEFAULT_S);
  autoReleaseMs=(DWORD)arSec*1000u;
  fmAutoRelease=autoRelease;
  fmAutoReleaseBlocks=(LONG)((u32)fmArSec*AR_FM_BLOCKS_PER_SEC);
  hotkeyActive=RegisterHotKey(win,HOTKEY_RESET,MOD_CONTROL|MOD_ALT,VK_F12);
  scan();
  icon.cbSize=88; /* ANSI v1 layout through szTip[64] */
  icon.hWnd=win;
  icon.uID=1;
  icon.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP;
  icon.uCallbackMessage=TRAY;
  icon.hIcon=wc.hIcon;
  lstrcpyA(icon.szTip,title);
  restartShell=RegisterWindowMessageA("TaskbarCreated");
  tray();
  g_timeGetTime=timeGetTime;
  synth_enable_ramps(GetPrivateProfileIntA("Manager","SoftRamps",1,ini)!=0);
  DWORD tid=0;
  worker=CreateThread(NULL,0,pump,NULL,0,&tid);
  if (!worker || !SetTimer(win,1,150,NULL)) {
    DWORD e=GetLastError();
    char line[80];
    wsprintfA(line,"Cannot start manager (error %lu).",e);
    MessageBoxA(win,line,title,MB_OK);
    DestroyWindow(win);
    ExitProcess(1);
  }
  autoProfile=GetPrivateProfileIntA("Manager","AutoProfile",0,ini)!=0;
  load_profiles();
  UINT level=GetPrivateProfileIntA("Manager","FMVolume",50,ini);
  fmLevel=level>100?50:level;
  if (fmLoadDll(dir)) {
    DWORD fmTid=0;
    fmWorker=CreateThread(NULL,0,fmRun,NULL,0,&fmTid);
    if (fmWorker) SetThreadPriority(fmWorker,THREAD_PRIORITY_HIGHEST);
    else fmError=GetLastError();
  } else {
    for (int id=201;id<=204;id++) EnableWindow(GetDlgItem(win,id),FALSE);
  }
  fmDisplay();
  UINT period=timeBeginPeriod(1);
  choose();
  const char *cmd=GetCommandLineA();
  int len=lstrlenA(cmd);
  if (!inTray || len<6 || lstrcmpiA(cmd+len-6," /tray")) ShowWindow(win,SW_SHOW);
  while (GetMessageA(&m,NULL,0,0)>0) {
    if (!IsDialogMessageA(win,&m)) {
      TranslateMessage(&m);
      DispatchMessageA(&m);
    }
  }
  if (!shutting) shutdown();
  if (!period) timeEndPeriod(1);
  DeleteCriticalSection(&lock);
  ExitProcess(0);
}
