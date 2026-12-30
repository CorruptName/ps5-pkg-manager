#ifndef PKGMGR_STORE_API_H
#define PKGMGR_STORE_API_H
int store_api_available(void);
#include <stddef.h>
int store_api_init(const char *directory);
void store_api_close(void);
/* Zero means not handled. Otherwise HTTP status; malloc response owned by caller. */
int store_api_request(const char *method, const char *url, const char *authorization,
                       const char *body, int loopback, char **response);
#endif
