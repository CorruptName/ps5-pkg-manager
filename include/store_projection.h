#ifndef PKGMGR_STORE_PROJECTION_H
#define PKGMGR_STORE_PROJECTION_H
#include <jansson.h>
#include "../store/client/apps/kfc-store-broker/include/catalog_limits.h"
/* Consumes neither input. Only the returned native-only mapping has package IDs. */
typedef struct { size_t products, original_bytes, bytes; int compact_pass; } store_projection_stats_t;
json_t *store_projection_build(json_t *products, json_t *layout, store_projection_stats_t *stats);
#endif
