#pragma once
#include <stdio.h>
// Shared with PKG Manager's authenticated admin settings. Missing means quiet.
inline bool store_debug_notifications_enabled() {
  FILE *file = fopen("/data/pkgmgr/store/debug-mode", "rb");
  const bool enabled = file && fgetc(file) == '1';
  if (file) fclose(file);
  return enabled;
}
