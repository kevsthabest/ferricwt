# FerricWT — ALi M5451 Hardware Wavetable SF2/MIDI Stack for Windows 98 SE

Native Windows 98 SE driver and user-mode tools for playing SoundFont 2 (`.SF2`) banks directly on the **ALi M5451 (`PCI VEN_10B9 & DEV_5451`)** 32-voice hardware wavetable synthesizer without modifying or disturbing the stock `ALi51WDM.sys` Wave/Mixer driver.

## Hardware-Proven Channel Split (Phase 1A)

Phase 1A read-only probing (`ALIPROBE.EXE` idle + during stock `WINMM` WAV playback) on a Toshiba Dynabook SS 2000M (Win98 SE, `ALi51WDM.sys` v5.12.01.5260) confirmed:

- M5451 at `PCI 00:06.0` (rev `0x01`, `BAR0=0xED00`, `IRQ=11`), `STIMER` active at 48 kHz.
- Stock Wave playback uses **channel 0 only** (`Union START_A = 0x00000001`).
- **Upper channels `16..31` are 100% idle.**

## Components (0.2.0 — Milestone 1B)

- **`FERRICWT.VXD`**: Static Win98 SE LE VxD (`device=FERRICWT.VXD` under `[386Enh]` in `SYSTEM.INI`).
  - Read-only PCI/M5451 register probe (`IOCTL_FERRICWT_PROBE`).
  - Physically contiguous `<1 GiB` DMA slab allocator via VMM `_PageAllocate` / `_PageFree` (`IOCTL_FERRICWT_ALLOC_SLAB`, `IOCTL_FERRICWT_WRITE_SLAB`, `IOCTL_FERRICWT_FREE_ALL`).
  - Hardware voice control strictly isolated to upper channels `16..31` (`IOCTL_FERRICWT_VOICE_ON`, `IOCTL_FERRICWT_VOICE_OFF`, `IOCTL_FERRICWT_VOICE_UPDATE`, `IOCTL_FERRICWT_ALL_OFF`) with `cli`/`sti`-protected `GC_CIR` save/restore and Ring-0 physical bounds validation.
- **`ALIPROBE.EXE`**: Phase 1A read-only channel-mask sampler (`ALIPROBE` idle or `ALIPROBE play [wav]`).
- **`ALISF2.EXE`**: Standalone Win32 SF2 + Standard MIDI File (`.MID`) hardware player (0 MSVCRT, Pentium i586, OS/Subsys 4.0):
  - `ALISF2 info <bank.sf2>` — inspect SF2 presets, drums, and DMA memory requirement.
  - `ALISF2 test <bank.sf2> [prog]` — upload one preset + drums and play a hardware arpeggio + chord test on voices `16..20`.
  - `ALISF2 play <bank.sf2> <song.mid>` — upload SF2 samples into M5451 DMA slabs and play a Format 0/1 `.MID` file in real time on voices `16..31` (16-voice GM polyphony, Ch 10 drums, pitch bend, CC7/CC11/CC10/CC64).

## Install & Rollback

1. Copy `FERRICWT.VXD` to `C:\WINDOWS\SYSTEM\FERRICWT.VXD` (replaces 0.1.0 in place; `device=FERRICWT.VXD` in `SYSTEM.INI [386Enh]` stays unchanged).
2. Copy `ALISF2.EXE` and `ALIPROBE.EXE` to `C:\FWT\`.
3. Reboot once so Win98 loads `FERRICWT.VXD` 0.2.0.
4. Rollback: remove `device=FERRICWT.VXD` from `SYSTEM.INI` and delete `FERRICWT.VXD`. Stock `ALi51WDM.sys` is never modified.

## Build

```bash
bash build.sh
gcc -O2 -Wall -Wextra -Wno-unused-function -fsanitize=address,undefined sf2_test.c -o sf2_test && ./sf2_test
```
