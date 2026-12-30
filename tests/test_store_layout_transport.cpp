#include "../store/client/apps/kfc-store-broker/include/ps5_transport.hpp"
#include "../store/client/apps/kfc-store-broker/resident-helper/store_backend_config.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#ifdef _WIN32
#include <crtdbg.h>
#endif
using namespace kfc::store_broker;
struct LocalApi : HttpClient {
    std::string body;
    std::vector<unsigned> requested;
    HttpReply request(std::string_view, std::string_view, std::string_view,
                      std::string_view, std::size_t) override { assert(false); return {}; }
    HttpReply store_projection_request(std::string_view url, std::string_view,
                                      unsigned version, std::size_t) override {
        assert(url == "http://127.0.0.1:8844/api/store/projection");
        requested.push_back(version); return {true, 200, body};
    }
};
int main(int argc, char **argv) {
#ifdef _WIN32
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
    assert(argc==3); LocalApi http; Ps5JsonCodec codec;
    std::ifstream v2(argv[1]); assert(v2);
    http.body.assign(std::istreambuf_iterator<char>(v2), {});
    HttpBackend old(http,codec,1,true);
    auto rejected=old.store_projection("http://127.0.0.1:8844","test-session");
    assert(rejected.http_status==200 && !rejected.projection.valid);
    assert(http.requested==std::vector<unsigned>{1}); http.requested.clear();
    HttpBackend fixed(http,codec,resident::pkgmgr_layout_version,true);
    assert(fixed.queue_backend());
    auto accepted=fixed.store_projection("http://127.0.0.1:8844","test-session");
    assert(accepted.http_status==200 && accepted.projection.valid && accepted.projection.native_layout_version==2);
    assert(http.requested==std::vector<unsigned>{2}); http.requested.clear();
    std::ifstream v1(argv[2]); assert(v1);
    http.body.assign(std::istreambuf_iterator<char>(v1), {});
    accepted=fixed.store_projection("http://127.0.0.1:8844","test-session");
    assert(accepted.http_status==200 && accepted.projection.valid && accepted.projection.native_layout_version==1);
    assert((http.requested==std::vector<unsigned>{2,1}));
    std::cout << "Reproduced V1-only rejection; V2 negotiation accepts publication and preserves V1/queue behavior\n";
}
