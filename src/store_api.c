#include "store_api.h"
#include "store_art.h"
#include "scan_platform.h"
#include "store_state.h"
#include "store_queue_bridge.h"
#include "store_projection.h"
#include "pkg_scanner.h"
#include "install_queue.h"
#include "assets_store_defaults.h"
#include <jansson.h>
#include <sodium.h>
#ifdef STORE_API_WINDOWS_TEST
#include "store_windows_compat.h"
#else
#include <pthread.h>
#include <unistd.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <fcntl.h>
#include <sys/stat.h>

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static store_state_t state;
static int ready;
static int password_required = 1;
int store_api_available(void) {
    pthread_mutex_lock(&lock);
    int available = ready;
    pthread_mutex_unlock(&lock);
    return available;
}
static char native_token[65], selection_key[65], initial_password_path[640];
static char debug_mode_path[640];
static char projection_status_path[640], last_projection_status[256];
static struct { char token[65]; time_t expires; } sessions[8];
static time_t login_window;
static unsigned login_attempts;
static struct { json_int_t id, bytes; char phase[24]; time_t changed; } observed[INSTALL_QUEUE_MAX_JOBS];

static const char *str(json_t *obj, const char *key) {
    const char *s = json_string_value(json_object_get(obj, key));
    return s ? s : "";
}
static json_t *error(const char *message) { return json_pack("{s:s}", "error", message); }
static json_t *parse(const char *text) { return json_loads(text, JSON_REJECT_DUPLICATES | JSON_DECODE_ANY, NULL); }
static int write_private(const char *path, const char *data) {
    char temporary[700];
    snprintf(temporary, sizeof(temporary), "%s.tmp", path);
    int fd = open(temporary, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
    if (fd < 0) return -1;
    size_t size = strlen(data);
    int rc = fchmod(fd, 0600) || write(fd, data, size) != (ssize_t)size || fsync(fd);
    if (close(fd)) rc = -1;
    if (!rc && rename(temporary, path)) rc = -1;
    if (rc) unlink(temporary);
    return rc;
}
static void token(char out[65]) {
    unsigned char bytes[32]; randombytes_buf(bytes, sizeof(bytes));
    sodium_bin2hex(out, 65, bytes, sizeof(bytes)); sodium_memzero(bytes, sizeof(bytes));
}
static json_t *document(const char *key, json_t *fallback, int64_t *revision, int64_t *updated) {
    char *body = store_state_read(&state, key, revision, updated);
    if (!body) return NULL;
    json_t *value = parse(body); free(body);
    if (json_is_null(value)) { json_decref(value); return json_deep_copy(fallback); }
    return value;
}
static int save(const char *key, json_t *value, int64_t expected, int64_t *revision) {
    char *body = json_dumps(value, JSON_COMPACT | JSON_ENCODE_ANY);
    if (!body) return 500;
    int rc = store_state_write(&state, key, expected, body, revision);
    free(body); return rc;
}

static int v2_upgrade_defaults(void);

int store_api_init(const char *directory) {
    pthread_mutex_lock(&lock);
    if (ready) { pthread_mutex_unlock(&lock); return 0; }
    int rc = -1;
    char path[640];
    if (!directory || strlen(directory) > 560 || sodium_init() < 0) goto done;
    if (mkdir(directory, 0700) && access(directory, F_OK)) goto done;
    struct stat directory_info;
    if (lstat(directory, &directory_info) || !S_ISDIR(directory_info.st_mode)) goto done;
    if (chmod(directory, 0700)) goto done;
    snprintf(path, sizeof(path), "%s/admin.sqlite", directory);
    if (store_state_open(&state, path) || chmod(path, 0600)) goto done;
    snprintf(initial_password_path, sizeof(initial_password_path), "%s/initial-admin-password", directory);
    snprintf(projection_status_path, sizeof(projection_status_path), "%s/projection-status.txt", directory);
    snprintf(debug_mode_path, sizeof(debug_mode_path), "%s/debug-mode", directory);
    last_projection_status[0] = 0;
    int64_t revision, updated;
    json_t *stored = document("secret.admin", json_null(), &revision, &updated);
    if (!stored) goto done;
    if (json_is_null(stored)) {
        /* New installations are open by default. Existing hashes are preserved. */
        json_decref(stored); stored = json_string("");
        if (!stored || save("secret.admin", stored, 0, &revision)) { json_decref(stored); goto done; }
    }
    if (!json_is_string(stored)) { json_decref(stored); goto done; }
    password_required = json_string_length(stored) != 0;
    json_decref(stored);
    if (v2_upgrade_defaults()) goto done;
    token(native_token);
    snprintf(path, sizeof(path), "%s/native-token", directory);
    if (write_private(path, native_token)) goto done;
    /* Separate per-run grant for the local picker only. No admin access,
     * catalog credentials or filesystem package IDs in the Store view. */
    token(selection_key);
    snprintf(path, sizeof(path), "%s/selection-key", directory);
    if (write_private(path, selection_key)) goto done;
    memset(sessions, 0, sizeof(sessions)); memset(observed, 0, sizeof(observed)); login_window = 0; login_attempts = 0;
    ready = 1; rc = 0;
done:
    if (rc) { store_state_close(&state); sodium_memzero(native_token, sizeof(native_token)); }
    pthread_mutex_unlock(&lock); return rc;
}

void store_api_close(void) {
    pthread_mutex_lock(&lock);
    store_state_close(&state); ready = 0;
    sodium_memzero(selection_key, sizeof(selection_key));
    sodium_memzero(sessions, sizeof(sessions)); sodium_memzero(native_token, sizeof(native_token));
    pthread_mutex_unlock(&lock);
}

static int credential(const char *authorization, const char *expected) {
    return authorization && !strncmp(authorization, "Bearer ", 7) && strlen(authorization + 7) == 64 &&
        strlen(expected) == 64 && sodium_memcmp(authorization + 7, expected, 64) == 0;
}
static int admin(const char *authorization) {
    if (!password_required) return 1;
    for (size_t i = 0; i < 8; i++) if (sessions[i].expires > time(NULL) && credential(authorization, sessions[i].token)) return 1;
    return 0;
}
static int issue_admin_session(time_t now, json_t **out) {
    size_t slot = 0;
    for (size_t i = 1; i < 8; i++) if (sessions[i].expires < sessions[slot].expires) slot = i;
    token(sessions[slot].token); sessions[slot].expires = now + 8 * 3600;
    *out = json_pack("{s:s,s:I}", "token", sessions[slot].token, "expiresAt", (json_int_t)sessions[slot].expires * 1000);
    return *out ? 200 : 500;
}
static int login(json_t *input, json_t **out) {
    time_t now = time(NULL);
    if (!password_required) return issue_admin_session(now, out);
    if (now - login_window >= 60) { login_window = now; login_attempts = 0; }
    if (++login_attempts > 10) return 429;
    const char *password = str(input, "password");
    if (!*password || strlen(password) > 1024) return 401;
    int64_t revision, updated;
    json_t *stored = document("secret.admin", json_null(), &revision, &updated);
    if (!json_is_string(stored)) { json_decref(stored); return 500; }
    int valid = crypto_pwhash_str_verify(json_string_value(stored), password, strlen(password)) == 0;
    json_decref(stored);
    if (!valid) { *out = error("Incorrect admin password."); return 401; }
    return issue_admin_session(now, out);
}

static int catalog_group(json_t *drives, const char *path_key, const char *title_id, char game_id[25]) {
    const char *source = path_key; size_t longest = 0, n; json_t *drive;
    json_array_foreach(drives, n, drive) {
        const char *path = str(drive, "path"); size_t len = strlen(path);
        while (len && path[len - 1] == '/') len--;
        if (len > longest && !strncmp(path_key, path, len) && (path_key[len] == '/' || !path_key[len])) {
            source = str(drive, "id"); longest = len;
        }
    }
    json_t *key = json_pack("[ss]", source, title_id[0] && strcmp(title_id, "UNKNOWN") ? title_id : path_key);
    char *encoded = key ? json_dumps(key, JSON_COMPACT) : NULL; json_decref(key);
    if (!encoded) return -1;
    int rc = store_identity("title", encoded, game_id); free(encoded);
    return rc;
}

static json_t *catalog(void) {
    json_t *games = json_array();
    char *raw = pkg_scanner_drives_to_json();
    json_t *drives = raw ? parse(raw) : NULL; free(raw);
    if (!games || !json_is_array(drives)) { json_decref(games); json_decref(drives); return NULL; }
    size_t count = pkg_scanner_get_count();
    for (size_t i = 0; i < count; i++) {
        pkg_detail_t pkg;
        if (pkg_scanner_get_at(i, &pkg)) goto fail;
        if (pkg.pkg_type != PKG_TYPE_BASE && pkg.pkg_type != PKG_TYPE_UPDATE && pkg.pkg_type != PKG_TYPE_DLC) continue;
        char package_id[25], game_id[25];
        size_t n;
        if (catalog_group(drives, pkg.path, pkg.title_id, game_id) || store_package_id(pkg.path, package_id)) goto fail;
        json_t *game = NULL, *candidate;
        json_array_foreach(games, n, candidate) if (!strcmp(str(candidate, "id"), game_id)) { game = candidate; break; }
        if (!game) {
            game = json_pack("{s:s,s:s,s:[]}", "id", game_id, "title", pkg.title_name[0] ? pkg.title_name : pkg.filename, "packages");
            if (!game || json_array_append_new(games, game)) goto fail;
        } else if (pkg.pkg_type == PKG_TYPE_BASE) json_object_set_new(game, "title", json_string(pkg.title_name));
        json_t *record = json_pack("{s:s,s:s,s:s,s:s,s:s,s:s,s:s,s:I}", "id", package_id,
            "title", pkg.title_name, "type", pkg.pkg_type_str, "platform", scan_platform(pkg.title_id,pkg.content_id,pkg.path),
            "version", pkg.app_version, "titleId", pkg.title_id, "contentId", pkg.content_id,
            "sizeBytes", (json_int_t)(pkg.total_pkg_size ? pkg.total_pkg_size : pkg.file_size));
        if (!record || json_array_append_new(json_object_get(game, "packages"), record)) goto fail;
    }
    json_decref(drives);
    return json_pack("{s:i,s:o}", "version", 1, "games", games);
fail:
    json_decref(games); json_decref(drives); return NULL;
}

static void apply_overrides(json_t *detected, json_t *overrides) {
    size_t i, j; json_t *game, *saved;
    const char *fields[] = {"title", "description", "genres", "hidden", "cover", "hero"};
    json_array_foreach(json_object_get(detected, "games"), i, game)
        json_array_foreach(json_object_get(overrides, "games"), j, saved)
            if (!strcmp(str(game, "id"), str(saved, "id")))
                for (size_t n = 0; n < sizeof(fields)/sizeof(fields[0]); n++) {
                    json_t *value = json_object_get(saved, fields[n]);
                    if (value) json_object_set(game, fields[n], value);
                }
}

static void display_text(char *out, size_t capacity, const char *input) {
    size_t n = strlen(input);
    if (n >= capacity) {
        n = capacity - 1;
        while (n && ((unsigned char)input[n] & 0xc0) == 0x80) n--;
    }
    memcpy(out, input, n); out[n] = 0;
    for (size_t i = 0; i < n; i++)
        if ((unsigned char)out[i] < 0x20 || out[i] == 0x7f) out[i] = ' ';
}

static void catalog_product_id(const char *package_id, char id[64]) {
    static const unsigned char ns[] = {0xd3,0xba,0x67,0xaa,0x9c,0xdd,0x4f,0x2d,0x87,0xc9,0x52,0xe7,0x83,0x70,0xe9,0xe3};
    crypto_hash_sha256_state hash; unsigned char digest[32]; char hex[17], label[64];
    snprintf(label, sizeof(label), "package-product:%s", package_id);
    crypto_hash_sha256_init(&hash); crypto_hash_sha256_update(&hash, ns, sizeof(ns));
    crypto_hash_sha256_update(&hash, (const unsigned char *)label, strlen(label)); crypto_hash_sha256_final(&hash, digest);
    sodium_bin2hex(hex, sizeof(hex), digest, 8);
    for (size_t n = 0; hex[n]; n++) if (hex[n] >= 'a' && hex[n] <= 'f') hex[n] -= 32;
    snprintf(id, 64, "KF0000-KFCB00000_00-%s", hex);
}

// Poll the queue without rebuilding the catalog or rechecking installed content.
// Return only the latest job for each product in this drive + title group.
static int picker_progress(const char *group, json_t **out) {
    if (strlen(group) != 24 || strspn(group, "0123456789abcdef") != 24) return 400;
    char *raw = install_queue_to_json();
    json_t *queue = raw ? parse(raw) : NULL; free(raw);
    raw = pkg_scanner_drives_to_json();
    json_t *drives = raw ? parse(raw) : NULL; free(raw);
    json_t *items = json_object(), *latest = json_object(), *job;
    int rc = 503;
    if (!json_is_array(json_object_get(queue, "jobs")) || !json_is_array(drives) || !items || !latest) goto done;
    size_t n;
    json_array_foreach(json_object_get(queue, "jobs"), n, job) {
        const char *path = str(job, "path"), *title = str(job, "title_id");
        char gid[25], key[25], product[64];
        if (!*path || !*title) continue;
        if (catalog_group(drives, path, title, gid)) goto done;
        if (strcmp(group, gid)) continue;
        if (store_package_id(path, key)) goto done;
        catalog_product_id(key, product);
        json_t *id = json_object_get(job, "id");
        if (json_integer_value(id) <= json_integer_value(json_object_get(latest, product))) continue;
        if (json_object_set(latest, product, id)) goto done;
        json_t *item = json_pack("{s:s,s:I,s:I,s:b,s:b}",
            "phase", str(job, "state"),
            "bytes", json_integer_value(json_object_get(job, "downloaded_bytes")),
            "total", json_integer_value(json_object_get(job, "total_bytes")),
            "direct", json_is_true(json_object_get(job, "is_direct_storage")),
            "waiting", json_is_true(json_object_get(job, "waiting_for_disc")));
        if (!item || json_object_set_new(items, product, item)) goto done;
    }
    *out = json_pack("{s:O}", "progress", items);
    if (*out) rc = 200;
done:
    json_decref(latest); json_decref(items); json_decref(drives); json_decref(queue);
    return rc;
}

static json_t *editor_products(void) {
    json_t *data = catalog(), *result = json_array(), *icons = json_object();
    if (!data || !result || !icons) { json_decref(data); json_decref(result); json_decref(icons); return NULL; }
    for (size_t n = 0, count = pkg_scanner_get_count(); n < count; n++) {
        pkg_detail_t detail; char id[25];
        if (pkg_scanner_get_at(n, &detail) || store_package_id(detail.path, id)) {
            json_decref(data); json_decref(result); json_decref(icons); return NULL;
        }
        if (detail.has_icon) json_object_set_new(icons, id, json_true());
    }
    int64_t revision, updated;
    json_t *saved = document("catalog", json_null(), &revision, &updated);
    if (!saved) { json_decref(data); json_decref(result); json_decref(icons); return NULL; }
    apply_overrides(data, saved); json_decref(saved);
    size_t i, j; json_t *game, *pkg;
    json_array_foreach(json_object_get(data, "games"), i, game) {
        if (json_is_true(json_object_get(game, "hidden"))) continue;
        char artwork[128] = "/api/art/kfc-placeholder-v1.png", best[25] = ""; int priority = 99;
        json_array_foreach(json_object_get(game, "packages"), j, pkg) {
            int p = !strcmp(str(pkg, "type"), "base") ? 0 : !strcmp(str(pkg, "type"), "update") ? 1 : 2;
            if (json_is_true(json_object_get(icons, str(pkg, "id"))) &&
                (p < priority || (p == priority && strcmp(str(pkg, "id"), best) < 0))) {
                priority = p; snprintf(best, sizeof(best), "%s", str(pkg, "id"));
            }
        }
        if (*best) snprintf(artwork, sizeof(artwork), "/api/art/pkgmgr-%s.png", best);
        json_array_foreach(json_object_get(game, "packages"), j, pkg) {
            char id[64], name[256];
            char title[201], display[201], update[64];
            display_text(title, sizeof(title), str(game, "title"));
            snprintf(update, sizeof(update), "Update%s%s", *str(pkg, "version") ? " v" : "", str(pkg, "version"));
            catalog_product_id(str(pkg, "id"), id);
            snprintf(name, sizeof(name), "%s%s%s", title, !strcmp(str(pkg, "type"), "base") ? "" : " — ",
                !strcmp(str(pkg, "type"), "base") ? "" : !strcmp(str(pkg, "type"), "update") ? update : str(pkg, "title"));
            display_text(display, sizeof(display), name);
            json_t *product = json_pack("{s:s,s:s,s:s,s:[s],s:s,s:s,s:s,s:s,s:s}",
                "id", id, "name", display, "kind", str(pkg, "type"), "platforms", str(pkg, "platform"),
                "coverUrl", artwork, "tileUrl", artwork, "heroUrl", artwork, "campaignUrl", "", "description", str(game, "description"));
            if (product) {
                if (!*str(pkg,"platform")) json_object_set_new(product,"platforms",json_array());
                json_object_set(product, "packageId", json_object_get(pkg, "id"));
                json_object_set(product, "titleGroup", json_object_get(game, "id"));
                json_object_set_new(product, "titleName", json_string(title));
                json_object_set(product, "version", json_object_get(pkg, "version"));
                json_object_set(product, "sizeBytes", json_object_get(pkg, "sizeBytes"));
            }
            if (!product || json_array_append_new(result, product)) { json_decref(data); json_decref(result); json_decref(icons); return NULL; }
        }
    }
    json_decref(data); json_decref(icons); return result;
}

static int has_id(json_t *list, const char *id) {
    size_t i; json_t *item;
    json_array_foreach(list, i, item) {
        const char *value = json_is_string(item) ? json_string_value(item) : str(item, "id");
        if (!strcmp(value, id)) return 1;
    }
    return 0;
}
static json_t *product_by_id(json_t *products, const char *id) {
    if (!id) return NULL;
    size_t i; json_t *item;
    json_array_foreach(products, i, item) if (!strcmp(str(item, "id"), id)) return item;
    return NULL;
}
static int in_pool(json_t *product, const char *pool) {
    const char *kind = str(product, "kind");
    if (!strcmp(pool, "all")) return 1;
    if (!strcmp(pool, "extras")) return !strcmp(kind, "update") || !strcmp(kind, "dlc");
    if (!strcmp(pool, "ps5") || !strcmp(pool, "ps4")) return !strcmp(kind, "base") &&
        has_id(json_object_get(product, "platforms"), !strcmp(pool, "ps5") ? "PS5" : "PS4");
    return !strcmp(kind, pool);
}
static json_t *preview(json_t *layout, json_t *products) {
    json_t *tabs = json_array(), *rules = parse(store_preview_rules);
    size_t ti, si, pi; json_t *tab, *section, *product;
    json_array_foreach(json_object_get(layout, "tabs"), ti, tab) {
        if (!json_is_true(json_object_get(tab, "visible"))) continue;
        json_t *sections = json_array();
        json_t *out_tab = json_pack("{s:s,s:s,s:o}", "id", str(tab, "id"), "label", str(tab, "label"), "sections", sections);
        json_array_append_new(tabs, out_tab);
        json_array_foreach(json_object_get(layout, "sections"), si, section) {
            const char *key = str(section, "key"), *tab_id = str(tab, "id"); size_t len = strlen(tab_id);
            if (!json_is_true(json_object_get(section, "visible")) || strncmp(key, tab_id, len) || key[len] != '/') continue;
            json_t *rule = json_object_get(rules, key), *pinned = json_array(), *automatic = json_array();
            const char *pool = str(section, "pool"); int auto_pool = !strcmp(pool, "auto");
            if (auto_pool) pool = str(rule, "pool");
            json_array_foreach(json_object_get(section, "pinnedProductIds"), pi, product) {
                json_t *found = product_by_id(products, json_string_value(product));
                if (found) json_array_append(pinned, found);
            }
            json_array_foreach(products, pi, product) if (in_pool(product, pool) &&
                !has_id(json_object_get(section, "excludedProductIds"), str(product, "id"))) json_array_append(automatic, product);
            if (auto_pool && !strcmp(pool, "base") && !json_array_size(automatic))
                json_array_foreach(products, pi, product) if (!has_id(json_object_get(section, "excludedProductIds"), str(product, "id"))) json_array_append(automatic, product);
            json_t *combined = json_deep_copy(pinned);
            if (json_is_true(json_object_get(section, "includeNew")) || !json_array_size(pinned))
                json_array_foreach(automatic, pi, product) if (!has_id(combined, str(product, "id"))) json_array_append(combined, product);
            size_t count = json_array_size(combined), offset = auto_pool && !json_array_size(pinned) ? (size_t)json_integer_value(json_object_get(rule, "offset")) : 0;
            json_t *limit_value = json_object_get(section, "limit");
            size_t limit = json_is_integer(limit_value) ? (size_t)json_integer_value(limit_value) : auto_pool ? (size_t)json_integer_value(json_object_get(rule, "limit")) : 0;
            if (!limit || limit > count) limit = count;
            json_t *items = json_array();
            for (size_t n = 0; n < limit; n++) json_array_append(items, json_array_get(combined, (offset + n) % count));
            json_t *featured = product_by_id(products, str(section, "featuredProductId"));
            if (!featured) featured = json_array_get(items, 0);
            json_t *out_section = json_deep_copy(section);
            json_object_set(out_section, "featured", featured ? featured : json_null());
            json_object_set_new(out_section, "pinned", pinned); json_object_set_new(out_section, "items", items);
            json_array_append_new(sections, out_section);
            json_decref(automatic); json_decref(combined);
        }
    }
    json_decref(rules); return tabs;
}

static int validate_layout(json_t *layout) {
    if (!json_is_object(layout) || json_integer_value(json_object_get(layout, "version")) != 1) return 0;
    json_t *defaults = parse(store_default_layout);
    int valid = defaults != NULL, visible = 0;
    const char *collections[] = {"tabs", "sections"};
    for (int c = 0; valid && c < 2; c++) {
        json_t *rows = json_object_get(layout, collections[c]), *expected = json_object_get(defaults, collections[c]);
        if (!json_is_array(rows) || json_array_size(rows) != json_array_size(expected)) { valid = 0; break; }
        size_t i, j; json_t *row, *other;
        json_array_foreach(rows, i, row) {
            const char *key = str(row, c ? "key" : "id"); int matches = 0;
            json_array_foreach(expected, j, other) if (!strcmp(key, str(other, c ? "key" : "id"))) matches++;
            if (matches != 1 || !json_is_boolean(json_object_get(row, "visible"))) valid = 0;
            json_array_foreach(rows, j, other) if (i != j && !strcmp(key, str(other, c ? "key" : "id"))) valid = 0;
            if (!c && json_is_true(json_object_get(row, "visible"))) visible++;
            if (c && (!json_is_array(json_object_get(row, "pinnedProductIds")) ||
                json_array_size(json_object_get(row, "pinnedProductIds")) > 12 ||
                !json_is_array(json_object_get(row, "excludedProductIds")) ||
                json_array_size(json_object_get(row, "excludedProductIds")) > 50 ||
                !json_is_boolean(json_object_get(row, "includeNew")))) valid = 0;
            const char *strings[] = {c ? "title" : "label", "headline", "summary", "featuredProductId", "pool", "artworkMode"};
            for (size_t n = 0; n < (c ? 6u : 1u); n++) {
                json_t *value = json_object_get(row, strings[n]);
                if (!json_is_string(value) || json_string_length(value) > 1120) valid = 0;
            }
            if (c) {
                const char *featured = str(row, "featuredProductId");
                if (*featured && (strlen(featured) != 36 || strncmp(featured, "KF0000-KFCB00000_00-", 20) || strspn(featured + 20, "0123456789ABCDEF") != 16)) valid = 0;
                const char *pool = str(row, "pool"), *art = str(row, "artworkMode");
                if (strcmp(pool, "auto") && strcmp(pool, "all") && strcmp(pool, "base") && strcmp(pool, "ps5") && strcmp(pool, "ps4") && strcmp(pool, "update") && strcmp(pool, "dlc") && strcmp(pool, "extras")) valid = 0;
                if (strcmp(art, "auto") && strcmp(art, "campaign") && strcmp(art, "hero") && strcmp(art, "cover")) valid = 0;
                json_t *limit = json_object_get(row, "limit");
                if (!json_is_null(limit) && (!json_is_integer(limit) || json_integer_value(limit) < 1 || json_integer_value(limit) > 100)) valid = 0;
                const char *lists[] = {"pinnedProductIds", "excludedProductIds"};
                for (size_t l = 0; l < 2; l++) {
                    size_t n, m; json_t *item, *duplicate, *list = json_object_get(row, lists[l]);
                    json_array_foreach(list, n, item) {
                        const char *id = json_string_value(item);
                        if (!id || strlen(id) != 36 || strncmp(id, "KF0000-KFCB00000_00-", 20) || strspn(id + 20, "0123456789ABCDEF") != 16) valid = 0;
                        json_array_foreach(list, m, duplicate) if (m != n && json_equal(item, duplicate)) valid = 0;
                        if (l && id && has_id(json_object_get(row, "pinnedProductIds"), id)) valid = 0;
                    }
                }
                if (!json_is_true(json_object_get(row, "includeNew")) && !json_array_size(json_object_get(row, "pinnedProductIds")) && json_is_true(json_object_get(row, "visible"))) valid = 0;
            }
        }
    }
    json_decref(defaults); return valid && visible;
}

static int revision_input(json_t *input, const char *key, int64_t *out) {
    json_t *value = json_object_get(input, key);
    if (!json_is_integer(value) || json_integer_value(value) < 0) return 0;
    *out = json_integer_value(value); return 1;
}

#include "store_layout_v2.inc"

static int catalog_valid(json_t *value) {
    json_t *games = json_object_get(value, "games");
    if (!json_is_object(value) || !json_is_array(games) || json_array_size(games) > 1000) return 0;
    size_t i, j; json_t *game, *other;
    json_array_foreach(games, i, game) {
        const char *id = str(game, "id");
        if (strlen(id) != 24 || strspn(id, "0123456789abcdef") != 24 ||
            !json_is_string(json_object_get(game, "title")) || !*str(game, "title") || strlen(str(game, "title")) > 800) return 0;
        json_array_foreach(games, j, other) if (i != j && !strcmp(id, str(other, "id"))) return 0;
        json_t *description = json_object_get(game, "description"), *hidden = json_object_get(game, "hidden");
        if ((description && (!json_is_string(description) || json_string_length(description) > 4096)) || (hidden && !json_is_boolean(hidden))) return 0;
        json_t *genres = json_object_get(game, "genres");
        if (genres) {
            if (!json_is_array(genres) || json_array_size(genres) > 32) return 0;
            json_array_foreach(genres, j, other) if (!json_is_string(other) || json_string_length(other) > 160) return 0;
        }
        const char *art[] = {"cover", "hero"};
        for (size_t n = 0; n < 2; n++) {
            json_t *a = json_object_get(game, art[n]);
            if (a && !json_is_null(a) && (!json_is_object(a) || !json_is_string(json_object_get(a, "directory")) || !json_is_string(json_object_get(a, "file")))) return 0;
        }
    }
    return 1;
}

static json_t *transfers(void) {
    char *raw = install_queue_to_json(); json_t *queue = raw ? parse(raw) : NULL; free(raw);
    if (!queue) return NULL;
    json_t *items = json_array(), *job; size_t i;
    json_array_foreach(json_object_get(queue, "jobs"), i, job) {
        json_int_t id = json_integer_value(json_object_get(job, "id"));
        json_int_t bytes = json_integer_value(json_object_get(job, "downloaded_bytes"));
        if (id <= 0) continue;
        size_t slot = (size_t)id % INSTALL_QUEUE_MAX_JOBS;
        const char *phase = str(job, "state");
        if (observed[slot].id != id || observed[slot].bytes != bytes || strcmp(observed[slot].phase, phase)) {
            observed[slot].id = id; observed[slot].bytes = bytes; observed[slot].changed = time(NULL);
            snprintf(observed[slot].phase, sizeof(observed[slot].phase), "%s", phase);
        }
        int stalled = time(NULL) - observed[slot].changed >= 120 &&
            (!strcmp(phase, "installing") || !strcmp(phase, "preparing") || !strcmp(phase, "checking"));
        int can_clear = !strcmp(phase, "completed") || !strcmp(phase, "failed") || !strcmp(phase, "canceled") || !strcmp(phase, "aborted");
        char number[32]; snprintf(number, sizeof(number), "%lld", (long long)id);
        json_t *item = json_pack("{s:s,s:s,s:s,s:s,s:I,s:s,s:f,s:I,s:I,s:b,s:s,s:b,s:b}",
            "id", number, "name", str(job, "title_name"), "platform", scan_platform(str(job,"title_id"),str(job,"content_id"),str(job,"path")),
            "consoleId", "local", "createdAt", json_integer_value(json_object_get(job, "created_at")), "phase", phase,
            "progress", json_number_value(json_object_get(job, "progress")), "bytes", bytes,
            "total", json_integer_value(json_object_get(job, "total_bytes")), "stalled", stalled,
            "error", str(job, "error"), "canCancelStalled", stalled && !json_is_true(json_object_get(job, "is_direct_storage")), "canClear", can_clear);
        json_array_append_new(items, item);
    }
    json_decref(queue); return items;
}

static int dispatch(const char *method, const char *url, const char *authorization, json_t *input, int loopback, json_t **out) {
    int get = !strcmp(method, "GET"), post = !strcmp(method, "POST"), put = !strcmp(method, "PUT");
    if (!strcmp(url, "/api/admin/login")) return post ? login(input, out) : 405;
    if (!strcmp(url, "/api/admin/auth")) {
        if (!get) return 405;
        *out = json_pack("{s:b,s:b}", "passwordRequired", password_required,
            "initialPassword", password_required && !access(initial_password_path, F_OK));
        return 200;
    }
    if (!strcmp(url, "/api/store/session") || !strcmp(url, "/api/store/projection")) {
        if (!loopback || !credential(authorization, native_token)) return 403;
        if (!get) return 405;
        if (!strcmp(url, "/api/store/session")) {
            *out = json_pack("{s:{s:s,s:[ss]}}", "user", "username", "Local console",
                "permissions", "catalog.read", "package.download"); return 200;
        }
        json_t *products = editor_products(), *defaults = parse(store_default_layout);
        int64_t revision, updated;
        json_t *layout = document("layout.v1", defaults, &revision, &updated);
        json_t *source = document("layout.source", json_null(), &revision, &updated);
        if (json_is_string(source) && !strcmp(json_string_value(source), "original")) {
            json_t *preset = original_preset(products);
            json_decref(layout); layout = v2_reconcile(preset, products, NULL);
            json_decref(preset);
        } else if (json_is_string(source) && !strcmp(json_string_value(source), "v2")) {
            json_t *saved = document("layout.v2.active", json_null(), &revision, &updated);
            if (v2_validate(saved, NULL)) {
                json_decref(layout); layout = v2_reconcile(saved, products, NULL);
            }
            json_decref(saved);
        }
        json_decref(source);
        store_projection_stats_t stats;
        *out = store_projection_build(products, layout, &stats);
        char diagnostic[256];
        snprintf(diagnostic, sizeof(diagnostic), "status=%d\nproducts=%zu\noriginal_bytes=%zu\nbytes=%zu\ncompact_pass=%d\nlimit=%u\n",
            *out ? 200 : 409, stats.products, stats.original_bytes, stats.bytes, stats.compact_pass, PKGMGR_STORE_VISUAL_BYTES);
        if (strcmp(diagnostic, last_projection_status) && !write_private(projection_status_path, diagnostic))
            snprintf(last_projection_status, sizeof(last_projection_status), "%s", diagnostic);
        if (!*out) {
            *out = json_pack("{s:s,s:I,s:I}", "error", "Catalog exceeds native projection capacity or contains invalid data",
                "products", (json_int_t)stats.products, "bytes", (json_int_t)stats.bytes);
            json_decref(products); json_decref(defaults); json_decref(layout);
            return 409;
        }
        json_decref(products); json_decref(defaults); json_decref(layout);
        return *out ? 200 : 409;
    }
    if (!strcmp(url, "/api/store/source-snapshot")) {
        if (!admin(authorization) && !(loopback && credential(authorization, native_token))) return 401;
        if (!get) return 405;
        char *raw_packages = pkg_scanner_packages_for_drive_to_json_ex(NULL, NULL), *raw_drives = pkg_scanner_drives_to_json();
        json_t *packages = raw_packages ? parse(raw_packages) : NULL, *drives = raw_drives ? parse(raw_drives) : NULL;
        free(raw_packages); free(raw_drives);
        if (!json_is_array(packages) || !json_is_array(drives)) { json_decref(packages); json_decref(drives); return 503; }
        *out = json_pack("{s:i,s:o,s:o}", "version", 1, "packages", packages, "drives", drives); return 200;
    }
    if (!strcmp(url, "/api/store/selection")) {
        if (!loopback || !credential(authorization, selection_key)) return 403;
        if (!post) return 405;
        if (json_object_get(input, "progress")) {
            if (!json_is_true(json_object_get(input, "progress")) || json_object_get(input, "selected")) return 400;
            return picker_progress(str(input, "group"), out);
        }
        json_t *products = editor_products();
        if (!products) return 503;
        int result = store_queue_selection(products, str(input, "group"), json_object_get(input, "selected"), out);
        json_decref(products);
        return result;
    }
    if (!strncmp(url, "/api/store/queue", 16)) {
        if (!loopback || !credential(authorization, native_token)) return 403;
        if (!strcmp(url, "/api/store/queue") && post) {
            if (json_object_get(input, "packageIds")) return store_queue_submit_group(json_object_get(input, "packageIds"), out);
            return store_queue_submit(str(input, "packageId"), out);
        }
        if (!strncmp(url, "/api/store/queue/package/", 25) && get) return store_queue_package_status(url + 25, out);
        if (!strncmp(url, "/api/store/queue/", 17) && get) return store_queue_status(url + 17, out);
        return 405;
    }
    /* A native-only optional API must not fall through to admin authentication.
     * The resident treats 401/403 as revocation of its entire local session. */
    if (!strncmp(url, "/api/store/", 11)) {
        if (!loopback || !credential(authorization, native_token)) return 403;
        return 501;
    }
    if (!admin(authorization)) return 401;
    int64_t revision = 0, updated = 0, next = 0, expected;
    if (!strcmp(url, "/api/admin/capabilities") && get) {
        *out = json_pack("{s:b,s:b,s:b,s:b}", "nativeBackend", 1, "consoleAccess", 0,
            "nativeStoreActive", 1, "flexiblePublish", 1); return 200;
    }
    if (!strcmp(url, "/api/admin/settings")) {
        if (!get && !strcmp(method, "PUT")) {
            json_t *enabled = json_object_get(input, "debugMode");
            if (!json_is_boolean(enabled) || json_object_size(input) != 1) return 400;
            if (write_private(debug_mode_path, json_is_true(enabled) ? "1" : "0")) return 500;
        } else if (!get) return 405;
        FILE *file = fopen(debug_mode_path, "rb");
        int enabled = file && fgetc(file) == '1';
        if (file) fclose(file);
        *out = json_pack("{s:b}", "debugMode", enabled); return 200;
    }
    if (!strcmp(url, "/api/admin/installs") && get) {
        json_t *items = transfers(); if (!items) return 503;
        *out = json_pack("{s:o}", "items", items); return 200;
    }
    if (!strcmp(url, "/api/admin/installs/clear-history") && post) {
        json_t *requested = json_object_get(input, "ids");
        if (!json_is_array(requested) || json_array_size(requested) > INSTALL_QUEUE_MAX_JOBS) return 400;
        uint64_t ids[INSTALL_QUEUE_MAX_JOBS]; size_t count = json_array_size(requested);
        for (size_t i = 0; i < count; i++) {
            const char *id = json_string_value(json_array_get(requested, i));
            if (!id || !*id || strlen(id) > 18 || strspn(id, "0123456789") != strlen(id)) return 400;
            ids[i] = strtoull(id, NULL, 10);
        }
        size_t removed = install_queue_clear_ids(ids, count);
        *out = json_pack("{s:I,s:I}", "removed", (json_int_t)removed, "skipped", (json_int_t)(count - removed)); return 200;
    }
    if (!strncmp(url, "/api/admin/installs/", 20) && post) {
        const char *tail = url + 20; size_t length = strspn(tail, "0123456789");
        if (!length || length > 18 || strcmp(tail + length, "/cancel-stalled")) return 404;
        char id[24]; memcpy(id, tail, length); id[length] = 0;
        json_t *items = transfers(), *item; size_t n; int allowed = 0;
        if (!items) return 503;
        json_array_foreach(items, n, item) if (!strcmp(str(item, "id"), id)) allowed = json_is_true(json_object_get(item, "canCancelStalled"));
        json_decref(items);
        if (!allowed) return 409;
        int rc = install_queue_cancel(strtoull(id, NULL, 10)); if (rc) return 409;
        *out = json_pack("{s:b}", "success", 1); return 200;
    }
    if (!strcmp(url, "/api/admin/logout") && post) {
        for (size_t i = 0; i < 8; i++) if (credential(authorization, sessions[i].token)) {
            sodium_memzero(sessions[i].token, 65); sessions[i].expires = 0;
        }
        *out = json_pack("{s:b}", "success", 1); return 200;
    }
    if (!strcmp(url, "/api/admin/password")) {
        if (!post) return 405;
        json_t *enabled = json_object_get(input, "enabled");
        int enable = !enabled || json_is_true(enabled);
        if ((enabled && !json_is_boolean(enabled)) ||
            json_object_size(input) != (enable ? (enabled ? 2u : 1u) : 1u)) return 400;
        const char *password = str(input, "password");
        char hash[crypto_pwhash_STRBYTES] = {0};
        if (enable) {
            size_t bytes = strlen(password), characters = 0;
            if (!json_is_string(json_object_get(input, "password")) || bytes > 1024 ||
                bytes != json_string_length(json_object_get(input, "password"))) return 400;
            for (size_t i = 0; i < bytes; i++)
                if (((unsigned char)password[i] & 0xc0) != 0x80) characters++;
            if (characters < 4) {
                *out = error("Use at least 4 characters for an admin password."); return 400;
            }
            if (crypto_pwhash_str(hash, password, bytes, crypto_pwhash_OPSLIMIT_INTERACTIVE,
                                 crypto_pwhash_MEMLIMIT_INTERACTIVE)) return 500;
        }
        json_t *old = document("secret.admin", json_null(), &revision, &updated);
        if (!old) return 500;
        json_decref(old);
        json_t *value = json_string(hash);
        int rc = save("secret.admin", value, revision, &next);
        json_decref(value); sodium_memzero(hash, sizeof(hash));
        if (rc) return rc;
        password_required = enable;
        unlink(initial_password_path); sodium_memzero(sessions, sizeof(sessions));
        login_window = 0; login_attempts = 0;
        if (enable) {
            rc = issue_admin_session(time(NULL), out);
            if (rc != 200) return rc;
        } else *out = json_object();
        json_object_set_new(*out, "success", json_true());
        json_object_set_new(*out, "passwordRequired", json_boolean(enable));
        return 200;
    }
    if (!strcmp(url, "/api/admin/catalog")) {
        if (put) {
            json_t *value = json_object_get(input, "catalog");
            if (!revision_input(input, "revision", &expected) || !catalog_valid(value)) return 400;
            int rc = save("catalog", value, expected, &next);
            if (rc) return rc;
            *out = json_pack("{s:I}", "revision", (json_int_t)next); return 200;
        }
        if (!get) return 405;
        json_t *detected = catalog(); if (!detected) return 503;
        json_t *saved = document("catalog", json_null(), &revision, &updated);
        if (!saved) { json_decref(detected); return 500; }
        json_t *merged = json_deep_copy(detected); apply_overrides(merged, saved); json_decref(saved);
        *out = json_pack("{s:I,s:o,s:o,s:[]}", "revision", (json_int_t)revision, "catalog", merged, "detected", detected, "artworkRoots"); return 200;
    }
    if (!strcmp(url, "/api/admin/scan")) {
        if (post && pkg_scanner_start_scan() < 0) return 503;
        if (!get && !post) return 405;
        pkg_scan_status_t scan; pkg_scanner_get_status(&scan);
        *out = json_pack("{s:s,s:I,s:I,s:i,s:i,s:i}", "status", scan.is_scanning ? "scanning" : "idle",
            "indexed", (json_int_t)pkg_scanner_get_count(), "pending", (json_int_t)(scan.total_files > scan.processed_files ? scan.total_files - scan.processed_files : 0),
            "skipped", 0, "errors", scan.failed_sources, "catalogRevision", 0); return 200;
    }
    if (!strcmp(url, "/api/admin/consoles") && get) {
        /* This daemon installs only on its own console, never another host. */
        *out = json_pack("{s:[]}", "items"); return 200;
    }
    int v2_status = v2_api(method, url, input, out);
    if (v2_status) return v2_status;
    if (!strcmp(url, "/api/admin/native-store/layout/preview") && post) {
        json_t *layout = json_object_get(input, "layout");
        if (!validate_layout(layout)) return 400;
        json_t *products = editor_products(); if (!products) return 503;
        *out = json_pack("{s:o}", "tabs", preview(layout, products)); json_decref(products); return 200;
    }
    const char *key = NULL, *field = NULL;
    if (!strcmp(url, "/api/admin/groups")) { key = "groups"; field = "items"; }
    if (!strcmp(url, "/api/admin/native-store/layout")) { key = "layout.v1"; field = "layout"; }
    if (key) {
        json_t *fallback = !strcmp(key, "groups") ? json_array() : parse(store_default_layout);
        if (put) {
            json_t *value = json_object_get(input, field);
            int valid = !strcmp(key, "groups") ? json_is_array(value) : validate_layout(value);
            json_decref(fallback);
            if (!revision_input(input, "revision", &expected) || !valid) return 400;
            int rc = save(key, value, expected, &next); if (rc) return rc;
            *out = json_pack("{s:I,s:I,s:O}", "revision", (json_int_t)next, "updatedAt", (json_int_t)time(NULL) * 1000, field, value); return 200;
        }
        if (!get) { json_decref(fallback); return 405; }
        json_t *value = document(key, fallback, &revision, &updated);
        if (!value) { json_decref(fallback); return 500; }
        *out = json_pack("{s:I,s:I,s:o}", "revision", (json_int_t)revision, "updatedAt", (json_int_t)updated, field, value);
        if (strcmp(key, "groups")) {
            json_object_set(*out, "defaults", fallback);
            json_t *products = editor_products();
            if (!products) { json_decref(*out); *out = NULL; json_decref(fallback); return 503; }
            json_object_set_new(*out, "products", products);
            int64_t source_revision, source_updated;
            json_t *active_source = document("layout.source", json_null(), &source_revision, &source_updated);
            json_object_set_new(*out, "activeSource", json_is_string(active_source) ? active_source : (json_decref(active_source), json_string("v1")));
            json_object_set_new(*out, "missingProductIds", json_array());
            json_object_set_new(*out, "nativeSupported", json_true());
            json_object_set_new(*out, "v2TransportSupported", json_true());
            json_object_set_new(*out, "nativeCompatibility", json_pack("{s:b,s:s}", "supported", 1, "reason", "Original layout and flexible publication are available"));
        }
        json_decref(fallback); return 200;
    }
    if (!strcmp(url, "/api/admin/native-store/layout/history") && get) {
        char *body = store_state_history(&state, "layout.v1");
        if (!body) return 500;
        json_t *items = parse(body); free(body);
        char *current = store_state_read(&state, "layout.v1", &revision, &updated); free(current);
        *out = json_pack("{s:I,s:o}", "currentRevision", (json_int_t)revision, "items", items); return 200;
    }
    if (!strcmp(url, "/api/admin/native-store/layout/rollback") && post) {
        int64_t source;
        if (!revision_input(input, "nativeRevision", &expected) || !revision_input(input, "sourceRevision", &source)) return 400;
        int rc = store_state_rollback(&state, "layout.v1", expected, source, &next); if (rc) return rc;
        json_t *value = document("layout.v1", json_null(), &revision, &updated);
        *out = json_pack("{s:I,s:I,s:o}", "revision", (json_int_t)revision, "updatedAt", (json_int_t)updated, "layout", value); return 200;
    }
    return 501;
}

int store_api_request(const char *method, const char *url, const char *authorization,
                       const char *body, int loopback, char **response) {
    if (strncmp(url, "/api/admin/", 11) && strncmp(url, "/api/store/", 11)) return 0;
    *response = NULL;
    pthread_mutex_lock(&lock);
    json_t *input = body && *body ? parse(body) : json_object();
    json_t *out = NULL;
    int status = !ready ? 503 : !json_is_object(input) ? 400 : dispatch(method, url, authorization, input, loopback, &out);
    json_decref(input);
    if (!out) out = error(status == 409 ? "State changed or package is not currently installable. Refresh and retry." :
        status == 401 || status == 403 ? "Authentication required" : status == 501 ? "This operation is not available in the native integration yet" :
        status == 429 ? "Too many login attempts. Try again in a minute." : "Request could not be completed");
    *response = json_dumps(out, JSON_COMPACT); json_decref(out);
    pthread_mutex_unlock(&lock);
    return *response ? status : 500;
}
