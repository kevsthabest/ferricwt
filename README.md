# FerricWT — ALi M5451 Hardware Wavetable Synth for Windows 98 SE

## Phase 1A (`0.1.0-probe`): Read-Only Channel-Mask Probe
Before building the hardware wavetable voice engine on upper channels `16..31`, Phase 1A verifies which hardware channels (`0..31`) stock `ALi51WDM.sys` actually uses during idle and live Wave playback.

- **`FERRICWT.VXD`**: Static Win98 SE LE VxD (`C:\WINDOWS\SYSTEM\FERRICWT.VXD`, `SYSTEM.INI [386Enh] device=FERRICWT.VXD`). Locates PCI `10B9:5451` BAR0 and exposes strictly read-only M5451 register snapshots over `\\.\FERRICWT`. Writes **zero** hardware registers.
- **`ALIPROBE.EXE`**: Samples `START_A` (`+0x80`), `AINTEN_A` (`+0xA4`), `AINT_A` (`+0x98`), `GC_CIR` (`+0xA0`), `VOLUME` (`+0xA8`), and `STIMER` (`+0xC8`) every 5 ms for 2 seconds.
  - `ALIPROBE.EXE` — idle baseline
  - `ALIPROBE.EXE play` — plays a stock Win98 WAV via `WINMM.DLL` while sampling

### Safe Rollback
Comment out `;device=FERRICWT.VXD` in `C:\WINDOWS\SYSTEM.INI` and delete `C:\WINDOWS\SYSTEM\FERRICWT.VXD`. Stock `ALi51WDM.sys` is untouched.
