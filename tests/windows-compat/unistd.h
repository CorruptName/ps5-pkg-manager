#ifndef PKGMGR_TEST_UNISTD_H
#define PKGMGR_TEST_UNISTD_H
#include "../store_windows_compat.h"
static int usleep(unsigned microseconds) { Sleep((microseconds + 999) / 1000); return 0; }
#endif
