#include "store_state.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    assert(argc == 2); /* Caller supplies a fresh temporary database path. */
    store_state_t first, second;
    assert(store_state_open(&first, argv[1]) == 0);
    int64_t revision, updated;
    char *value = store_state_read(&first, "layout.v1", &revision, &updated);
    assert(value && !strcmp(value, "null") && revision == 0); free(value);
    assert(store_state_write(&first, "layout.v1", 0, "{\"name\":\"first\"}", &revision) == 0 && revision == 1);
    store_state_close(&first);
    assert(store_state_open(&first, argv[1]) == 0);
    value = store_state_read(&first, "layout.v1", &revision, &updated);
    assert(value && strstr(value, "first") && revision == 1 && updated > 0); free(value);
    assert(store_state_open(&second, argv[1]) == 0);
    assert(store_state_write(&first, "layout.v1", 1, "{\"name\":\"second\"}", &revision) == 0);
    assert(store_state_write(&second, "layout.v1", 1, "{\"name\":\"lost\"}", &revision) == 409);
    value = store_state_read(&second, "layout.v1", &revision, &updated);
    assert(value && strstr(value, "second") && revision == 2); free(value);
    assert(store_state_rollback(&first, "layout.v1", 2, 1, &revision) == 0 && revision == 3);
    value = store_state_read(&second, "layout.v1", &revision, &updated);
    assert(value && strstr(value, "first") && revision == 3); free(value);
    assert(store_state_rollback(&first, "layout.v1", 3, 999, &revision) == 404);
    assert(store_state_rollback(&first, "layout.v1", 2, 1, &revision) == 409);
    assert(store_state_write(&first, "secret.admin", 0, "\"hash\"", &revision) == 0);
    value = store_state_history(&first, "secret.admin"); assert(value && !strcmp(value, "[]")); free(value);
    assert(store_state_write(&first, "layout.v1", -1, "{}", &revision) == 400);
    for (int i = 3; i < 70; i++) assert(store_state_write(&first, "layout.v1", i, "{}", &revision) == 0);
    assert(store_state_rollback(&first, "layout.v1", 70, 1, &revision) == 404);
    value = store_state_history(&first, "layout.v1"); assert(value && strstr(value, "\"revision\":70")); free(value);
    store_state_close(&second); store_state_close(&first);
    puts("Store persistence: restart, CAS, rollback, credential isolation, and history bounds passed");
    return 0;
}
