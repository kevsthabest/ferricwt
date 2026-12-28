/* aliprobe.c - ALIPROBE.EXE (Phase 1A read-only channel-mask probe).
 * Opens \\.\FERRICWT, samples M5451 channel registers (START_A, AINTEN_A,
 * AINT_A, GC_CIR, VOLUME, STIMER) over 2 seconds, and reports the union of
 * all channels touched by stock ALi51WDM.sys.
 *
 * Usage:
 *   ALIPROBE.EXE                  (idle 2s sample)
 *   ALIPROBE.EXE play [path.wav]  (plays a WAV via stock WINMM while sampling)
 *
 * Pure Win32 ANSI C, zero MSVCRT (-nostdlib), Pentium i586, OS/Subsys 4.0. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "ferricwt_proto.h"

int _tls_index;
static HANDLE g_out;

static int slen(const char *s) {
  const volatile char *p = (const volatile char *)s;
  int n = 0;
  while (p[n])
    n++;
  return n;
}

static void putsOut(const char *s) {
  DWORD w = 0;
  WriteFile(g_out, s, (DWORD)slen(s), &w, 0);
}

static int starts_ci(const char *s, const char *pfx) {
  while (*pfx) {
    char a = *s++, b = *pfx++;
    if (a >= 'a' && a <= 'z')
      a -= 32;
    if (b >= 'a' && b <= 'z')
      b -= 32;
    if (a != b)
      return 0;
  }
  return 1;
}

static void fmt_chans(u32 mask, char *out) {
  int pos = 0;
  if (!mask) {
    out[0] = 'n';
    out[1] = 'o';
    out[2] = 'n';
    out[3] = 'e';
    out[4] = 0;
    return;
  }
  for (int i = 0; i < 32; i++) {
    if (mask & (1u << i)) {
      if (pos)
        out[pos++] = ',';
      if (i >= 10)
        out[pos++] = (char)('0' + (i / 10));
      out[pos++] = (char)('0' + (i % 10));
    }
  }
  out[pos] = 0;
}

typedef BOOL (WINAPI *FnPlaySoundA)(LPCSTR, HMODULE, DWORD);
#define SND_ASYNC_FLAG    0x0001u
#define SND_NODEFAULT_FLG 0x0002u
#define SND_FILENAME_FLG  0x00020000u

static const char *find_default_wav(void) {
  static const char *cands[] = {
      "C:\\WINDOWS\\MEDIA\\THE MICROSOFT SOUND.WAV",
      "C:\\WINDOWS\\MEDIA\\TADA.WAV",
      "C:\\WINDOWS\\MEDIA\\CHIMES.WAV",
      "C:\\WINDOWS\\MEDIA\\DING.WAV",
      "C:\\WINDOWS\\MEDIA\\CHORD.WAV",
      0};
  for (int i = 0; cands[i]; i++) {
    if (GetFileAttributesA(cands[i]) != 0xFFFFFFFFu)
      return cands[i];
  }
  return 0;
}

void WINAPI start(void) {
  g_out = GetStdHandle(STD_OUTPUT_HANDLE);
  char buf[256];

  /* Parse optional "play [wav]" argument */
  const char *cl = GetCommandLineA();
  int in_q = 0;
  while (*cl) {
    if (*cl == '"')
      in_q = !in_q;
    else if (!in_q && (*cl == ' ' || *cl == '\t'))
      break;
    cl++;
  }
  while (*cl == ' ' || *cl == '\t')
    cl++;

  int do_play = 0;
  const char *wav_path = 0;
  if (starts_ci(cl, "play") && (cl[4] == 0 || cl[4] == ' ' || cl[4] == '\t')) {
    do_play = 1;
    cl += 4;
    while (*cl == ' ' || *cl == '\t')
      cl++;
    if (*cl)
      wav_path = cl;
    else
      wav_path = find_default_wav();
  }

  HANDLE h = CreateFileA("\\\\.\\FERRICWT", 0, 0, 0, 0, 0, 0);
  if (h == INVALID_HANDLE_VALUE) {
    wsprintfA(buf, "ALIPROBE: CreateFile(\\\\.\\FERRICWT) failed (err=%lu)\r\n",
              (unsigned long)GetLastError());
    putsOut(buf);
    ExitProcess(1);
  }

  FerricWtProbe p0;
  fwt_zero(&p0, sizeof(p0));
  DWORD got = 0;
  if (!DeviceIoControl(h, IOCTL_FERRICWT_PROBE, 0, 0, &p0, sizeof(p0), &got, 0) ||
      got < sizeof(p0) || p0.magic != FERRICWT_MAGIC) {
    wsprintfA(buf, "ALIPROBE: PROBE IOCTL failed (err=%lu got=%lu)\r\n",
              (unsigned long)GetLastError(), (unsigned long)got);
    putsOut(buf);
    CloseHandle(h);
    ExitProcess(1);
  }

  putsOut("=== FerricWT Phase 1A Read-Only M5451 Channel Probe ===\r\n");
  if (!p0.found) {
    putsOut("PCI 10B9:5451 NOT FOUND!\r\n");
    CloseHandle(h);
    ExitProcess(2);
  }
  wsprintfA(buf,
            "PCI %02lu:%02lu.%lu  VID=10B9 DID=5451 rev=0x%02lX  CMD=0x%04lX  BAR0=0x%04lX  IRQ=%lu\r\n",
            (unsigned long)p0.bus, (unsigned long)p0.dev, (unsigned long)p0.func,
            (unsigned long)p0.rev, (unsigned long)p0.pciCmd,
            (unsigned long)p0.bar0, (unsigned long)p0.irq);
  putsOut(buf);
  wsprintfA(buf,
            "Initial: START=0x%08lX AINTEN=0x%08lX AINT=0x%08lX GC_CIR=0x%08lX VOL=0x%08lX MISC=0x%08lX STIMER=0x%08lX\r\n",
            (unsigned long)p0.regStart, (unsigned long)p0.regAinten,
            (unsigned long)p0.regAint, (unsigned long)p0.regGcCir,
            (unsigned long)p0.regVolume, (unsigned long)p0.regMiscInt,
            (unsigned long)p0.regSTimer);
  putsOut(buf);

  HMODULE hWinmm = 0;
  FnPlaySoundA pPlaySound = 0;
  if (do_play) {
    if (!wav_path) {
      putsOut("Play mode: no WAV file found in C:\\WINDOWS\\MEDIA\r\n");
    } else {
      hWinmm = LoadLibraryA("WINMM.DLL");
      if (hWinmm)
        pPlaySound = (FnPlaySoundA)(void *)GetProcAddress(hWinmm, "PlaySoundA");
      if (pPlaySound) {
        wsprintfA(buf, "Playing WAV via stock WINMM: %s\r\n", wav_path);
        putsOut(buf);
        pPlaySound(wav_path, 0,
                   SND_FILENAME_FLG | SND_ASYNC_FLAG | SND_NODEFAULT_FLG);
      } else {
        putsOut("Play mode: WINMM.DLL PlaySoundA unavailable\r\n");
      }
    }
  }

  /* Sample every 5 ms for 2000 ms (400 samples) */
  u32 uStart = p0.regStart;
  u32 uAinten = p0.regAinten;
  u32 uAint = p0.regAint;
  u32 uGcChan = 0;
  u32 samples = 0;
  FerricWtProbe last = p0;

  DWORD t0 = GetTickCount();
  while ((DWORD)(GetTickCount() - t0) < 2000u) {
    FerricWtProbe cur;
    if (DeviceIoControl(h, IOCTL_FERRICWT_PROBE, 0, 0, &cur, sizeof(cur), &got, 0) &&
        got >= sizeof(cur)) {
      uStart |= cur.regStart;
      uAinten |= cur.regAinten;
      uAint |= cur.regAint;
      uGcChan |= (1u << (cur.regGcCir & 31u));
      last = cur;
      samples++;
    }
    Sleep(5);
  }

  if (pPlaySound)
    pPlaySound(0, 0, 0);
  if (hWinmm)
    FreeLibrary(hWinmm);
  CloseHandle(h);

  u32 timerDelta = last.regSTimer - p0.regSTimer;
  char cStart[128], cAinten[128], cAint[128], cGc[128];
  fmt_chans(uStart, cStart);
  fmt_chans(uAinten, cAinten);
  fmt_chans(uAint, cAint);
  fmt_chans(uGcChan, cGc);

  wsprintfA(buf, "Sampled %lu snapshots in 2000 ms (STIMER delta=%lu ticks)\r\n",
            (unsigned long)samples, (unsigned long)timerDelta);
  putsOut(buf);
  wsprintfA(buf, "  Union START_A  (0x80) = 0x%08lX  chans=[%s]\r\n",
            (unsigned long)uStart, cStart);
  putsOut(buf);
  wsprintfA(buf, "  Union AINTEN_A (0xA4) = 0x%08lX  chans=[%s]\r\n",
            (unsigned long)uAinten, cAinten);
  putsOut(buf);
  wsprintfA(buf, "  Union AINT_A   (0x98) = 0x%08lX  chans=[%s]\r\n",
            (unsigned long)uAint, cAint);
  putsOut(buf);
  wsprintfA(buf, "  Observed GC_CIR idx   = 0x%08lX  chans=[%s]\r\n",
            (unsigned long)uGcChan, cGc);
  putsOut(buf);

  u32 upperUsed = (uStart | uAinten | uAint) & 0xFFFF0000u;
  if (upperUsed == 0)
    putsOut("VERDICT: Upper channels 16..31 are 100% IDLE (safe for hardware synth).\r\n");
  else {
    wsprintfA(buf, "VERDICT: Upper channels touched! mask=0x%08lX\r\n",
              (unsigned long)upperUsed);
    putsOut(buf);
  }
  ExitProcess(0);
}
