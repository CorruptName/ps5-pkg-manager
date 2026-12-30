#include "pkg_cache.h"
#include "icon_blurhash.h"
#include "miniz.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include "store_windows_compat.h"
#include <crtdbg.h>
#else
#include <unistd.h>
#endif

/* Offline artwork must never call the NAS, parse a package, or hash its header. */
int smb_client_calc_checksum(const char *p, char *o, size_t n) { (void)p; (void)o; (void)n; abort(); }
int pkg_parser_get_icon(const char *p, uint64_t off, uint32_t n, uint8_t **out, size_t *len) {
    (void)p; (void)off; (void)n; (void)out; (void)len; abort();
}
int icon_compute_blurhash(const uint8_t *data, size_t n, char *out, size_t cap) {
    (void)data; (void)n; (void)out; (void)cap; abort();
}
mz_ulong mz_crc32(mz_ulong crc, const unsigned char *ptr, size_t n) { (void)crc; (void)ptr; (void)n; abort(); }

static void icon(const char *root, const char *key, int valid) {
    char path[2048]; snprintf(path, sizeof(path), "%s/%s/icon.png", root, key);
    FILE *f = fopen(path, "wb"); assert(f);
    assert(fwrite(valid ? "\x89PNG\r\n\x1a\nTEST" : "broken image", 1, 12, f) == 12);
    assert(!fclose(f));
}
static void expect(const pkg_detail_t *p, int success) {
    uint8_t *data = NULL; size_t bytes = 0;
    int rc = pkg_cache_get_icon_for_detail(p, &data, &bytes);
    assert((rc == 0) == success);
    if (success) assert(data && bytes == 12 && !memcmp(data, "\x89PNG", 4));
    else assert(!data && !bytes);
    free(data);
}
int main(int argc, char **argv) {
#ifdef _WIN32
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
    assert(argc == 2);
#ifdef _WIN32
    assert(!_putenv_s("PKG_CACHE_DIR", argv[1]));
#else
    assert(!setenv("PKG_CACHE_DIR", argv[1], 1));
#endif
    pkg_detail_t p = {0};
    strcpy(p.path, "smb://unreachable/share/old/title.pkg");
    strcpy(p.title_id, "PPSA00001"); strcpy(p.content_id, "EP0000-PPSA00001_00-EXAMPLE000000001");
    strcpy(p.app_version, "01.000.000"); p.pkg_type = PKG_TYPE_BASE;
    p.mtime = 1700000000; p.file_size = 5000000000ULL;
    p.has_icon = 1; p.icon_offset = 4000000000ULL; p.icon_size = 12;
    char key[33], key2[33];
    snprintf(key, sizeof(key), "%08x%016llx12345678", (uint32_t)p.mtime, (unsigned long long)p.file_size);
    snprintf(key2, sizeof(key2), "%08x%016llx87654321", (uint32_t)p.mtime, (unsigned long long)p.file_size);
    assert(!pkg_cache_update_meta(key, &p)); icon(argv[1], key, 1);
    expect(&p, 1); /* old NAS path no longer exists */
    strcpy(p.path, "smb://unreachable/share/[[ VERIFIED ]]/title.pkg"); expect(&p, 1);
    pkg_detail_t mismatch = p; mismatch.content_id[0] = 'U'; expect(&mismatch, 0);
    mismatch = p; mismatch.app_version[1] = '2'; expect(&mismatch, 0);
    mismatch = p; mismatch.file_size++; expect(&mismatch, 0);
    mismatch = p; mismatch.mtime++; expect(&mismatch, 0);
    mismatch = p; mismatch.icon_offset++; expect(&mismatch, 0);
    icon(argv[1], key, 0); expect(&p, 0); icon(argv[1], key, 1);
    assert(!pkg_cache_update_meta(key2, &p)); icon(argv[1], key2, 1); expect(&p, 0);
    puts("Cached artwork: offline/moved paths, identity/version/size/mtime validation, corrupt PNG and ambiguous entries passed");
    return 0;
}
