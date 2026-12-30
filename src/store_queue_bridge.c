#include "store_queue_bridge.h"
#include "pkg_scanner.h"
#include "install_queue.h"
#include <sodium.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

int store_identity(const char *role, const char *value, char out[25]) {
    json_t *parts = json_pack("[sss]", "pkgmgr-store-v1", role, value);
    if (!parts) return -1;
    char *text = json_dumps(parts, JSON_COMPACT);
    json_decref(parts);
    if (!text) return -1;
    unsigned char digest[crypto_hash_sha256_BYTES];
    crypto_hash_sha256(digest, (const unsigned char *)text, strlen(text));
    free(text);
    sodium_bin2hex(out, 25, digest, 12);
    return 0;
}

int store_package_id(const char *path, char out[25]) {
    return store_identity("package", path, out);
}

int store_find_package(const char *id, pkg_detail_t *out) {
    if (!id || strlen(id) != 24 || strspn(id, "0123456789abcdef") != 24) return 400;
    int found = 0;
    size_t count = pkg_scanner_get_count();
    for (size_t i = 0; i < count; i++) {
        pkg_detail_t pkg;
        char key[25];
        if (pkg_scanner_get_at(i, &pkg) != 0) return 409;
        if (store_package_id(pkg.path, key) != 0) return 500;
        if (!strcmp(key, id)) {
            if (found) return 409;
            *out = pkg;
            found = 1;
        }
    }
    if (!found) return 404;
    /* Revalidate after the scan; a rescan may replace the backing array. */
    pkg_detail_t current;
    if (pkg_scanner_find_by_path(out->path, &current) != 0 ||
        strcmp(current.content_id, out->content_id) || current.file_size != out->file_size ||
        current.mtime != out->mtime) return 409;
    *out = current;
    return 200;
}

static const char *text(json_t *object, const char *key) {
    const char *value = json_string_value(json_object_get(object, key));
    return value ? value : "";
}

static json_t *queue_snapshot(void) {
    char *body = install_queue_to_json();
    if (!body) return NULL;
    json_t *root = json_loads(body, JSON_REJECT_DUPLICATES, NULL);
    free(body);
    return root;
}

static int queued_base(const char *title_id) {
    json_t *snapshot = queue_snapshot(), *job; size_t index; int found = 0;
    json_array_foreach(json_object_get(snapshot, "jobs"), index, job) {
        const char *phase = text(job, "state");
        if (!strcmp(text(job, "title_id"), title_id) && !strcmp(text(job, "kind"), "base") &&
            (!strcmp(phase, "queued") || !strcmp(phase, "checking") || !strcmp(phase, "preparing") ||
             !strcmp(phase, "installing") || !strcmp(phase, "submitted") || !strcmp(phase, "completed"))) found = 1;
    }
    json_decref(snapshot); return found;
}

static int missing_base_reason(const pkg_install_eligibility_t *eligibility) {
    return eligibility->disabled_reason &&
        (!strcmp(eligibility->disabled_reason, "Base package is not installed") ||
         !strcmp(eligibility->disabled_reason, "Base package installation was aborted. Reinstall base package first."));
}

static json_t *status_response(json_t *job) {
    char id[32];
    snprintf(id, sizeof(id), "%lld", (long long)json_integer_value(json_object_get(job, "id")));
    const char *phase = text(job, "state");
    int accepted = json_is_true(json_object_get(job, "native_accepted"));
    int retryable = !strcmp(phase, "failed") || !strcmp(phase, "canceled") || !strcmp(phase, "aborted");
    json_t *result = json_pack("{s:s,s:s,s:b,s:b,s:s,s:I,s:I}", "jobId", id, "phase", phase,
        "nativeAccepted", accepted, "retryable", retryable, "error", text(job, "error"),
        "bytes", json_integer_value(json_object_get(job, "downloaded_bytes")),
        "total", json_integer_value(json_object_get(job, "total_bytes")));
    if (result) json_object_set(result, "nativeResult", json_object_get(job, "native_result"));
    char package_id[25];
    if (result && !store_package_id(text(job, "path"), package_id))
        json_object_set_new(result, "packageId", json_string(package_id));
    return result;
}

