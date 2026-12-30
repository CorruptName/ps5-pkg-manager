#include "store_projection.h"
#include "assets_store_defaults.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *text(json_t *obj, const char *key) {
    const char *value = json_string_value(json_object_get(obj, key));
    return value ? value : "";
}

json_t *store_projection_build(json_t *products, json_t *layout, store_projection_stats_t *stats) {
    size_t count = json_array_size(products);
    *stats = (store_projection_stats_t){.products = count};
    if (!count || count > 1000 || !json_is_object(layout)) return NULL;
    json_t *base = json_loads(store_projection_template, JSON_REJECT_DUPLICATES, NULL);
    json_t *pages = json_array(), *mapping = json_array(), *safe = json_object(), *result = NULL;
    if (!base || !pages || !mapping || !safe) goto done;
    json_t *page = NULL;
    for (size_t i = 0; i < count; i++) {
        if (i % 20 == 0) {
            page = json_deep_copy(json_object_get(base, "categoryResponse"));
            if (!page) goto done;
            json_object_set_new(page, "offset", json_integer((json_int_t)i));
            json_object_set_new(page, "totalNumProducts", json_integer((json_int_t)count));
            json_object_set_new(page, "numProducts", json_integer((json_int_t)(count - i < 20 ? count - i : 20)));
            if (count > 20) json_object_del(page, "maxResults");
            if (json_array_append_new(pages, page)) goto done;
        }
        json_t *entry = json_array_get(products, i);
        char artwork[256];
        const char *path = text(entry, "coverUrl");
        if (strncmp(path, "/api/art/", 9)) goto done;
        snprintf(artwork, sizeof(artwork), "http://127.0.0.1:8844%s", path);
        const char *kind = text(entry, "kind");
        json_t *product = json_pack("{s:s,s:s,s:s,s:s,s:s,s:s,s:O,s:s,s:s,s:s,s:s}",
            "id", text(entry, "id"), "country", "GB", "language", "en-GB",
            "name", text(entry, "name"), "nameEn", text(entry, "name"),
            "type", !strcmp(kind, "dlc") ? "GAME.ADD_ON_UNIFIED_ENTITLEMENT" : "GAME.FULL_GAME",
            "targetPlatforms", json_object_get(entry, "platforms"), "packageKind", kind,
            "titleGroup", text(entry, "titleGroup"), "titleName", text(entry, "titleName"),
            "packageVersion", text(entry, "version"));
        if (!product) goto done;
        json_t *media = json_pack("{s:[],s:[{s:s,s:s,s:{}},{s:s,s:s,s:{}}]}", "videos", "images",
            "url", artwork, "type", "GAMEHUB_COVER_ART", "metadata",
            "url", artwork, "type", "MASTER", "metadata");
        json_object_set_new(product, "media", media);
        const char *description = text(entry, "description");
        if (*description) json_object_set_new(product, "description", json_string(description));
        json_object_set(product, "sizeBytes", json_object_get(entry, "sizeBytes"));
        if (json_array_append_new(json_object_get(page, "products"), product)) goto done;
        json_t *selection = json_pack("{s:s,s:s,s:s,s:s}", "storeProductId", text(entry, "id"),
            "packageId", text(entry, "packageId"), "gameId", text(entry, "titleGroup"), "kind", kind);
        if (!selection || json_array_append_new(mapping, selection)) goto done;
    }
    json_object_set(safe, "view", json_object_get(base, "view"));
    json_object_set(safe, "categoryPages", pages);
    json_object_set(safe, "categoryResponse", json_array_get(pages, 0));
    json_object_set(safe, json_integer_value(json_object_get(layout, "version")) == 2 ?
        "nativeStoreLayoutV2" : "nativeStoreLayout", layout);
    /* Preserve all products and art. Optional descriptions and duplicate names are dropped if needed
     * to fit the existing ShellUI visual staging capacity. Never truncate pages. */
    for (int attempt = 0; attempt < 3; attempt++) {
        char *encoded = json_dumps(safe, JSON_COMPACT | JSON_ENSURE_ASCII);
        size_t bytes = encoded ? strlen(encoded) : 0;
        stats->bytes = bytes; stats->compact_pass = attempt;
        if (!attempt) stats->original_bytes = bytes;
        free(encoded);
        if (bytes && bytes <= PKGMGR_STORE_VISUAL_BYTES) {
            result = json_pack("{s:i,s:O,s:O}", "version", 1, "storeSafe", safe, "packageSelections", mapping);
            break;
        }
        size_t p, n; json_t *part, *product;
        json_array_foreach(pages, p, part)
            json_array_foreach(json_object_get(part, "products"), n, product) {
                json_object_del(product, "description");
                if (attempt >= 1 && json_equal(json_object_get(product, "name"),
                                               json_object_get(product, "nameEn")))
                    json_object_del(product, "nameEn");
            }
    }
done:
    json_decref(base); json_decref(pages); json_decref(mapping); json_decref(safe);
    return result;
}
