/* Test-only host adaptation. PS5 builds use real POSIX permissions and locks.
 * These Windows tests do not validate PS5 file permissions or fsync semantics. */
#ifndef STORE_WINDOWS_COMPAT_H
#define STORE_WINDOWS_COMPAT_H
#include <windows.h>
#include <io.h>
#include <direct.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>
typedef SRWLOCK pthread_mutex_t;
#define PTHREAD_MUTEX_INITIALIZER SRWLOCK_INIT
static int pthread_mutex_lock(pthread_mutex_t *lock) { AcquireSRWLockExclusive(lock); return 0; }
static int pthread_mutex_unlock(pthread_mutex_t *lock) { ReleaseSRWLockExclusive(lock); return 0; }
typedef intptr_t ssize_t;
#define F_OK 0
#define O_NOFOLLOW 0
#define mkdir(path, mode) _mkdir(path)
#define lstat _stat
#define stat _stat
#define fstat _fstat
#define S_ISDIR(mode) (((mode) & _S_IFMT) == _S_IFDIR)
#define access _access
#define chmod _chmod
#define fchmod(fd, mode) 0
#define fsync _commit
#define close _close
#define write _write
#define unlink _unlink
static int store_test_rename(const char *from, const char *to) {
    return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ? 0 : -1;
}
#define rename store_test_rename
#endif