int store_queue_package_status(const char *id, json_t **response) {
    if (!id || strlen(id) != 24 || strspn(id, "0123456789abcdef") != 24) return 400;
    json_t *snapshot = queue_snapshot();
    if (!snapshot) return 503;
    size_t index; json_t *job, *latest = NULL;
    json_array_foreach(json_object_get(snapshot, "jobs"), index, job) {
        char key[25];
        if (!store_package_id(text(job, "path"), key) && !strcmp(key, id) &&
            (!latest || json_integer_value(json_object_get(job, "id")) > json_integer_value(json_object_get(latest, "id")))) latest = job;
    }
    if (latest) *response = status_response(latest);
    json_decref(snapshot);
    return *response ? 200 : 404;
}

int store_queue_status(const char *id, json_t **response) {
    if (!id || !*id || strlen(id) > 20 || strspn(id, "0123456789") != strlen(id)) return 400;
    json_t *snapshot = queue_snapshot();
    if (!snapshot) return 503;
    size_t index; json_t *job;
    json_array_foreach(json_object_get(snapshot, "jobs"), index, job) {
        char candidate[32];
        snprintf(candidate, sizeof(candidate), "%lld", (long long)json_integer_value(json_object_get(job, "id")));
        if (!strcmp(candidate, id)) {
            *response = status_response(job);
            json_decref(snapshot);
            return *response ? 200 : 500;
        }
    }
    json_decref(snapshot);
    return 404;
}

int store_queue_submit(const char *id, json_t **response) {
    pkg_detail_t pkg;
    int rc = store_find_package(id, &pkg);
    if (rc != 200) return rc;
    json_t *snapshot = queue_snapshot();
    if (!snapshot) return 503;
    size_t index; json_t *job;
    json_array_foreach(json_object_get(snapshot, "jobs"), index, job) {
        const char *phase = text(job, "state");
        if (!strcmp(text(job, "path"), pkg.path) && strcmp(phase, "failed") &&
            strcmp(phase, "canceled") && strcmp(phase, "aborted") && strcmp(phase, "completed")) {
            *response = status_response(job);
            json_decref(snapshot);
            return *response ? 200 : 500;
        }
    }
    json_decref(snapshot);
    pkg_install_eligibility_t eligibility;
    pkg_scanner_check_install_eligibility(&pkg, &eligibility);
    if (!eligibility.can_install && !(pkg.pkg_type != PKG_TYPE_BASE && missing_base_reason(&eligibility) && queued_base(pkg.title_id))) {
        *response = json_pack("{s:s,s:b}", "error",
            eligibility.disabled_reason ? eligibility.disabled_reason : "Package cannot currently be installed", "retryable", 1);
        return 409;
    }
    install_queue_request_t request = {0};
    snprintf(request.path, sizeof(request.path), "%s", pkg.path);
    snprintf(request.title_id, sizeof(request.title_id), "%s", pkg.title_id);
    snprintf(request.title_name, sizeof(request.title_name), "%s", pkg.title_name);
    snprintf(request.content_id, sizeof(request.content_id), "%s", pkg.content_id);
    snprintf(request.kind, sizeof(request.kind), "%s", pkg.pkg_type_str);
    snprintf(request.version, sizeof(request.version), "%s", pkg.app_version);
    request.total_bytes = pkg.total_pkg_size ? pkg.total_pkg_size : pkg.file_size;
    uint64_t job_id = 0;
    rc = install_queue_add_store(&request, &job_id);
    if (rc) return rc == -3 ? 409 : 503;
    char job_text[32];
    snprintf(job_text, sizeof(job_text), "%llu", (unsigned long long)job_id);
    /* Admission is not AppInstUtil acceptance. Poll the queue for acceptance. */
    *response = json_pack("{s:s,s:s,s:b,s:b,s:s,s:I,s:I}", "jobId", job_text,
        "phase", "queued", "nativeAccepted", 0, "retryable", 0, "error", "",
        "bytes", (json_int_t)0, "total", (json_int_t)request.total_bytes);
    if (*response) json_object_set_new(*response, "packageId", json_string(id));
    return *response ? 202 : 500;
}

