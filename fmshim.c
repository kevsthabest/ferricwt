/* Runtime for the replaceable LGPL renderer. */
#include <stddef.h>
void *memset(void *p,int c,size_t n) {
  volatile unsigned char *b=p;
  while (n--) *b++=(unsigned char)c;
  return p;
}
int __stdcall DllMain(void *module,unsigned reason,void *reserved) {
  (void)module; (void)reason; (void)reserved;
  return 1;
}
