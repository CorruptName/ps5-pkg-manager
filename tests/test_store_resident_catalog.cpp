#include "../store/client/apps/kfc-store-broker/include/ps5_transport.hpp"
#include "../store/client/apps/kfc-store-broker/include/catalog_limits.h"
#include "../store/client/apps/native-store-client/source/shellui/store_visual_probe.hpp"
#include "../store/client/apps/kfc-store-broker/resident-helper/store_queue_snapshot.hpp"
#include "../store/client/apps/kfc-store-broker/resident-helper/store_saved_snapshot.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#ifdef _WIN32
#include <crtdbg.h>
#endif
using namespace kfc::store_broker;

struct LocalApi : HttpClient {
    std::string projection;
    int auxiliary_status = 501;
    HttpReply request(std::string_view method, std::string_view url,
                      std::string_view, std::string_view, std::size_t) override {
        assert(method == "GET");
        if (url == "http://127.0.0.1:8844/api/store/projection")
            return {true, 200, projection};
        assert(url == "http://127.0.0.1:8844/api/store/installs" ||
               url == "http://127.0.0.1:8844/api/store/saved");
        return {true, auxiliary_status, "{}"};
    }
};

int main(int argc, char **argv) {
#ifdef _WIN32
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
    assert(argc == 2);
    std::ifstream input(argv[1]); assert(input);
    LocalApi http;
    http.projection.assign(std::istreambuf_iterator<char>(input), {});
    Ps5JsonCodec codec;
    auto projection = codec.store_projection(http.projection);
    assert(projection.valid && !projection.selections.empty());
    assert(projection.store_safe_json.size() <= PKGMGR_STORE_VISUAL_BYTES);
    std::vector<std::string> stages; std::string install; std::size_t bytes = 0;
    using homebrew_tab::prepare_store_visual_json;
    using homebrew_tab::StoreVisualLoad;
    assert(prepare_store_visual_json(projection.store_safe_json, stages, install, bytes) == StoreVisualLoad::ready);
    assert(bytes == projection.store_safe_json.size());
    for (const auto &stage : stages) assert(stage.size() <= 900);
    if (const char *output = std::getenv("STORE_STAGED_SCRIPT")) {
        std::ofstream script(output); assert(script);
        for (const auto &stage : stages) script << stage << '\n';
    }
    std::cout << "Visual staging: " << bytes << " bytes in " << stages.size() << " bounded stages\n";
    std::string boundary = projection.store_safe_json;
    boundary.insert(boundary.size() - 1, PKGMGR_STORE_VISUAL_BYTES - boundary.size(), ' ');
    assert(prepare_store_visual_json(boundary, stages, install, bytes) == StoreVisualLoad::ready);
    boundary.insert(boundary.size() - 1, 1, ' ');
    assert(prepare_store_visual_json(boundary, stages, install, bytes) == StoreVisualLoad::unsafe_shape);
    const std::string token(64, 'a');
    assert(store_queue::fetch(http, codec, "http://127.0.0.1:8844", token).state == store_queue::State::unavailable);
    assert(store_saved::fetch(http, "http://127.0.0.1:8844", token).state == store_saved::State::unavailable);
    http.auxiliary_status = 403;
    assert(store_queue::fetch(http, codec, "http://127.0.0.1:8844", token).state == store_queue::State::unauthorized);
    assert(store_saved::fetch(http, "http://127.0.0.1:8844", token).state == store_saved::State::unauthorized);
    std::cout << "Resident codec accepted " << projection.selections.size()
              << " products; optional API absence is distinct from revoked access\n";
}
