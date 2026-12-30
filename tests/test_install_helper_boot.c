#define INSTALL_BOOT_TEST 1
#include "../src/install_helper_boot.c"
#include <assert.h>
#include <string.h>
#include <stdio.h>
static int mode, initialized, opened, closed, stdout_calls, file_calls;
static int unused_resolver(int h, const char *n, void *p) { (void)h;(void)n;(void)p;return -1; }
int __crt_syscall_init(payload_args_t *args) {
 assert(args && args->sys_dynlib_dlsym); initialized++; return mode == 2 ? -1 : 0;
}
intptr_t install_boot_syscall(intptr_t op, intptr_t a, intptr_t b, intptr_t c) {
 if(op==SYS_open) {
  assert(!strcmp((const char*)a,INSTALL_BOOT_PATH));
  assert(b==(O_WRONLY|O_CREAT|O_TRUNC)); assert(c==0666);
  opened++;return mode==1 ? -1 : 7;
 }
 if(op==SYS_write) {
  assert(a==1||a==7);assert((size_t)c==strlen((const char*)b));
  assert(strstr((const char*)b,"[HELPER_BOOT]"));
  if(a==1)stdout_calls++;else file_calls++;
  return mode==3 ? -1 : c;
 }
 assert(op==SYS_close && a==7);closed++;return 0;
}
int main(void) {
 install_helper_boot_trace(NULL);
 payload_args_t empty={0};install_helper_boot_trace(&empty);assert(!initialized);
 payload_args_t args={unused_resolver};
 for(mode=0;mode<4;mode++) {
  initialized=opened=closed=stdout_calls=file_calls=0;
  install_helper_boot_trace(&args);assert(initialized==1);
  if(mode==2) {assert(!opened&&!closed&&!stdout_calls&&!file_calls);continue;}
  assert(opened==1&&stdout_calls==2);
  assert(closed==(mode==1?0:1));assert(file_calls==(mode==1?0:2));
 }
 puts("Boot marker: bootstrap failure, file/write errors, null arguments and successful marker passed");
}
