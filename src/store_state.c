#include "store_state.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdio.h>

int store_state_open(store_state_t *state, const char *path) {
    memset(state, 0, sizeof(*state));
    if (sqlite3_open_v2(path, &state->db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOFOLLOW |
        SQLITE_OPEN_FULLMUTEX, NULL) != SQLITE_OK) goto fail;
    sqlite3_busy_timeout(state->db, 5000);
    sqlite3_stmt *query = NULL;
    int version = -1;
    if (sqlite3_prepare_v2(state->db, "PRAGMA user_version", -1, &query, NULL) == SQLITE_OK &&
        sqlite3_step(query) == SQLITE_ROW) version = sqlite3_column_int(query, 0);
    sqlite3_finalize(query);
    if (version < 0 || version > 1) goto fail;
    if (sqlite3_exec(state->db,
        "PRAGMA journal_mode=DELETE; PRAGMA synchronous=FULL;"
        "BEGIN IMMEDIATE;"
        "CREATE TABLE IF NOT EXISTS documents (name TEXT PRIMARY KEY, revision INTEGER NOT NULL, payload TEXT NOT NULL, updated INTEGER NOT NULL);"
        "CREATE TABLE IF NOT EXISTS history (name TEXT NOT NULL, revision INTEGER NOT NULL, payload TEXT NOT NULL, updated INTEGER NOT NULL, PRIMARY KEY(name,revision));"
        "PRAGMA user_version=1; COMMIT;", NULL, NULL, NULL) != SQLITE_OK) goto fail;
    return 0;
fail:
    store_state_close(state);
    return 500;
}

void store_state_close(store_state_t *state) {
    if (state->db) sqlite3_close(state->db);
    state->db = NULL;
}

char *store_state_read(store_state_t *state, const char *key, int64_t *revision, int64_t *updated) {
    *revision = 0; *updated = 0;
    sqlite3_stmt *query = NULL;
    char *result = NULL;
    if (sqlite3_prepare_v2(state->db, "SELECT revision,payload,updated FROM documents WHERE name=?", -1, &query, NULL) != SQLITE_OK)
        return NULL;
    sqlite3_bind_text(query, 1, key, -1, SQLITE_TRANSIENT);
    int rc = sqlite3_step(query);
    if (rc == SQLITE_ROW) {
        *revision = sqlite3_column_int64(query, 0);
        *updated = sqlite3_column_int64(query, 2);
        const char *text = (const char *)sqlite3_column_text(query, 1);
        if (text) result = strdup(text);
    } else if (rc == SQLITE_DONE) result = strdup("null");
    sqlite3_finalize(query);
    return result;
}

