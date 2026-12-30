/* Test-only directory enumeration for the native cache regression. */
#ifndef PKGMGR_TEST_DIRENT_H
#define PKGMGR_TEST_DIRENT_H
#include <windows.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
struct dirent { char d_name[MAX_PATH]; };
typedef struct { HANDLE handle; WIN32_FIND_DATAA data; int first; struct dirent entry; } DIR;
static DIR *opendir(const char *path) {
    char pattern[2048];
    if (snprintf(pattern, sizeof(pattern), "%s/*", path) >= sizeof(pattern)) return NULL;
    DIR *dir = (DIR *)calloc(1, sizeof(*dir));
    if (!dir) return NULL;
    dir->handle = FindFirstFileA(pattern, &dir->data); dir->first = 1;
    if (dir->handle == INVALID_HANDLE_VALUE) { free(dir); return NULL; }
    return dir;
}
static struct dirent *readdir(DIR *dir) {
    if (!dir->first && !FindNextFileA(dir->handle, &dir->data)) return NULL;
    dir->first = 0;
    snprintf(dir->entry.d_name, sizeof(dir->entry.d_name), "%s", dir->data.cFileName);
    return &dir->entry;
}
static int closedir(DIR *dir) { FindClose(dir->handle); free(dir); return 0; }
#endif
