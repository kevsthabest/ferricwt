/* alisf2.c - ALISF2.EXE (FerricWT 0.2.0, Ask 2 Milestone 1B).
 * Native Win98 SE SoundFont 2 + Standard MIDI File hardware player for
 * ALi M5451 (PCI 10B9:5451) upper voices 16..31 via \\.\FERRICWT.
 * 0 MSVCRT, i586-pure, OS/Subsys 4.0, KERNEL32 only (+ dynamic WINMM). */
#include "wt_engine.h"

static int cmd_info(const char *sf2Path) {
  u32 sz = 0;
  u8 *buf = read_entire_file(sf2Path, &sz);
  if (!buf) {
    out_str("ERROR: Cannot read SF2 file: ");
    out_str(sf2Path);
    out_str("\r\n");
    return 1;
  }
  Sf2Bank *bank = (Sf2Bank *)VirtualAlloc(NULL, sizeof(Sf2Bank),
                                          MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (!bank || !sf2_parse(buf, sz, bank)) {
    out_str("ERROR: Invalid SF2 file.\r\n");
    if (bank) VirtualFree(bank, 0, MEM_RELEASE);
    VirtualFree(buf, 0, MEM_RELEASE);
    return 1;
  }
  u32 usedSamples = 0, usedBytes = 0;
  for (u32 i = 0; i < bank->sampleCount; i++) {
    if (bank->samples[i].used && bank->samples[i].end > bank->samples[i].start) {
      usedSamples++;
      usedBytes += (bank->samples[i].end - bank->samples[i].start) * 2u;
    }
  }
  out_str("SF2: ");
  out_str(sf2Path);
  out_str(" (");
  out_u32(sz / 1024u);
  out_str(" KiB)\r\n");
  out_str("  sdta PCM:       ");
  out_u32(bank->sdtaBytes / 1024u);
  out_str(" KiB (");
  out_u32(bank->sampleCount);
  out_str(" samples, ");
  out_u32(usedSamples);
  out_str(" used = ");
  out_u32(usedBytes / 1024u);
  out_str(" KiB)\r\n");
  out_str("  GM melodic:     ");
  out_u32(bank->melodicPresetCount);
  out_str(" presets, ");
  out_u32(bank->zoneCount - bank->drumZoneCount);
  out_str(" zones\r\n");
  out_str("  GM percussion:  ");
  out_u32(bank->drumZoneCount);
  out_str(" drum zones\r\n");
  VirtualFree(bank, 0, MEM_RELEASE);
  VirtualFree(buf, 0, MEM_RELEASE);
  return 0;
}

static int cmd_test(const char *sf2Path, u8 prog) {
  u32 sz = 0;
  u8 *buf = read_entire_file(sf2Path, &sz);
  if (!buf) {
    out_str("ERROR: Cannot read SF2 file.\r\n");
    return 1;
  }
  Sf2Bank *bank = (Sf2Bank *)VirtualAlloc(NULL, sizeof(Sf2Bank),
                                          MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (!bank || !sf2_parse(buf, sz, bank)) {
    out_str("ERROR: Invalid SF2 file.\r\n");
    if (bank) VirtualFree(bank, 0, MEM_RELEASE);
    VirtualFree(buf, 0, MEM_RELEASE);
    return 1;
  }
  if (!vxd_open()) {
    VirtualFree(bank, 0, MEM_RELEASE);
    VirtualFree(buf, 0, MEM_RELEASE);
    return 1;
  }

  /* Mark only samples referenced by `prog` and GM drum 36/38/42 as used=2 */
  u16 head = bank->melodicHead[prog & 0x7Fu];
  u16 len = bank->melodicLen[prog & 0x7Fu];
  for (u16 i = 0; i < len; i++)
    bank->samples[bank->zones[head + i].sampleId].used = 2u;
  for (u16 i = 0; i < bank->drumLen; i++) {
    const Sf2Zone *dz = &bank->zones[bank->drumHead + i];
    if ((36u >= dz->keyLo && 36u <= dz->keyHi) ||
        (38u >= dz->keyLo && 38u <= dz->keyHi))
      bank->samples[dz->sampleId].used = 2u;
  }

  if (!upload_sf2_samples(buf, bank, 1)) {
    vxd_free_all();
    CloseHandle(g_vxd);
    VirtualFree(bank, 0, MEM_RELEASE);
    VirtualFree(buf, 0, MEM_RELEASE);
    return 1;
  }

  SynthState st;
  synth_init(&st);
  st.prog[0] = prog & 0x7Fu;
  out_str("Playing hardware synth test (Program ");
  out_u32(prog);
  out_str(" C-major arpeggio + chord + drums on voices 16..20)...\r\n");

  static const u8 notes[4] = { 60, 64, 67, 72 };
  for (int i = 0; i < 4 && !g_abort; i++) {
    synth_note_on(&st, bank, 0, notes[i], 110);
    synth_note_on(&st, bank, 9, (i & 1) ? 38 : 36, 110);
    Sleep(350);
    synth_note_off(&st, 0, notes[i]);
    Sleep(50);
  }
  if (!g_abort) {
    /* Hold C-major chord for 1.2s */
    for (int i = 0; i < 4; i++)
      synth_note_on(&st, bank, 0, notes[i], 105);
    Sleep(1200);
  }

  vxd_all_off();
  vxd_free_all();
  CloseHandle(g_vxd);
  VirtualFree(bank, 0, MEM_RELEASE);
  VirtualFree(buf, 0, MEM_RELEASE);
  out_str("Hardware synth test complete (");
  out_u32(st.notesPlayed);
  out_str(" notes triggered).\r\n");
  return 0;
}

static int cmd_play(const char *sf2Path, const char *midPath) {
  u32 sf2Sz = 0, midSz = 0;
  u8 *sf2Buf = read_entire_file(sf2Path, &sf2Sz);
  if (!sf2Buf) {
    out_str("ERROR: Cannot read SF2 file: ");
    out_str(sf2Path);
    out_str("\r\n");
    return 1;
  }
  u8 *midBuf = read_entire_file(midPath, &midSz);
  if (!midBuf) {
    out_str("ERROR: Cannot read MIDI file: ");
    out_str(midPath);
    out_str("\r\n");
    VirtualFree(sf2Buf, 0, MEM_RELEASE);
    return 1;
  }

  Sf2Bank *bank = (Sf2Bank *)VirtualAlloc(NULL, sizeof(Sf2Bank),
                                          MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  SmfPlayer *smf = (SmfPlayer *)VirtualAlloc(NULL, sizeof(SmfPlayer),
                                             MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (!bank || !smf || !sf2_parse(sf2Buf, sf2Sz, bank) ||
      !smf_init(smf, midBuf, midSz)) {
    out_str("ERROR: Failed to parse SF2 or MIDI file.\r\n");
    if (smf) VirtualFree(smf, 0, MEM_RELEASE);
    if (bank) VirtualFree(bank, 0, MEM_RELEASE);
    VirtualFree(midBuf, 0, MEM_RELEASE);
    VirtualFree(sf2Buf, 0, MEM_RELEASE);
    return 1;
  }

  if (!vxd_open()) {
    VirtualFree(smf, 0, MEM_RELEASE);
    VirtualFree(bank, 0, MEM_RELEASE);
    VirtualFree(midBuf, 0, MEM_RELEASE);
    VirtualFree(sf2Buf, 0, MEM_RELEASE);
    return 1;
  }

  out_str("Loading SF2 bank into M5451 DMA RAM...\r\n");
  if (!upload_sf2_samples(sf2Buf, bank, 0)) {
    vxd_free_all();
    CloseHandle(g_vxd);
    VirtualFree(smf, 0, MEM_RELEASE);
    VirtualFree(bank, 0, MEM_RELEASE);
    VirtualFree(midBuf, 0, MEM_RELEASE);
    VirtualFree(sf2Buf, 0, MEM_RELEASE);
    return 1;
  }

  /* Free host SF2 copy now that PCM is in M5451 DMA slabs */
  VirtualFree(sf2Buf, 0, MEM_RELEASE);
  sf2Buf = NULL;

  out_str("Playing MIDI: ");
  out_str(midPath);
  out_str(" (format=");
  out_u32(smf->format);
  out_str(" tracks=");
  out_u32(smf->trackCount);
  out_str(" tpqn=");
  out_u32(smf->division);
  out_str(") -- Ctrl+C to stop\r\n");

  if (g_timeBeginPeriod)
    g_timeBeginPeriod(1);

  SynthState st;
  synth_init(&st);
  u32 startMs = now_ms();
  SmfEvent ev;
  fwt_zero(&ev, sizeof(ev));
  u32 lastTimeMs = 0;

  while (!g_abort && smf_next_event(smf, &ev)) {
    if (ev.timeMs > lastTimeMs) {
      sleep_until(startMs, ev.timeMs);
      lastTimeMs = ev.timeMs;
    }
    if (g_abort)
      break;
    synth_handle_midi(&st, bank, ev.status, ev.data1, ev.data2);
  }

  if (!g_abort)
    Sleep(400);

  vxd_all_off();
  vxd_free_all();
  if (g_timeEndPeriod)
    g_timeEndPeriod(1);
  CloseHandle(g_vxd);
  VirtualFree(smf, 0, MEM_RELEASE);
  VirtualFree(bank, 0, MEM_RELEASE);
  VirtualFree(midBuf, 0, MEM_RELEASE);

  out_str("Playback finished (");
  out_u32(st.notesPlayed);
  out_str(" notes, ");
  out_u32(lastTimeMs / 1000u);
  out_str(" s).\r\n");
  return 0;
}

void __stdcall start(void) {
  g_stdout = GetStdHandle(STD_OUTPUT_HANDLE);
  SetConsoleCtrlHandler(ctrl_handler, TRUE);

  HMODULE hWinmm = LoadLibraryA("WINMM.DLL");
  if (hWinmm) {
    g_timeGetTime = (PFN_timeGetTime)GetProcAddress(hWinmm, "timeGetTime");
    g_timeBeginPeriod = (PFN_timeBeginPeriod)GetProcAddress(hWinmm, "timeBeginPeriod");
    g_timeEndPeriod = (PFN_timeEndPeriod)GetProcAddress(hWinmm, "timeEndPeriod");
  }

  char args[8][260];
  int argc = split_args(GetCommandLineA(), args);
  int rc = 0;

  if (argc >= 3 && str_eq_ci(args[1], "info")) {
    rc = cmd_info(args[2]);
  } else if (argc >= 3 && str_eq_ci(args[1], "test")) {
    u8 prog = (argc >= 4) ? (u8)parse_u32(args[3]) : 0u;
    rc = cmd_test(args[2], prog);
  } else if (argc >= 4 && str_eq_ci(args[1], "play")) {
    rc = cmd_play(args[2], args[3]);
  } else {
    out_str("ALISF2 0.2.0 - ALi M5451 Hardware Wavetable SF2/MIDI Player\r\n");
    out_str("Usage:\r\n");
    out_str("  ALISF2 info <bank.sf2>             Inspect SF2 presets and DMA size\r\n");
    out_str("  ALISF2 test <bank.sf2> [prog]      Play hardware synth arpeggio + drums\r\n");
    out_str("  ALISF2 play <bank.sf2> <song.mid>  Play Standard MIDI file via M5451 HW\r\n");
    rc = 1;
  }

  if (hWinmm)
    FreeLibrary(hWinmm);
  ExitProcess((UINT)rc);
}
