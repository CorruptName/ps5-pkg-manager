#!/bin/sh
# Host-only tests. Platform scanner/installer calls are mocked by the test suites.
set -eu
cd "$(dirname "$0")/.."
CC=${CC:-cc}
CXX=${CXX:-c++}
mkdir -p build
run_dir=$(mktemp -d "$(pwd)/build/store-native-tests.XXXXXX")
echo "Test artifacts: $run_dir"
$CC -fno-builtin tests/test_install_helper_boot.c -o "$run_dir/helper-boot"
"$run_dir/helper-boot"
$CC -Iinclude tests/test_install_native_status.c src/install_native_status.c -o "$run_dir/native-status"
"$run_dir/native-status"
$CC -Iinclude tests/test_cached_artwork.c src/pkg_cache.c -lpthread -o "$run_dir/cached-artwork"
"$run_dir/cached-artwork" "$run_dir/artwork"
mkdir "$run_dir/original-art"
$CC -Iinclude -Isrc tests/test_store_art.c src/store_art.c src/icon_blurhash.c src/miniz.c -lpthread -lm -o "$run_dir/store-art"
"$run_dir/store-art" "$run_dir/original-art"
"$run_dir/store-art" "$run_dir/original-art" reopen
node tools/gen_store_defaults.cjs include/assets_store_defaults.h
$CC -Iinclude -DSQLITE_OMIT_LOAD_EXTENSION -c src/sqlite3.c -o "$run_dir/sqlite.o"
$CC -Iinclude tests/test_store_state.c src/store_state.c "$run_dir/sqlite.o" -lpthread -ldl -lm -o "$run_dir/state"
"$run_dir/state" "$run_dir/state.sqlite"
$CC -Iinclude $(pkg-config --cflags jansson libsodium) tests/test_store_api.c src/store_api.c src/store_state.c src/store_queue_bridge.c src/store_projection.c "$run_dir/sqlite.o" $(pkg-config --libs jansson libsodium) -lpthread -ldl -lm -o "$run_dir/api"
STORE_ORIGINAL_PROJECTION="$run_dir/projection-original.json" STORE_V2_PROJECTION="$run_dir/projection-v2.json" STORE_LARGE_PROJECTION="$run_dir/projection.json" "$run_dir/api" "$run_dir/api-data"
$CC -c store/client/apps/kfc-shop/native/self-updater/self_update_sha256.c -o "$run_dir/sha256.o"
$CXX -std=c++20 -DKFC_PKGMGR_QUEUE=1 -DHBT_PKGMGR_QUEUE=1 -Istore/client/apps/kfc-store-broker/include $(pkg-config --cflags jansson) tests/test_store_resident_catalog.cpp tests/store_http_stubs.cpp store/client/apps/kfc-store-broker/src/ps5_backend.cpp store/client/apps/kfc-store-broker/resident-helper/store_queue_snapshot.cpp store/client/apps/kfc-store-broker/resident-helper/store_saved_snapshot.cpp store/client/apps/native-store-client/source/shellui/store_visual_probe.cpp "$run_dir/sha256.o" $(pkg-config --libs jansson) -o "$run_dir/resident-catalog"
"$run_dir/resident-catalog" "$run_dir/projection.json"
$CC -Iinclude tests/test_install_queue.c src/install_queue.c "$run_dir/sqlite.o" -lpthread -ldl -lm -o "$run_dir/queue"
"$run_dir/queue"
$CC -c store/client/apps/kfc-shop/native/http-installer-helper/url_policy.c -o "$run_dir/url_policy.o"
$CXX -std=c++20 -Istore/client/apps/kfc-store-broker/include tests/test_store_queue_broker.cpp store/client/apps/kfc-store-broker/src/broker.cpp "$run_dir/url_policy.o" -o "$run_dir/broker"
$CXX -std=c++20 -Istore/client/apps/kfc-store-broker/include $(pkg-config --cflags jansson) tests/test_store_layout_transport.cpp tests/store_http_stubs.cpp store/client/apps/kfc-store-broker/src/ps5_backend.cpp store/client/apps/kfc-store-broker/src/transport.cpp store/client/apps/kfc-store-broker/src/broker.cpp "$run_dir/url_policy.o" $(pkg-config --libs jansson) -o "$run_dir/layout-transport"
"$run_dir/layout-transport" "$run_dir/projection-v2.json" "$run_dir/projection.json"
"$run_dir/broker"
$CXX -std=c++20 -Istore/client/apps/kfc-store-broker/include $(pkg-config --cflags jansson) tests/test_store_layout_transport.cpp tests/store_http_stubs.cpp store/client/apps/kfc-store-broker/src/ps5_backend.cpp store/client/apps/kfc-store-broker/src/transport.cpp store/client/apps/kfc-store-broker/src/broker.cpp "$run_dir/url_policy.o" $(pkg-config --libs jansson) -o "$run_dir/layout-transport"
"$run_dir/layout-transport" "$run_dir/projection-v2.json" "$run_dir/projection.json"
