#include "ferricwt_proto.h"
#define FM_INFO 1
#define FM_ARM 2
#define FM_PULL 3
#define FM_STOP 4
#define FM_ID 0x4d505501u
#define FM_RESET 0x1000000u
#define FM_LIMIT 32u
typedef struct {
  u32 id, installed, armed, active;
  u32 reads, commands, last_command, data, events, resets, exits;
  u32 denied, overruns, count, words[FM_LIMIT];
} FmBatch;
