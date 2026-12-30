#pragma once
#if (defined(KFC_PKGMGR_QUEUE) && KFC_PKGMGR_QUEUE) || (defined(HBT_PKGMGR_QUEUE) && HBT_PKGMGR_QUEUE)
#define KFC_RUNTIME_DIRECTORY "/user/data/pkgmgr/store/runtime"
#else
#define KFC_RUNTIME_DIRECTORY "/user/data/KfcStoreRuntime"
#endif