int store_state_write(store_state_t *state, const char *key, int64_t expected,
                      const char *json, int64_t *revision) {
    if (expected < 0 || expected == INT64_MAX || !json || strlen(json) > 512 * 1024) return 400;
    if (sqlite3_exec(state->db, "BEGIN IMMEDIATE", NULL, NULL, NULL) != SQLITE_OK) return 500;
    int result = 500;
    int64_t current, updated;
    char *old = store_state_read(state, key, &current, &updated);
    if (!old) goto done;
    free(old);
    if (current != expected) { result = 409; goto done; }
    sqlite3_stmt *write = NULL;
    int64_t stamp = (int64_t)time(NULL) * 1000;
    const char *sql = "INSERT INTO documents(name,revision,payload,updated) VALUES(?,?,?,?) "
        "ON CONFLICT(name) DO UPDATE SET revision=excluded.revision,payload=excluded.payload,updated=excluded.updated";
    if (sqlite3_prepare_v2(state->db, sql, -1, &write, NULL) != SQLITE_OK) goto done;
    sqlite3_bind_text(write, 1, key, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(write, 2, expected + 1);
    sqlite3_bind_text(write, 3, json, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(write, 4, stamp);
    int rc = sqlite3_step(write);
    sqlite3_finalize(write);
    if (rc != SQLITE_DONE) goto done;
    if (sqlite3_prepare_v2(state->db,
        "INSERT INTO history SELECT name,revision,payload,updated FROM documents WHERE name=?", -1, &write, NULL) != SQLITE_OK) goto done;
    sqlite3_bind_text(write, 1, key, -1, SQLITE_TRANSIENT);
    rc = sqlite3_step(write);
    sqlite3_finalize(write);
    if (rc != SQLITE_DONE) goto done;
    /* Select the renderer in the same transaction as publication/rollback. */
    if (!strcmp(key, "layout.v1") || !strcmp(key, "layout.v2.active")) {
        const char *selection = !strcmp(key, "layout.v1") ? "\"v1\"" : "\"v2\"";
        if (sqlite3_prepare_v2(state->db,
            "INSERT INTO documents VALUES('layout.source',1,?,?) ON CONFLICT(name) DO UPDATE SET revision=revision+1,payload=excluded.payload,updated=excluded.updated",
            -1, &write, NULL) != SQLITE_OK) goto done;
        sqlite3_bind_text(write, 1, selection, -1, SQLITE_STATIC);
        sqlite3_bind_int64(write, 2, stamp);
        rc = sqlite3_step(write); sqlite3_finalize(write);
        if (rc != SQLITE_DONE) goto done;
    }
    /* Credentials never enter revision history. Layout history is bounded. */
    if (sqlite3_prepare_v2(state->db, "DELETE FROM history WHERE name=? AND (name LIKE 'secret.%' OR revision<=?)", -1, &write, NULL) != SQLITE_OK) goto done;
    sqlite3_bind_text(write, 1, key, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(write, 2, expected + 1 - 64);
    rc = sqlite3_step(write);
    sqlite3_finalize(write);
    if (rc != SQLITE_DONE) goto done;
    if (sqlite3_exec(state->db, "COMMIT", NULL, NULL, NULL) != SQLITE_OK) goto done;
    *revision = expected + 1;
    return 0;
done:
    sqlite3_exec(state->db, "ROLLBACK", NULL, NULL, NULL);
    return result;
}

int store_state_rollback(store_state_t *state, const char *key, int64_t expected,
                         int64_t source, int64_t *revision) {
    sqlite3_stmt *query = NULL;
    if (sqlite3_prepare_v2(state->db, "SELECT payload FROM history WHERE name=? AND revision=?", -1, &query, NULL) != SQLITE_OK) return 500;
    sqlite3_bind_text(query, 1, key, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(query, 2, source);
    int rc = sqlite3_step(query);
    char *payload = rc == SQLITE_ROW ? strdup((const char *)sqlite3_column_text(query, 0)) : NULL;
    sqlite3_finalize(query);
    if (!payload) return rc == SQLITE_DONE ? 404 : 500;
    int result = store_state_write(state, key, expected, payload, revision);
    free(payload);
    return result;
}

char *store_state_history(store_state_t *state, const char *key) {
    sqlite3_stmt *query = NULL;
    if (sqlite3_prepare_v2(state->db, "SELECT revision,updated FROM history WHERE name=? ORDER BY revision DESC LIMIT 64", -1, &query, NULL) != SQLITE_OK) return NULL;
    sqlite3_bind_text(query, 1, key, -1, SQLITE_TRANSIENT);
    char *out = malloc(8192);
    if (!out) { sqlite3_finalize(query); return NULL; }
    size_t used = 1; out[0] = '[';
    int rc;
    while ((rc = sqlite3_step(query)) == SQLITE_ROW) {
        used += snprintf(out + used, 8192 - used, "%s{\"revision\":%lld,\"updatedAt\":%lld}",
            used > 1 ? "," : "", (long long)sqlite3_column_int64(query, 0), (long long)sqlite3_column_int64(query, 1));
    }
    sqlite3_finalize(query);
    if (rc != SQLITE_DONE) { free(out); return NULL; }
    strcpy(out + used, "]");
    return out;
}
