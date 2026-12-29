#include "opl3.h"
#define FRAMES 480
#define RATE 48000
/* Isolated diagnostic tone. For timing, exercise all operators together. */
static void tone(opl3_chip *c,int all) {
  static const unsigned char slot[]={0,1,2,8,9,10,16,17,18};
  if (all) OPL3_WriteRegBuffered(c,0x105,1);
  for (int i=0;i<(all?18:1);i++) {
    int base=i/9*256, ch=base+i%9;
    for (int j=0;j<=3;j+=3) {
      int op=base+slot[i%9]+j;
      OPL3_WriteRegBuffered(c,op+0x20,0x21);
      OPL3_WriteRegBuffered(c,op+0x40,j?(all?36:12):32);
      OPL3_WriteRegBuffered(c,op+0x60,0xf0);
      OPL3_WriteRegBuffered(c,op+0x80,0x07);
    }
    OPL3_WriteRegBuffered(c,ch+0xc0,0x30);
    OPL3_WriteRegBuffered(c,ch+0xa0,0x98);
    OPL3_WriteRegBuffered(c,ch+0xb0,0x31);
  }
}
static void volume(int16_t *pcm,int level) {
  for (int i=0;i<2*FRAMES;i++) pcm[i]=(int16_t)((int)pcm[i]*level/100);
}
