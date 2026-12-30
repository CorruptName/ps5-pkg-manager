// Exercise the production status decoder/model; bridge and foreground are
// host test doubles. No production authorization implementation is replaced.
#include "../store/client/apps/native-store-client/source/shellui/store_install_status_model.hpp"
#include <algorithm>
#include <cassert>
#include <cstring>
#include <iostream>
#ifdef _WIN32
#include <crtdbg.h>
#endif
using namespace homebrew_tab;
namespace homebrew_tab {
StoreInstallBridge::~StoreInstallBridge() = default;
bool StorePressMessageChannel::armed_for_epoch(std::uint64_t) const { assert(false); return false; }
StoreBridgeArmResult StoreInstallBridge::arm_from_native_device_key(StoreResidentIo &,
    std::span<const std::uint8_t, 32>, std::string_view, const StoreDeviceEnableEvidence &) {
  armed_ = true; epoch_ = 1; pending_ = false; return StoreBridgeArmResult::ready;
}
StoreInstallOutcome StoreInstallBridge::request_from_native_press(StoreResidentIo &, const StoreInstallPress &) {
  pending_ = true; return StoreInstallOutcome::uncertain;
}
void StoreInstallBridge::release_after_native_reconciliation() { pending_ = false; }
std::string StoreInstallBridge::detail_view_id(std::string_view id) { return id.size() == 36 ? std::string(id) : ""; }
}
struct Foreground : StoreInstallForeground { bool is_current_store() override { return true; } };
struct Io : StoreResidentIo {
  std::string wire; size_t pos = 0;
  void set(std::string json) {
    wire = "KFC2";
    for (int shift : {24,16,8,0}) wire += char(json.size() >> shift);
    wire += json; pos = 0;
  }
  int connect_loopback() override { return 1; }
  int send_bytes(int, const void *, size_t n) override { return int(n); }
  int recv_bytes(int, void *out, size_t n) override {
    n = std::min(n, wire.size() - pos); std::memcpy(out, wire.data() + pos, n); pos += n; return int(n);
  }
  void close_socket(int) override {}
};
static constexpr auto product = "KF0000-KFCB00000_00-0123456789ABCDEF";
static std::string body(const std::string &state, const std::string &extra = "") {
  return "{\"ready\":true,\"installEnabled\":true,\"state\":\"" + state +
    "\",\"downloadedBytes\":0,\"totalBytes\":100,\"productId\":\"" + product +
    "\",\"reinstallableProductIds\":[]" + extra + "}";
}
int main() {
#ifdef _WIN32
  _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE); _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
  _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
  Io io; Foreground fg;
  io.set(body("failed", ",\"submissionFailed\":true,\"nativeResult\":-2001"));
  auto failure = fetch_store_resident_status(io);
  assert(failure.result == StoreResidentResult::ready && failure.submission_failed && failure.native_result == -2001);
  for (auto invalid : {body("accepted", ",\"submissionFailed\":true"), body("failed", ",\"submissionFailed\":false"),
      body("failed", ",\"submissionFailed\":\"true\""), body("failed", ",\"unknown\":true")}) {
    io.set(invalid); assert(fetch_store_resident_status(io).result == StoreResidentResult::unsafe_projection);
  }
  io.set(body("failed")); assert(!fetch_store_resident_status(io).submission_failed);
  for (int scenario = 0; scenario < 4; ++scenario) {
    StoreInstallBridge bridge; std::array<uint8_t, 32> unused{};
    bridge.arm_from_native_device_key(io, unused, "test", {});
    StoreInstallStatusModel model; model.activated(bridge, fg);
    StoreResidentStatus idle; idle.result = StoreResidentResult::ready; idle.ready = idle.install_enabled = true; idle.state = "idle";
    model.observe_status(idle, bridge); model.observer_captured_verified_epoch(bridge.epoch(), true, true, true);
    assert(model.begin_dispatch(product, bridge));
    bridge.request_from_native_press(io, {}); model.submitted(product, StoreInstallOutcome::uncertain, bridge);
    auto reply = failure;
    if (scenario == 1) reply.submission_failed = false;
    if (scenario == 2) reply.product_id = "KF0000-KFCB00000_00-AAAAAAAAAAAAAAAA";
    if (scenario == 3) reply.result = StoreResidentResult::io_error;
    model.observe_status(reply, bridge);
    if (scenario) { assert(model.state() == StoreInstallUiState::uncertain && bridge.pending_reconciliation()); continue; }
    assert(model.state() == StoreInstallUiState::failed && model.native_terminal_proven());
    assert(!bridge.pending_reconciliation() && model.native_result() == -2001);
    assert(model.begin_next_job(bridge)); // A fresh explicit Retry can proceed.
    assert(model.begin_dispatch(product, bridge));
    bridge.request_from_native_press(io, {}); model.submitted(product, StoreInstallOutcome::uncertain, bridge);
    model.observe_status(failure, bridge); // Second attempt can fail before acceptance too.
    assert(model.native_terminal_proven() && !bridge.pending_reconciliation());
  }
  std::cout << "Submission failure: decoding, exact-product recovery, repeated Retry and uncertain guards passed\n";
}
