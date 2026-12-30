#ifndef PKGMGR_TEST_PTHREAD_H
#define PKGMGR_TEST_PTHREAD_H
#include "../store_windows_compat.h"
#include <stdlib.h>
typedef HANDLE pthread_t;
typedef struct { void *(*routine)(void *); void *argument; } store_test_thread_t;
static DWORD WINAPI store_test_thread_main(void *argument) {
    store_test_thread_t copy = *(store_test_thread_t *)argument;
    free(argument); copy.routine(copy.argument); return 0;
}
static int pthread_create(pthread_t *thread, const void *attr, void *(*routine)(void *), void *argument) {
    (void)attr;
    store_test_thread_t *start = (store_test_thread_t *)malloc(sizeof(*start));
    if (!start) return 1;
    start->routine = routine; start->argument = argument;
    *thread = CreateThread(NULL, 0, store_test_thread_main, start, 0, NULL);
    if (!*thread) { free(start); return 1; } return 0;
}
static int pthread_join(pthread_t thread, void **result) {
    if (WaitForSingleObject(thread, INFINITE) != WAIT_OBJECT_0) return 1;
    if (result) *result = NULL;
    CloseHandle(thread); return 0;
}
#endif
