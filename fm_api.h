#ifndef FM_API_H
#define FM_API_H
#include "ferricwt_proto.h"
#define FM_INFO 1
#define FM_ARM 2
#define FM_PULL 3
#define FM_STOP 4
#define FM_MAGIC 0x464d0101u
#define FM_MAX 32
typedef struct { u32 tick, value; } FmWrite;
typedef struct {
  u32 magic, installed, armed, active, writes, denied, lost, exits, count, now;
  FmWrite data[FM_MAX];
} FmBatch;
#endif
