#include "fm_core.h"
extern u32 fm_time(void);
u32 system_vm, installed;
static Bridge bridge;
extern u32 lock_irq(void);
extern void unlock_irq(u32);
typedef struct {
  u32 internal,vm,reserved,code,input,in_len,output,out_len,returned;
  u32 overlapped,device,process;
} Dioc;

u32 fm_io(u32 vm,u32 port,u32 out,u32 value) {
  return port_io(&bridge,vm==system_vm?0:vm,port,out,(u8)value,fm_time());
}
void fm_exit(u32 vm) {
  u32 flags=lock_irq();
  end_vm(&bridge,vm);
  unlock_irq(flags);
}
u32 fm_ioctl(Dioc *p) {
  if (!p) return 87;
  u32 op=p->code, key=p->device;
  if (!op) return 0;
  if (op==0xffffffffu || op==OPLIO_STOP) {
    u32 flags=lock_irq();
    if (key && bridge.client==key) fwt_zero(&bridge,sizeof bridge-sizeof bridge.queue);
    unlock_irq(flags);
    return 0;
  }
  if (op!=OPLIO_INFO && op!=OPLIO_ARM && op!=OPLIO_PULL) return 50;
  if (!p->output || p->out_len<sizeof(OplBatch) || !p->returned) return 122;
  OplBatch r;
  fwt_zero(&r,sizeof r);
  r.now=fm_time();
  u32 error=0, flags=lock_irq();
  if (op==OPLIO_ARM) {
    if (!key || installed!=1) error=21;
    else if (bridge.client) error=170;
    else bridge.client=key;
  }
  if (op==OPLIO_PULL && (!key || bridge.client!=key)) error=6;
  if (!error) snapshot(&bridge,&r,installed,op==OPLIO_PULL);
  unlock_irq(flags);
  if (error) return error;
  fwt_copy((void *)p->output,&r,sizeof r);
  *(u32 *)p->returned=sizeof r;
  return 0;
}
