#ifndef PKGMGR_STORE_STATE_H
#define PKGMGR_STORE_STATE_H
#include <stdint.h>
#include "sqlite3.h"
typedef struct { sqlite3 *db; } store_state_t;
/* Return 0 on success, 409 for a stale revision, 404 for missing history. */
int store_state_open(store_state_t *state, const char *path);
void store_state_close(store_state_t *state);
char *store_state_read(store_state_t *state, const char *key, int64_t *revision, int64_t *updated);
int store_state_write(store_state_t *state, const char *key, int64_t expected,
                      const char *json, int64_t *revision);
int store_state_rollback(store_state_t *state, const char *key, int64_t expected,
                         int64_t source, int64_t *revision);
char *store_state_history(store_state_t *state, const char *key);
#endif
