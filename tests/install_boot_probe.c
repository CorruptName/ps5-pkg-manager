/* Independent entry/runtime check; no install APIs or Store hooks. Build with
 * the helper entry shim and override both paths for an isolated live test. */
#include <fcntl.h>
#include <unistd.h>
#ifndef INSTALL_PROBE_MAIN_PATH
#define INSTALL_PROBE_MAIN_PATH "/data/pkgmgr/marker-probe-main.txt"
#endif
int main(void) {
    static const char line[] = "[MARKER_PROBE] SDK runtime and main reached\n";
    write(1, line, sizeof(line)-1);
    int fd = open(INSTALL_PROBE_MAIN_PATH, O_WRONLY|O_CREAT|O_TRUNC, 0666);
    if (fd < 0) return 1;
    write(fd, line, sizeof(line)-1);
    close(fd);
    return 0;
}
