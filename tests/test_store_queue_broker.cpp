#include "broker.hpp"
#include <cassert>
#include <iostream>
using namespace kfc::store_broker;
static constexpr auto package = "0123456789abcdef01234567";
struct BackendFake : Backend {
    QueueReply next;
    int submissions = 0, polls = 0;
    bool queue_backend() const override { return true; }
    QueueReply enqueue(std::string_view, std::string_view, std::string_view id) override {
        assert(id == package); submissions++; return next;
    }
    QueueReply queued_status(std::string_view, std::string_view, std::string_view, std::string_view id) override {
        assert(id == package); polls++; return next;
    }
    ProjectionReply store_projection(std::string_view, std::string_view) override { return {}; }
    PackageLookup find_package(std::string_view, std::string_view, std::string_view) override { assert(false); return {}; }
    TicketReply install_v2(std::string_view, std::string_view, std::string_view) override { assert(false); return {}; }
    void cancel_job(std::string_view, std::string_view, std::string_view) override { assert(false); }
    JobStatus job_status(std::string_view, std::string_view, std::string_view) override { assert(false); return {}; }
};
struct InstallerFake : Installer {
    HelperReply submit(std::string_view, std::string_view, std::string_view) override { assert(false); return {}; }
    HelperStatus status() override { assert(false); return {}; }
};
static QueueReply queued(const char *phase, bool accepted = false) {
    QueueReply reply;
    reply.http_status = 200; reply.available = true; reply.job_id = "1"; reply.package_id = package;
    reply.phase = phase; reply.native_accepted = accepted;
    reply.retryable = reply.phase == "failed" || reply.phase == "canceled";
    return reply;
}
static void bind(Broker &broker) {
    assert(broker.bind_session("http://127.0.0.1:8844", "http://127.0.0.1:8844", "0123456789abcdef0123456789abcdef"));
}
int main() {
    BackendFake backend; InstallerFake installer; Broker broker(backend, installer); bind(broker);
    backend.next = queued("queued");
    assert(broker.install(package).state == State::uncertain);
    assert(broker.install(package).state == State::busy && backend.submissions == 1);
    backend.next = queued("installing"); // Worker started, no native acknowledgement.
    assert(broker.status().state == State::uncertain);
    backend.next = queued("failed"); backend.next.native_result = -2135813884;
    auto status = broker.status();
    assert(status.state == State::failed && status.helper.error_code == -2135813884);
    assert(status.submission_failed);
    backend.next = queued("queued"); backend.next.job_id = "2";
    assert(broker.install(package).state == State::uncertain && backend.submissions == 2);
    backend.next = queued("installing", true); backend.next.job_id = "2";
    assert(broker.status().state == State::accepted);
    backend.next = queued("submitted", true); backend.next.job_id = "2";
    assert(broker.status().state == State::accepted);
    backend.next = queued("failed"); backend.next.job_id = "2";
    assert(!broker.status().submission_failed); // Never forget earlier native acceptance.
    // Lost POST reply: only poll, never invoke the legacy installer or auto POST.
    BackendFake lost; Broker second(lost, installer); bind(second);
    assert(second.install(package).state == State::uncertain);
    lost.next = queued("queued"); assert(second.status().state == State::uncertain);
    lost.next = queued("submitted", true); assert(second.status().state == State::accepted);
    assert(lost.submissions == 1 && lost.polls == 2);
    BackendFake unknown; Broker fifth(unknown, installer); bind(fifth);
    assert(fifth.install(package).state == State::uncertain);
    unknown.next = queued("failed");
    assert(!fifth.status().submission_failed); // Could be an older same-package job.
    BackendFake wrongjob; Broker sixth(wrongjob, installer); bind(sixth);
    wrongjob.next = queued("queued"); sixth.install(package);
    wrongjob.next = queued("failed"); wrongjob.next.job_id = "99";
    assert(!sixth.status().submission_failed);

    BackendFake mismatch; Broker third(mismatch, installer); bind(third);
    mismatch.next = queued("queued"); third.install(package);
    mismatch.next = queued("submitted", true); mismatch.next.package_id = "aaaaaaaaaaaaaaaaaaaaaaaa";
    assert(third.status().state == State::uncertain);
    BackendFake rejected; Broker fourth(rejected, installer); bind(fourth);
    rejected.next.http_status = 409;
    assert(fourth.install(package).state == State::installer_rejected);
    rejected.next = queued("queued"); assert(fourth.install(package).state == State::uncertain);
    std::cout << "Store broker queue: admission, acknowledgement, rejection/retry, lost reply, identity checks passed\n";
}
