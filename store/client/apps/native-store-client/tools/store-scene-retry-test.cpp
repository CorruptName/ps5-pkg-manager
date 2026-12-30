#include "../source/shellui/store_scene_retry.hpp"
#include <cassert>
#include <initializer_list>
int main() {
  using homebrew_tab::should_retry_store_scene_sampler;
  for (unsigned reason : {1u, 2u, 3u, 5u, 7u}) {
    assert(should_retry_store_scene_sampler(false, 1, reason, 1000, 4000));
    assert(!should_retry_store_scene_sampler(false, 1, reason, 1000, 3999));
    assert(!should_retry_store_scene_sampler(true, 1, reason, 1000, 4000));
    assert(!should_retry_store_scene_sampler(false, 12, reason, 1000, 4000));
    assert(!should_retry_store_scene_sampler(false, 1, reason, 1000, 999));
  }
  for (unsigned reason : {0u, 4u, 6u, 8u, 9u, 10u, 11u})
    assert(!should_retry_store_scene_sampler(false, 1, reason, 1000, 4000));
}
