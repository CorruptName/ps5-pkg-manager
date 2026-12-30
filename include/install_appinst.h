#ifndef INSTALL_APPINST_H
#define INSTALL_APPINST_H

#include "install_service.h"

/* Native pointer-bearing ABI. Only the helper constructs these structures;
 * they are never sent over IPC. */
typedef struct {
    const char *uri;
    const char *ex_uri;
    const char *playgo_scenario_id;
    const char *content_id;
    const char *content_name;
    const char *icon_url;
    uint32_t slot;
    uint32_t is_playgo;
    uint64_t reserved[7];
} pkg_metadata_t;

typedef struct {
    char languages[30][8];
    char playgo_scenario_ids[64][3];
    char content_ids[64][48];
    unsigned char unknown[6488];
} playgo_info_t;

INSTALL_ABI_ASSERT(sizeof(pkg_metadata_t) == 0x70, "AppInstUtil metadata size");
INSTALL_ABI_ASSERT(sizeof(pkg_info_t) == 0x38, "AppInstUtil package info size");
INSTALL_ABI_ASSERT(sizeof(playgo_info_t) == 0x2708, "AppInstUtil PlayGo size");

typedef int (*install_native_status_fn)(const char *, SceAppInstallStatusInstalled *);
int install_query_native_status(install_native_status_fn query, const char *content_id,
                                SceAppInstallStatusInstalled *out);

int sceAppInstUtilInitialize(void);
int sceAppInstUtilTerminate(void);
int sceAppInstUtilInstallByPackage(const pkg_metadata_t *, pkg_info_t *, playgo_info_t *);
int sceAppInstUtilGetInstallStatus(const char *, SceAppInstallStatusInstalled *);
int sceAppInstUtilAppInstallAll(void *);

#endif
