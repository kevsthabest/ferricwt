/* census.c - Read-only ALi M5451 32-channel census (CENSUS.EXE).
 * Uses only IOCTL_FERRICWT_PROBE (zero hardware writes) to measure which
 * channels 0..31 the stock Win98 WDM audio stack uses across idle,
 * multi-stream WinMM waveOut, WinMM waveIn capture, DirectSound, and
 * passive external watch (/W [secs]) for DOS-box SB workloads. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include "census_core.h"

static char line[512];
static void emit(const char *s) {
  DWORD wrote;
  WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), s, lstrlenA(s), &wrote, NULL);
}

static int read_probe(HANDLE h, FerricWtProbe *p) {
  DWORD n = 0;
  if (!DeviceIoControl(h, IOCTL_FERRICWT_PROBE, NULL, 0, p, sizeof(*p), &n, NULL))
    return 0;
  return n >= sizeof(*p) && p->magic == FERRICWT_MAGIC && p->found && p->bar0;
}

static void fmt_channels(u32 mask, char *out) {
  int pos = 0;
  for (u32 ch = 0; ch < 32u; ch++) {
    if (mask & (1u << ch)) {
      if (pos) out[pos++] = ',';
      pos += wsprintfA(out + pos, "%u", ch);
    }
  }
  if (!pos) lstrcpyA(out, "none");
  else out[pos] = 0;
}

static int sample_for(HANDLE h, DWORD ms, CensusStats *s, int perSec) {
  DWORD t0 = GetTickCount(), epoch = t0;
  CensusStats sec;
  census_init(&sec);
  for (;;) {
    FerricWtProbe p;
    if (!read_probe(h, &p)) return 0;
    census_record(s, p.regStart, p.regAinten, p.regAint);
    if (perSec) census_record(&sec, p.regStart, p.regAinten, p.regAint);
    DWORD now = GetTickCount();
    if (perSec && (now - epoch >= 1000u || now - t0 >= ms)) {
      wsprintfA(line, "  %5lu ms  samples=%-4lu  START=%08lX  AINTEN=%08lX  AINT=%08lX\r\n",
                now - t0, (DWORD)sec.samples, (DWORD)sec.startUnion,
                (DWORD)sec.aintenUnion, (DWORD)sec.aintUnion);
      emit(line);
      census_init(&sec);
      epoch = now;
    }
    if (now - t0 >= ms) return 1;
    Sleep(2);
  }
}

static void print_leg(const char *name, const CensusStats *s) {
  char chList[128];
  u32 touched = census_touched(s);
  fmt_channels(touched, chList);
  wsprintfA(line, "%-18s samples=%-4lu START=%08lX AINTEN=%08lX AINT=%08lX ch=[%s]\r\n",
            name, (DWORD)s->samples, (DWORD)s->startUnion,
            (DWORD)s->aintenUnion, (DWORD)s->aintUnion, chList);
  emit(line);
}

static void print_summary(const CensusStats *total) {
  char touchedList[128], lowList[128], highList[128], freeList[128];
  u32 touched = census_touched(total);
  u32 low = touched & 0x0000FFFFu;
  u32 high = touched & 0xFFFF0000u;
  fmt_channels(touched, touchedList);
  fmt_channels(low, lowList);
  fmt_channels(high, highList);
  fmt_channels(~touched, freeList);
  emit("\r\n=== 32-CHANNEL SUMMARY ===\r\n");
  wsprintfA(line, "Total samples:  %lu\r\n", (DWORD)total->samples);
  emit(line);
  wsprintfA(line, "Touched mask:   %08lX  (low=%04lX high=%04lX)\r\n",
            (DWORD)touched, (DWORD)low, (DWORD)(high >> 16));
  emit(line);
  wsprintfA(line, "Touched ch:     [%s]\r\n", touchedList);
  emit(line);
  wsprintfA(line, "Low  (0..15):   [%s]\r\n", lowList);
  emit(line);
  wsprintfA(line, "High (16..31):  [%s]\r\n", highList);
  emit(line);
  wsprintfA(line, "Untouched ch:   [%s]\r\n", freeList);
  emit(line);
  emit("Per-channel hit counts (START|AINTEN):\r\n");
  for (u32 ch = 0; ch < 32u; ch++) {
    if (total->hits[ch]) {
      wsprintfA(line, "  ch %2u: %lu hits\r\n", ch, (DWORD)total->hits[ch]);
      emit(line);
    }
  }
}

/* Leg 2: 4 simultaneous WinMM waveOut streams at mixed sample rates. */
static BYTE waveBuf[4][17640];
static void run_waveout_leg(HANDLE h, CensusStats *out) {
  static const DWORD rates[4] = { 48000u, 44100u, 22050u, 44100u };
  HWAVEOUT wo[4];
  WAVEHDR hdr[4];
  int opened = 0;
  fwt_zero(wo, sizeof(wo));
  fwt_zero(hdr, sizeof(hdr));
  for (int i = 0; i < 4; i++) {
    WAVEFORMATEX wf;
    fwt_zero(&wf, sizeof(wf));
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = 2;
    wf.nSamplesPerSec = rates[i];
    wf.wBitsPerSample = 16;
    wf.nBlockAlign = 4;
    wf.nAvgBytesPerSec = rates[i] * 4u;
    if (waveOutOpen(&wo[i], WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR) {
      hdr[i].lpData = (LPSTR)waveBuf[i];
      hdr[i].dwBufferLength = sizeof(waveBuf[i]);
      hdr[i].dwFlags = WHDR_BEGINLOOP | WHDR_ENDLOOP;
      hdr[i].dwLoops = 100;
      if (waveOutPrepareHeader(wo[i], &hdr[i], sizeof(hdr[i])) == MMSYSERR_NOERROR &&
          waveOutWrite(wo[i], &hdr[i], sizeof(hdr[i])) == MMSYSERR_NOERROR) {
        opened++;
      } else {
        waveOutClose(wo[i]);
        wo[i] = NULL;
      }
    }
  }
  wsprintfA(line, "  waveOut opened=%d/4\r\n", opened);
  emit(line);
  sample_for(h, 3000u, out, 0);
  for (int i = 0; i < 4; i++) {
    if (wo[i]) {
      waveOutReset(wo[i]);
      waveOutUnprepareHeader(wo[i], &hdr[i], sizeof(hdr[i]));
      waveOutClose(wo[i]);
    }
  }
}

/* Leg 3: WinMM waveIn capture (probes whether WDM reserves a channel like 31). */
static BYTE capBuf[2][8820];
static void run_wavein_leg(HANDLE h, CensusStats *out) {
  HWAVEIN wi = NULL;
  WAVEHDR hdr[2];
  fwt_zero(hdr, sizeof(hdr));
  WAVEFORMATEX wf;
  fwt_zero(&wf, sizeof(wf));
  wf.wFormatTag = WAVE_FORMAT_PCM;
  wf.nChannels = 1;
  wf.nSamplesPerSec = 44100u;
  wf.wBitsPerSample = 16;
  wf.nBlockAlign = 2;
  wf.nAvgBytesPerSec = 88200u;
  MMRESULT mr = waveInOpen(&wi, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL);
  wsprintfA(line, "  waveIn open=%u (numDevs=%u)\r\n", mr, waveInGetNumDevs());
  emit(line);
  if (mr == MMSYSERR_NOERROR && wi) {
    for (int i = 0; i < 2; i++) {
      hdr[i].lpData = (LPSTR)capBuf[i];
      hdr[i].dwBufferLength = sizeof(capBuf[i]);
      waveInPrepareHeader(wi, &hdr[i], sizeof(hdr[i]));
      waveInAddBuffer(wi, &hdr[i], sizeof(hdr[i]));
    }
    waveInStart(wi);
    sample_for(h, 3000u, out, 0);
    waveInStop(wi);
    waveInReset(wi);
    for (int i = 0; i < 2; i++)
      waveInUnprepareHeader(wi, &hdr[i], sizeof(hdr[i]));
    waveInClose(wi);
  }
}

/* Leg 4: DirectSound multi-buffer (dynamic DSOUND.DLL, no hard import). */
typedef struct {
  DWORD dwSize, dwFlags, dwBufferBytes, dwReserved;
  WAVEFORMATEX *lpwfxFormat;
} DsBufDesc;
typedef HRESULT (WINAPI *FnDirectSoundCreate)(const void *, void **, void *);
typedef HRESULT (WINAPI *FnSetCoop)(void *, HWND, DWORD);
typedef HRESULT (WINAPI *FnCreateBuf)(void *, const DsBufDesc *, void **, void *);
typedef HRESULT (WINAPI *FnBufLock)(void *, DWORD, DWORD, void **, DWORD *, void **, DWORD *, DWORD);
typedef HRESULT (WINAPI *FnBufUnlock)(void *, void *, DWORD, void *, DWORD);
typedef HRESULT (WINAPI *FnBufPlay)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (WINAPI *FnBufStop)(void *);
typedef ULONG   (WINAPI *FnRelease)(void *);

static void run_dsound_leg(HANDLE h, CensusStats *out, DWORD extraFlags, const char *tag) {
  HMODULE dll = LoadLibraryA("DSOUND.DLL");
  if (!dll) {
    wsprintfA(line, "  %s: DSOUND.DLL unavailable\r\n", tag);
    emit(line);
    return;
  }
  FnDirectSoundCreate fnCreate = (FnDirectSoundCreate)(void *)GetProcAddress(dll, "DirectSoundCreate");
  void *ds = NULL;
  if (!fnCreate || fnCreate(NULL, &ds, NULL) != 0 || !ds) {
    wsprintfA(line, "  %s: DirectSoundCreate failed\r\n", tag);
    emit(line);
    FreeLibrary(dll);
    return;
  }
  void **dsVt = *(void ***)ds;
  HRESULT hrCoop = ((FnSetCoop)dsVt[6])(ds, GetDesktopWindow(), 1u /* DSSCL_NORMAL */);
  void *bufs[4];
  fwt_zero(bufs, sizeof(bufs));
  int created = 0, playing = 0;
  if (hrCoop == 0) {
    WAVEFORMATEX wf;
    fwt_zero(&wf, sizeof(wf));
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = 2;
    wf.nSamplesPerSec = 44100u;
    wf.wBitsPerSample = 16;
    wf.nBlockAlign = 4;
    wf.nAvgBytesPerSec = 176400u;
    DsBufDesc bd;
    bd.dwSize = sizeof(bd);
    bd.dwFlags = 0x8000u /* DSBCAPS_GLOBALFOCUS */ | extraFlags;
    bd.dwBufferBytes = 17640u;
    bd.dwReserved = 0;
    bd.lpwfxFormat = &wf;
    for (int i = 0; i < 4; i++) {
      if (((FnCreateBuf)dsVt[3])(ds, &bd, &bufs[i], NULL) == 0 && bufs[i]) {
        created++;
        void **bVt = *(void ***)bufs[i];
        void *p1 = NULL, *p2 = NULL;
        DWORD n1 = 0, n2 = 0;
        if (((FnBufLock)bVt[11])(bufs[i], 0, bd.dwBufferBytes, &p1, &n1, &p2, &n2, 0) == 0) {
          if (p1 && n1) fwt_zero(p1, n1);
          if (p2 && n2) fwt_zero(p2, n2);
          ((FnBufUnlock)bVt[19])(bufs[i], p1, n1, p2, n2);
        }
        if (((FnBufPlay)bVt[12])(bufs[i], 0, 0, 1u /* DSBPLAY_LOOPING */) == 0)
          playing++;
      }
    }
  }
  wsprintfA(line, "  %s: coop=0x%08lX created=%d/4 playing=%d/4\r\n",
            tag, (DWORD)hrCoop, created, playing);
  emit(line);
  if (playing > 0) sample_for(h, 3000u, out, 0);
  for (int i = 0; i < 4; i++) {
    if (bufs[i]) {
      void **bVt = *(void ***)bufs[i];
      ((FnBufStop)bVt[18])(bufs[i]);
      ((FnRelease)bVt[2])(bufs[i]);
    }
  }
  ((FnRelease)dsVt[2])(ds);
  FreeLibrary(dll);
}

void __stdcall start(void) {
  int watchSecs = census_parse_args(GetCommandLineA());
  if (watchSecs < 0) {
    emit("Usage: CENSUS          (automated idle + waveOut + waveIn + DirectSound)\r\n"
         "       CENSUS /W [sec] (passive watch 1..300s, default 30s, for DOS/game load)\r\n");
    ExitProcess(1);
  }
  HANDLE h = CreateFileA("\\\\.\\FERRICWT", 0, 0, NULL, 0, 0, NULL);
  if (h == INVALID_HANDLE_VALUE) {
    wsprintfA(line, "FERRICWT open failed, error %lu\r\n", GetLastError());
    emit(line);
    ExitProcess(1);
  }
  FerricWtProbe p;
  if (!read_probe(h, &p)) {
    emit("FERRICWT probe failed or ALi M5451 not found\r\n");
    CloseHandle(h);
    ExitProcess(2);
  }
  wsprintfA(line, "ALi M5451 census (read-only) BAR0=0x%04lX IRQ=%lu FAM=%u\r\n",
            (DWORD)p.bar0, (DWORD)p.irq, FindWindowA("FerricWT.M2", NULL) != NULL);
  emit(line);

  CensusStats total;
  census_init(&total);
  if (watchSecs > 0) {
    wsprintfA(line, "Passive watch for %d seconds (no streams opened by CENSUS)...\r\n", watchSecs);
    emit(line);
    sample_for(h, (DWORD)watchSecs * 1000u, &total, 1);
    print_summary(&total);
  } else {
    CensusStats sIdle, sWave, sCap, sDsSw, sDsHw;
    census_init(&sIdle); census_init(&sWave); census_init(&sCap);
    census_init(&sDsSw); census_init(&sDsHw);

    emit("Leg 1: Idle baseline (2s)...\r\n");
    sample_for(h, 2000u, &sIdle, 0);
    print_leg("Idle", &sIdle);
    census_merge(&total, &sIdle);

    emit("Leg 2: Multi-stream WinMM waveOut (4 streams, 3s)...\r\n");
    run_waveout_leg(h, &sWave);
    print_leg("WinMM waveOut x4", &sWave);
    census_merge(&total, &sWave);

    emit("Leg 3: WinMM waveIn capture (44.1kHz mono, 3s)...\r\n");
    run_wavein_leg(h, &sCap);
    print_leg("WinMM waveIn", &sCap);
    census_merge(&total, &sCap);

    emit("Leg 4a: DirectSound default x4 (3s)...\r\n");
    run_dsound_leg(h, &sDsSw, 0u, "DSound default");
    print_leg("DSound default x4", &sDsSw);
    census_merge(&total, &sDsSw);

    emit("Leg 4b: DirectSound LOCHARDWARE x4 (3s)...\r\n");
    run_dsound_leg(h, &sDsHw, 0x0004u /* DSBCAPS_LOCHARDWARE */, "DSound hw");
    print_leg("DSound hw x4", &sDsHw);
    census_merge(&total, &sDsHw);

    print_summary(&total);
  }
  CloseHandle(h);
  ExitProcess(0);
}
