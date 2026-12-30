#include "store_runtime.h"
#include "store_api.h"
#include "pkg_scanner.h"
#include "notification.h"
#include "installer.h"
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

extern const unsigned char pkgmgr_store_elf[], pkgmgr_store_elf_end[];

static void *launch(void *unused) {
    (void)unused;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in target = {0};
    target.sin_family = AF_INET;
    target.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    target.sin_port = htons(9021);
    struct timeval timeout = {10, 0};
    size_t length = (size_t)(pkgmgr_store_elf_end - pkgmgr_store_elf), sent = 0;
    if (fd < 0) goto fail;
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    if (!length || connect(fd, (struct sockaddr *)&target, sizeof(target))) goto fail;
    while (sent < length) {
        ssize_t n = send(fd, pkgmgr_store_elf + sent, length - sent, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) goto fail;
        sent += (size_t)n;
    }
    if (shutdown(fd, SHUT_WR)) goto fail;
    install_log("[STORE] Embedded Store launcher delivered (%zu bytes). Await Store notifications.", length);
    /* elfldr uses this connection for child stdio. Drain bounded output while
     * the short launcher runs, without treating delivery as hook readiness. */
    char output[2048];
    for (unsigned reads = 0; reads < 64; reads++) {
        ssize_t n = recv(fd, output, sizeof(output), 0);
        if (n <= 0) break;
    }
    close(fd);
    return NULL;
fail:
    install_log("[STORE] Launcher delivery failed after %zu/%zu bytes (errno %d). No automatic resend.", sent, length, errno);
    if (fd >= 0) close(fd);
    ps5_notify("PKG Manager: Store launcher failed. Check elfldr on port 9021 and restart the payload.");
    return NULL;
}

void store_runtime_start_if_ready(void) {
    static int attempted;
    if (attempted || !store_api_available() || !pkg_scanner_get_count()) return;
    attempted = 1;
    pthread_t worker;
    if (pthread_create(&worker, NULL, launch, NULL)) {
        ps5_notify("PKG Manager: could not start Store launcher worker.");
        return;
    }
    pthread_detach(worker);
}
