#ifndef PKGMGR_STORE_ART_H
#define PKGMGR_STORE_ART_H
#include "pkg_parser.h"

/* Local metadata only. 3 = background, 2 = unknown, 1 = cover only. */
int store_art_quality(const pkg_detail_t *pkg, const char *id);

/* Immutable cached picker graphics, shared by all game pages. */
const uint8_t *store_picker_art(const char *name,size_t *length);

/* Shared immutable badge. */
const uint8_t *store_platform_badge(const char *name,size_t *length);

/* Caller owns the returned PNG. A miss delegates to the normal icon route. */
int store_original_art(const pkg_detail_t *pkg, const char *id, const char *variant,
                       uint8_t **data, size_t *size);
#endif
