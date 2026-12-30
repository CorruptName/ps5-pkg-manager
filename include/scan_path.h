#ifndef PKGMGR_SCAN_PATH_H
#define PKGMGR_SCAN_PATH_H
#include <string.h>
/* Dots inside names and NAS hostnames are not hidden path components. */
static inline int scan_path_hidden(const char *path) {
    if (!path) return 0;
    if (!strncmp(path,"smb://",6)) {
        path = strchr(path+6,'/'); if (!path) return 0;
    }
    while (*path) {
        while (*path=='/' || *path=='\\') path++;
        if (*path=='.') return 1;
        while (*path && *path!='/' && *path!='\\') path++;
    }
    return 0;
}
#endif
