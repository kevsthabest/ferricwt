#include "vmmpu.h"
#include "mpu_api.h"

typedef struct {
  VmMpu uart;
  u32 owner, client;
  u32 reads, commands, last_command, data, events, resets, exits, denied;
} Bridge;

static u8 port_io(Bridge *b,u32 vm,u32 port,u32 out,u8 value) {
  if (!b->client || !vm || (port!=0x330 && port!=0x331) ||
      (b->owner && b->owner!=vm)) {
    ++b->denied;
    return out ? value : 0xff;
  }
  if (!out) {
    ++b->reads;
    return port==0x331 ? mpu_status(&b->uart) : mpu_input(&b->uart);
  }
  if (port==0x331) {
    b->last_command=value;
    ++b->commands;
    if (value==0xff || value==0x3f) b->owner=vm;
    mpu_command(&b->uart,value);
  } else if (b->owner==vm) {
    ++b->data;
    mpu_data(&b->uart,value);
  } else ++b->denied;
  return value;
}

static void end_vm(Bridge *b,u32 vm) {
  if (vm && b->owner==vm) {
    mpu_reset(&b->uart);
    b->owner=0;
    ++b->exits;
  }
}
static void snapshot(Bridge *b,FmBatch *r,u32 installed,int drain) {
  r->count=0;
  if (drain) {
    while (r->count<FM_LIMIT && mpu_take(&b->uart,&r->words[r->count])) {
      if (r->words[r->count++]==MPU_SILENCE) ++b->resets;
      else ++b->events;
    }
  }
  r->id=FM_ID;
  r->installed=installed;
  r->armed=b->client!=0;
  r->active=b->owner!=0;
  r->reads=b->reads;
  r->commands=b->commands;
  r->last_command=b->last_command;
  r->data=b->data;
  r->events=b->events;
  r->resets=b->resets;
  r->exits=b->exits;
  r->denied=b->denied;
  r->overruns=b->uart.overruns;
}
