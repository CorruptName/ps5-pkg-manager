#ifndef PKGMGR_STORE_QUEUE_BRIDGE_H
#define PKGMGR_STORE_QUEUE_BRIDGE_H
#include <jansson.h>
#include "pkg_parser.h"
int store_package_id(const char *path, char out[25]);
int store_identity(const char *role, const char *value, char out[25]);
int store_find_package(const char *id, pkg_detail_t *out);
/* Response objects are owned by the caller; no paths are returned. */
int store_queue_submit(const char *package_id, json_t **response);
int store_queue_selection(json_t *products, const char *group, json_t *selected, json_t **response);
int store_queue_submit_group(json_t *package_ids, json_t **response);
int store_queue_status(const char *job_id, json_t **response);
int store_queue_package_status(const char *package_id, json_t **response);
#endif
