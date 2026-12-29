#ifndef OPLIO_API_H
#define OPLIO_API_H
#include "ferricwt_proto.h"
#define OPLIO_INFO 1
#define OPLIO_ARM 2
#define OPLIO_PULL 3
#define OPLIO_STOP 4
#define OPLIO_MAGIC 0x464d0101u
#define OPLIO_MAX 32
typedef struct { u32 tick, value; } OplWrite;
typedef struct {
  u32 magic, installed, armed, active, writes, denied, lost, exits, count, now;
  OplWrite data[OPLIO_MAX];
} OplBatch;
#endif
