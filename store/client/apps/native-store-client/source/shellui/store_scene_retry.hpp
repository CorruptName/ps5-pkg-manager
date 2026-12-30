#pragma once
#include <cstdint>
namespace homebrew_tab {
// Retry initialization availability failures only; never retry occupied/unknown
// code or change the exact foreground/freshness checks.
inline bool should_retry_store_scene_sampler(bool armed, unsigned attempts,
    unsigned failure, uint64_t last_ms, uint64_t now_ms) {
  const bool transient = failure == 1 || failure == 2 || failure == 3 ||
      failure == 5 || failure == 7;
  return !armed && attempts > 0 && attempts < 12 && transient &&
      now_ms >= last_ms && now_ms - last_ms >= 3000;
}
}
