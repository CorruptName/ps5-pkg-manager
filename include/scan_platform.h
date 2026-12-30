#ifndef PKGMGR_SCAN_PLATFORM_H
#define PKGMGR_SCAN_PLATFORM_H
#include <string.h>

/* Resolve from scanner data equally for fresh scans and cached manifests.
 * The parent folder is a hint only. A collection root can contain both. */
static inline const char *scan_platform(const char *title,const char *content,const char *path) {
    const char *dash = content ? strchr(content,'-') : NULL;
    const char *ids[2] = {title,dash ? dash+1 : NULL};
    for (unsigned i=0;i<2;i++) {
        if (!ids[i]) continue;
        if (!strncmp(ids[i],"PPSA",4)) return "PS5";
        if (!strncmp(ids[i],"CUSA",4)) return "PS4";
    }
    const char *platform="";
    if (!path) return platform;
    if (!strncmp(path,"smb://",6)) path=strchr(path+6,'/');
    while (path && *path) {
        const char *end=strpbrk(path,"/\\");
        if (!end) break; /* never infer from filename */
        if (end-path==3 && (path[0]=='P'||path[0]=='p') && (path[1]=='S'||path[1]=='s')) {
            if (path[2]=='4') platform="PS4";
            if (path[2]=='5') platform="PS5";
        }
        path=end+1;
    }
    return platform;
}
#endif