int store_queue_submit_group(json_t *ids, json_t **response) {
    size_t count = json_array_size(ids);
    if (!json_is_array(ids) || count < 1 || count > 64) return 400;
    pkg_detail_t *packages = calloc(count, sizeof(*packages));
    install_queue_request_t *requests = calloc(count, sizeof(*requests));
    uint64_t job_ids[64]; size_t order[64];
    int result = 500; size_t bases = 0, updates = 0, selected = 0;
    if (!packages || !requests) goto done;
    for (size_t i = 0; i < count; i++) {
        result = store_find_package(json_string_value(json_array_get(ids, i)), &packages[i]);
        if (result != 200) goto done;
        for (size_t j = 0; j < i; j++) if (!strcmp(packages[i].path, packages[j].path)) { result = 400; goto done; }
        if (!packages[i].title_id[0] || !strcmp(packages[i].title_id, "UNKNOWN") ||
            (i && strcmp(packages[0].title_id, packages[i].title_id))) { result = 400; goto done; }
        if (packages[i].pkg_type == PKG_TYPE_BASE) bases++;
        else if (packages[i].pkg_type == PKG_TYPE_UPDATE) updates++;
        else if (packages[i].pkg_type != PKG_TYPE_DLC) { result = 400; goto done; }
    }
    if (bases > 1 || updates > 1) { result = 400; goto done; }
    /* Base first, then update, then DLC. Original IDs and paths stay distinct. */
    for (int kind = PKG_TYPE_BASE; kind <= PKG_TYPE_DLC; kind++)
        for (size_t i = 0; i < count; i++) if ((int)packages[i].pkg_type == kind) order[selected++] = i;
    for (size_t n = 0; n < count; n++) {
        pkg_detail_t *pkg = &packages[order[n]];
        pkg_install_eligibility_t eligibility;
        pkg_scanner_check_install_eligibility(pkg, &eligibility);
        if (eligibility.package_installed) {
            *response = json_pack("{s:s,s:b}", "error", "Already installed. Refresh the selection.", "retryable", 1);
            result = 409; goto done;
        }
        int missing_base = missing_base_reason(&eligibility);
        if (!eligibility.can_install && !((bases == 1 || queued_base(pkg->title_id)) && pkg->pkg_type != PKG_TYPE_BASE && missing_base)) {
            *response = json_pack("{s:s,s:b}", "error", eligibility.disabled_reason ? eligibility.disabled_reason : "Package cannot currently be installed", "retryable", 1);
            result = 409; goto done;
        }
        install_queue_request_t *request = &requests[n];
        snprintf(request->path, sizeof(request->path), "%s", pkg->path);
        snprintf(request->title_id, sizeof(request->title_id), "%s", pkg->title_id);
        snprintf(request->title_name, sizeof(request->title_name), "%s", pkg->title_name);
        snprintf(request->content_id, sizeof(request->content_id), "%s", pkg->content_id);
        snprintf(request->kind, sizeof(request->kind), "%s", pkg->pkg_type_str);
        snprintf(request->version, sizeof(request->version), "%s", pkg->app_version);
        request->total_bytes = pkg->total_pkg_size ? pkg->total_pkg_size : pkg->file_size;
    }
    result = install_queue_add_store_group(requests, count, job_ids);
    if (result) { result = result == -3 ? 409 : 503; goto done; }
    json_t *jobs = json_array();
    for (size_t n = 0; n < count; n++) {
        char id[32]; snprintf(id, sizeof(id), "%llu", (unsigned long long)job_ids[n]);
        json_array_append_new(jobs, json_pack("{s:s,s:O}", "jobId", id, "packageId", json_array_get(ids, order[n])));
    }
    *response = json_pack("{s:o,s:b}", "jobs", jobs, "nativeAccepted", 0);
    result = *response ? 202 : 500;
done:
    free(packages); free(requests); return result;
}

