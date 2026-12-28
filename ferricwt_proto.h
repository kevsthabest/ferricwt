/* ferricwt_proto.h - Shared IOCTL & telemetry contract between FERRICWT.VXD
 * and user-mode tools (ALIPROBE.EXE, ALISF2.EXE) for ALi M5451 (10B9:5451). */
#ifndef FERRICWT_PROTO_H
#define FERRICWT_PROTO_H

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

#define FERRICWT_MAGIC         0x54574646u /* "FFWT" */
#define FERRICWT_VER           0x00010000u

/* W32_DEVICEIOCONTROL codes on \\.\FERRICWT */
#define IOCTL_FERRICWT_PROBE   1u

typedef struct {
  u32 magic;
  u32 version;
  u32 found;        /* 1 if PCI 10B9:5451 found at Device_Init */
  u32 bus;
  u32 dev;
  u32 func;
  u32 rev;
  u32 pciCmd;
  u32 bar0;         /* I/O base address (BAR0 & ~3) */
  u32 irq;
  /* Live read-only M5451 global register snapshot (zero writes) */
  u32 regStart;     /* BAR0 + 0x80: active channel bitmask (0..31) */
  u32 regStop;      /* BAR0 + 0x84 */
  u32 regAint;      /* BAR0 + 0x98: address interrupt status (0..31) */
  u32 regGcCir;     /* BAR0 + 0xA0: global control / current channel index */
  u32 regAinten;    /* BAR0 + 0xA4: address interrupt enable (0..31) */
  u32 regVolume;    /* BAR0 + 0xA8: global wave/music attenuation */
  u32 regMiscInt;   /* BAR0 + 0xB0: misc interrupt status */
  u32 regSTimer;    /* BAR0 + 0xC8: 48 kHz sample counter */
} FerricWtProbe;

static void fwt_zero(void *p, u32 n) {
  volatile u8 *b = (volatile u8 *)p;
  while (n--)
    *b++ = 0;
}

static void fwt_copy(void *d, const void *s, u32 n) {
  volatile u8 *a = (volatile u8 *)d;
  const volatile u8 *b = (const volatile u8 *)s;
  while (n--)
    *a++ = *b++;
}

#endif /* FERRICWT_PROTO_H */
