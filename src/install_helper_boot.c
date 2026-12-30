/* Pre-import file marker using the existing SDK syscall bootstrap. The SDK
 * initializes its state again at _start; no service or install API runs here. */
#include <stddef.h>
#include <stdint.h>
#include <fcntl.h>
#if defined(INSTALL_BOOT_TEST)
typedef struct { int (*sys_dynlib_dlsym)(int, const char *, void *); } payload_args_t;
#define SYS_write 4
#define SYS_open 5
#define SYS_close 6
#else
#include <ps5/payload.h>
#include <sys/syscall.h>
#endif
#ifndef INSTALL_BOOT_PATH
#define INSTALL_BOOT_PATH "/data/pkgmgr/helper-boot.txt"
#endif
extern int __crt_syscall_init(payload_args_t *);
extern intptr_t install_boot_syscall(intptr_t, intptr_t, intptr_t, intptr_t);
static void emit(int fd, const char *line) {
    size_t n = 0;
    while (line[n]) ++n;
    install_boot_syscall(SYS_write, 1, (intptr_t)line, n);
    if (fd >= 0) install_boot_syscall(SYS_write, fd, (intptr_t)line, n);
}
void install_helper_boot_trace(payload_args_t *args) {
    if (!args || !args->sys_dynlib_dlsym || __crt_syscall_init(args) != 0) return;
    intptr_t fd = install_boot_syscall(SYS_open, (intptr_t)INSTALL_BOOT_PATH,
        O_WRONLY | O_CREAT | O_TRUNC, 0666);
    emit((int)fd, "[HELPER_BOOT] loader entry reached; before SDK runtime\n");
    emit((int)fd, "[HELPER_BOOT] entering original SDK _start\n");
    if (fd >= 0) install_boot_syscall(SYS_close, fd, 0, 0);
}
