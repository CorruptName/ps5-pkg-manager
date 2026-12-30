#include "install_appinst.h"
#include <string.h>

/* Keep native output away from the wire reply and its neighboring stack
 * state. Extra capacity matches the existing Store installer's scratch area. */
int install_query_native_status(install_native_status_fn query, const char *content_id,
                                SceAppInstallStatusInstalled *out) {
    union {
        SceAppInstallStatusInstalled known;
        _Alignas(16) unsigned char bytes[4096];
    } scratch = {0};
    if (!query || !content_id || !out) return INSTALL_SERVICE_UNAVAILABLE;
    memset(out, 0, sizeof(*out));
    int rc = query(content_id, &scratch.known);
    if (rc != 0) return rc;
    *out = scratch.known;
    out->status[sizeof(out->status)-1] = 0;
    out->src_type[sizeof(out->src_type)-1] = 0;
    out->error_info.description[sizeof(out->error_info.description)-1] = 0;
    out->error_info.type[sizeof(out->error_info.type)-1] = 0;
    out->patch_version[sizeof(out->patch_version)-1] = 0;
    return 0;
}