// A detail view can address only visible Store products in one exact title
// group. Resolve again on every submit so a rescan or another installation
// between rendering and pressing Install cannot change the requested batch.
int store_queue_selection(json_t *products, const char *group, json_t *selected, json_t **response) {
    if (!group || strlen(group) != 24 || strspn(group, "0123456789abcdef") != 24 ||
        (selected && (!json_is_array(selected) || !json_array_size(selected) || json_array_size(selected) > 64))) return 400;
    json_t *snapshot = queue_snapshot(), *states = json_object(), *ids = json_array();
    int result = 503, base_ready = 0;
    if (!snapshot || !states || !ids) goto done;
    size_t n, j;
    json_t *entry, *job;
    json_array_foreach(products, n, entry) {
        if (strcmp(group, text(entry, "titleGroup"))) continue;
        const char *product = text(entry, "id"), *key = text(entry, "packageId");
        pkg_detail_t pkg;
        result = store_find_package(key, &pkg);
        if (result != 200) goto done;
        if (!pkg.title_id[0] || !strcmp(pkg.title_id, "UNKNOWN") ||
            json_object_get(states, product)) { result = 409; goto done; }
        pkg_install_eligibility_t eligibility = {0};
        pkg_scanner_check_install_eligibility(&pkg, &eligibility);
        if (eligibility.is_installed) base_ready = 1;
        int queued = 0;
        json_array_foreach(json_object_get(snapshot, "jobs"), j, job) {
            const char *phase = text(job, "state");
            if (strcmp(phase,"queued") && strcmp(phase,"checking") && strcmp(phase,"preparing") &&
                strcmp(phase,"installing") && strcmp(phase,"submitted") &&
                strcmp(phase,"canceling") && strcmp(phase,"blocked")) continue;
            if (strcmp(phase,"blocked") && strcmp(phase,"canceling") &&
                !strcmp(text(job,"title_id"),pkg.title_id) && !strcmp(text(job,"kind"),"base")) base_ready = 1;
            if (!strcmp(text(job,"path"),pkg.path)) {
                if (strcmp(phase,"submitted")) queued = 2;
                else if (!queued) queued = 1;
            }
        }
        const char *state = queued == 2 ? "queued" : eligibility.package_installed ? "installed" : queued ? "queued" :
            eligibility.can_install || missing_base_reason(&eligibility) ? "available" : "unavailable";
        if (json_object_set_new(states, product, json_string(state))) { result = 500; goto done; }
        json_t *id;
        json_array_foreach(selected, j, id) {
            if (!json_is_string(id) || strcmp(json_string_value(id), product)) continue;
            if (strcmp(state, "available")) {
                *response = json_pack("{s:s}", "error", "Selection changed. Check installed and queued items.");
                result = 409; goto done;
            }
            if (json_array_append_new(ids, json_string(key))) { result = 500; goto done; }
        }
    }
    if (!json_object_size(states)) { result = 404; goto done; }
    if (!selected) {
        *response = json_pack("{s:O,s:b}", "items", states, "baseReady", base_ready);
        result = *response ? 200 : 500;
    } else if (json_array_size(ids) != json_array_size(selected)) result = 400;
    else {
        json_t *reply = NULL;
        result = store_queue_submit_group(ids, &reply);
        if (result == 202) {
            *response = json_pack("{s:i}", "queued", (int)json_array_size(ids));
            json_decref(reply);
            if (!*response) result = 500;
        } else *response = reply;
    }
done:
    json_decref(snapshot); json_decref(states); json_decref(ids);
    return result;
}
