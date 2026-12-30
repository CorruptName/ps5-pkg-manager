/* Startup-only integration probe. Receives READY, closes IPC, never sends
 * INSTALL/SUBMIT. Run only while the real install queue is idle. */
#include "install_process.h"
#include "install_ipc.h"
#include <stdio.h>
#include <stdarg.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/socket.h>
static int log_fd=-1;
void install_log(const char *fmt,...) {
 char b[1024];va_list ap;va_start(ap,fmt);
 int n=vsnprintf(b,sizeof(b)-2,fmt,ap);va_end(ap);
 if(n<0)return;if(n>(int)sizeof(b)-2)n=sizeof(b)-2;
 b[n++]='\n';write(log_fd,b,n);
}
int main(void) {
 log_fd=open("/data/pkgmgr/startup-probe.txt",O_WRONLY|O_CREAT|O_TRUNC,0666);
 if(log_fd<0)return 1;
 int fd=-1;int rc=install_process_start(&fd);
 install_log("[STARTUP_PROBE] loopback callback result=%d",rc);
 if(rc==0) {
  install_ipc_response_t response={0};
  rc=install_ipc_transfer(fd,&response,sizeof(response),0,30000,NULL);
  install_log("[STARTUP_PROBE] ready transfer=%d op=%u result=0x%08X pid=%d",rc,response.op,(unsigned)response.result,response.pid);
  shutdown(fd,SHUT_RDWR);close(fd);
 }
 install_log("[STARTUP_PROBE] finished; no install request sent");close(log_fd);return 0;
}
