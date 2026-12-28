#include "fm_render.h"
#ifdef _WIN32
#include <windows.h>
static unsigned ms(void) { return GetTickCount(); }
#else
#include <time.h>
#include <stdio.h>
static unsigned ms(void) { return (unsigned)(clock()*1000.0/CLOCKS_PER_SEC); }
#endif
static opl3_chip chip;
static int16_t pcm[FRAMES*2];
static int bench(int all) {
  OPL3_Reset(&chip,RATE);
  tone(&chip,all);
  unsigned begin=ms(), audio=0;
  for (int i=0;i<500;i++) {
    OPL3_GenerateStream(&chip,pcm,FRAMES);
    volume(pcm,50);
    for (int j=0;j<2*FRAMES;j++) audio+=pcm[j]!=0;
  }
  unsigned elapsed=ms()-begin;
  volume(pcm,0);
  for (int j=0;j<2*FRAMES;j++) if (pcm[j]) return 1;
  const char *fmt="%u voice(s), 5000 ms audio in %u ms, nonzero samples %u.\r\n";
#ifdef _WIN32
  char line[128];
  DWORD n;
  int len=wsprintfA(line,fmt,all?18:1,elapsed,audio);
  WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),line,len,&n,NULL);
#else
  printf(fmt,all?18:1,elapsed,audio);
#endif
  return !audio || elapsed>=5000;
}
#ifdef _WIN32
void WINAPI start(void) { int a=bench(0); ExitProcess(a|bench(1)); }
#else
int main(void) { return bench(0)|bench(1); }
#endif
