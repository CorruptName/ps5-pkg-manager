/* Write the native ABI by offsets, independently of our C field layout. This
 * catches the old truncated structure even when both IPC peers agree on it. */
#include "install_appinst.h"
#include "install_ipc.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int fail;
static int native_fixture(const char *id, SceAppInstallStatusInstalled *status) {
    assert(!strcmp(id, "fixture"));
    unsigned char *raw = (unsigned char *)status;
    memset(raw, 0x5a, 4096); /* future trailing output stays in scratch */
    memcpy(raw, "transferring\0", 13);
    memcpy(raw + 0x10, "digital\0", 8);
    float remain = 2.5f;
    uint64_t down = 123456789, total = 987654321;
    int32_t error = 0x12345678, copy = 76;
    memcpy(raw + 0x18, &remain, sizeof(remain));
    memcpy(raw + 0x20, &down, sizeof(down));
    memcpy(raw + 0x30, &total, sizeof(total));
    memcpy(raw + 0xa0, &error, sizeof(error));
    memcpy(raw + 0x2c0, &copy, sizeof(copy));
    raw[0x2c4] = 1;
    return fail ? INSTALL_SERVICE_DISCONNECTED : 0;
}
int main(void) {
    struct { install_ipc_response_t response; unsigned char guard[256]; } wire;
    assert(INSTALL_IPC_VERSION == 3);
    assert(sizeof(wire.response) == 864);
    for (int i = 0; i < 100; ++i) {
        memset(&wire, 0xa7, sizeof(wire));
        assert(install_query_native_status(native_fixture, "fixture", &wire.response.status) == 0);
        assert(!strcmp(wire.response.status.status, "transferring"));
        assert(wire.response.status.downloaded_size == 123456789);
        assert(wire.response.status.total_size == 987654321);
        assert(wire.response.status.remain_time == 2.5f);
        assert(wire.response.status.error_info.error_code == 0x12345678);
        assert(wire.response.status.local_copy_percent == 76);
        assert(wire.response.status.is_copy_only);
        assert(!wire.response.status.error_info.description[511]);
        assert(!wire.response.status.patch_version[11]);
        for (unsigned j = 0; j < sizeof(wire.guard); ++j) assert(wire.guard[j] == 0xa7);
        assert(wire.response.magic == 0xa7a7a7a7u);
    }
    fail = 1;
    assert(install_query_native_status(native_fixture, "fixture", &wire.response.status) == INSTALL_SERVICE_DISCONNECTED);
    SceAppInstallStatusInstalled empty = {0};
    assert(!memcmp(&wire.response.status, &empty, sizeof(empty)));
    puts("Native status ABI: offsets, 100 polls, 4KiB scratch, wire canaries and failed-query isolation passed");
}
