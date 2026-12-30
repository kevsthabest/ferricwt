/* ferricwt_proto.h - Shared IOCTL & telemetry contract between FERRICWT.VXD
 * and user-mode tools (ALIPROBE.EXE, ALISF2.EXE) for ALi M5451 (10B9:5451). */
#ifndef FERRICWT_PROTO_H
#define FERRICWT_PROTO_H

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef signed char i8;
typedef signed short i16;
typedef signed int i32;

#define FERRICWT_MAGIC            0x54574646u /* "FFWT" */
#define FERRICWT_VER              0x00030000u

/* Census-verified safe range: excludes ch 0 (stock playback) and ch 31 (capture). */
#define FERRICWT_VOICE_MIN        1u
#define FERRICWT_VOICE_MAX        30u
#define FERRICWT_VOICE_COUNT      30u
#define FERRICWT_VOICE_MASK       0x7FFFFFFEu
#define FERRICWT_UPPER_MASK       FERRICWT_VOICE_MASK

#define FERRICWT_MAX_SLABS        32u
#define FERRICWT_MAX_SLAB_BYTES   (4u * 1024u * 1024u)
#define FERRICWT_MAX_TOTAL_BYTES  (32u * 1024u * 1024u)

/* W32_DEVICEIOCONTROL codes on \\.\FERRICWT */
#define IOCTL_FERRICWT_PROBE        1u
#define IOCTL_FERRICWT_ALLOC_SLAB   2u
#define IOCTL_FERRICWT_WRITE_SLAB   3u
#define IOCTL_FERRICWT_FREE_ALL     4u
#define IOCTL_FERRICWT_VOICE_ON     5u
#define IOCTL_FERRICWT_VOICE_OFF    6u
#define IOCTL_FERRICWT_VOICE_UPDATE 7u
#define IOCTL_FERRICWT_ALL_OFF      8u

#define FERRICWT_UPD_DELTA          0x01u
#define FERRICWT_UPD_VOL_PAN        0x02u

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

typedef struct {
  u32 sizeBytes;
} FerricWtAllocIn;

typedef struct {
  u32 slabId;
  u32 physAddr;
  u32 sizeBytes;
  u32 totalSlabs;
} FerricWtAllocOut;

typedef struct {
  u32 slabId;
  u32 offset;
  u32 length;
  /* Followed immediately by `length` bytes of PCM payload */
} FerricWtWriteIn;

typedef struct {
  u32 voice;        /* 16..31 (hard-enforced in Ring-0) */
  u32 lbaPhys;      /* physical byte address inside an allocated slab */
  u16 cso;          /* initial sample offset (samples) */
  u16 eso;          /* end sample offset (samples - 1, >= 3) */
  u16 delta;        /* phase step: round(rate * 4096 / 48000), >= 1 */
  u8  volAtten;     /* 8-bit 0.375 dB attenuation (0=loudest, 0xFF=silent) */
  u8  pan;          /* 7-bit 4DWAVE pan (0=center) */
  u32 looping;      /* 0=one-shot, 1=loop */
} FerricWtVoiceOn;

typedef struct {
  u32 voice;        /* 16..31 */
} FerricWtVoiceOff;

typedef struct {
  u32 voice;        /* 16..31 */
  u32 flags;        /* FERRICWT_UPD_DELTA | FERRICWT_UPD_VOL_PAN */
  u16 delta;
  u8  volAtten;
  u8  pan;
} FerricWtVoiceUpdate;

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
