#include "Slic3r/Biz/PrintHost/PrintHostJobManager.hpp"

#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/Platform/JobManager/IJobManagerStatusChangedListener.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/ScopedThreadDispatcher.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

using namespace Slic3r::Biz;
using namespace std::chrono_literals;

namespace {

/**
 * @brief Print host whose upload does whatever the test asks for.
 */
class FakePrintHost : public PrintHost::IPrintHost
{
public:
    using Upload = std::function<bool(const ProgressFn&, const ErrorFn&)>;

    FakePrintHost(const std::string& host, Upload upload) :
        IPrintHost(
            PhysicalPrinter::PhysicalPrinterConfig{.host = host},
            PrintHost::PrintHostJobData{std::monostate{}, "result.gcode"}
        ),
        m_upload(std::move(upload))
    {}

    bool perform(ProgressFn progress_fn, RetryFn, ErrorFn error_fn, InfoFn) const override
    {
        return m_upload(progress_fn, error_fn);
    }

    const char* get_name() const override
    {
        return "Fake";
    }

    bool test(std::string&, ProgressFn, RetryFn) const override
    {
        return true;
    }

private:
    Upload m_upload;
};

/**
 * @brief Remembers the last error each print host job reported, and checks the contract the
 * desktop listeners of print host jobs rely on: every update after Started has a payload.
 */
struct ErrorListener : Platform::JobManager::IJobManagerStatusChangedListener
{
    void
    on_job_manager_status_changed(const Platform::JobManager::JobManagerStatus& status) override
    {
        for (const auto& [name, progress] : status) {
            const auto* payload = std::any_cast<PrintHost::PrintHostJobProgressPayload>(
                &progress.progress_detail.payload
            );
            if (payload == nullptr) {
                if (progress.status != Slic3r::Domain::JobStatus::Started) {
                    ++updates_without_payload;
                }
                continue;
            }
            if (progress.progress_detail.info == (int) PrintHost::PrintHostJobProgressState::Error)
            {
                errors[payload->id] = payload->message;
            }
        }
    }

    std::map<size_t, std::string> errors;
    int updates_without_payload = 0;
};

/**
 * @brief State shared with the uploads. It outlives the job threads, which are joined when the
 * job manager is destroyed, also when a test ends early on a failed assertion.
 */
struct UploadSignals
{
    std::atomic<bool> release{false};
    std::atomic<bool> first_started{false};
    std::atomic<bool> next_uploaded{false};
};

struct PrintHostJobManagerFixture
{
    PrintHostJobManagerFixture()
    {
        Platform::PlatformServices::instance()
            .job_manager()
            .add_listener<Platform::JobManager::IJobManagerStatusChangedListener>(&listener);
    }

    ~PrintHostJobManagerFixture()
    {
        // Let a blocked upload end, so that the job threads can be joined.
        signals.release = true;
    }

    /**
     * @brief Runs the main thread until the condition holds or the time is up.
     */
    bool wait_for(const std::function<bool()>& condition, std::chrono::milliseconds timeout = 10s)
    {
        const auto end = std::chrono::steady_clock::now() + timeout;
        while (!condition()) {
            if (std::chrono::steady_clock::now() > end) {
                return false;
            }
            dispatcher.dispatch_enqueued();
            std::this_thread::sleep_for(1ms);
        }
        return true;
    }

    /**
     * @brief An upload that runs until the test releases it and ignores cancelling, like one
     * stuck in a slow request.
     */
    std::unique_ptr<FakePrintHost> blocked_upload()
    {
        return std::make_unique<FakePrintHost>(
            "printer.local",
            [&signals = signals](const auto&, const auto&)
            {
                signals.first_started = true;
                while (!signals.release) {
                    std::this_thread::sleep_for(1ms);
                }
                return true;
            }
        );
    }

    /**
     * @brief An upload that records that it ran.
     */
    std::unique_ptr<FakePrintHost> recorded_upload()
    {
        return std::make_unique<FakePrintHost>(
            "printer.local",
            [&signals = signals](const auto&, const auto&)
            {
                signals.next_uploaded = true;
                return true;
            }
        );
    }

    static bool has_job(size_t id)
    {
        return Platform::PlatformServices::instance().job_manager().has_job(
            "printhost" + std::to_string(id)
        );
    }

    UploadSignals signals;
    Slic3r::App::Platform::StdMainThreadDispatcher dispatcher;
    Tests::JobManagerScope job_manager_scope{dispatcher};
    ErrorListener listener;
    PrintHost::PrintHostJobManager manager;
    // An owner of print host jobs that a test may destroy before the job threads are joined.
    // Destroyed after the dispatcher is drained, also when the test ends early.
    std::unique_ptr<PrintHost::PrintHostJobManager> exiting{
        std::make_unique<PrintHost::PrintHostJobManager>()
    };
    // First to be destroyed: runs what the jobs left for the main thread while manager is alive.
    Tests::ScopedThreadDispatcher thread_dispatcher{dispatcher};
};

/**
 * @brief Releases a blocked upload at the latest after the given time, so that a test of a
 * broken build ends with a failure instead of blocking for ever.
 */
class Watchdog
{
public:
    Watchdog(std::atomic<bool>& release, std::chrono::milliseconds after) :
        m_thread(
            [&release, after, this]()
            {
                const auto end = std::chrono::steady_clock::now() + after;
                while (!m_done && std::chrono::steady_clock::now() < end) {
                    std::this_thread::sleep_for(1ms);
                }
                release = true;
            }
        )
    {}

    ~Watchdog()
    {
        m_done = true;
        m_thread.join();
    }

private:
    std::atomic<bool> m_done{false};
    std::thread m_thread;
};

} // namespace

TEST_CASE_METHOD(
    PrintHostJobManagerFixture,
    "A failed print host job reports the failure and releases the next job to the same host",
    "[PrintHost]"
)
{
    const std::string failure =
        GENERATE("throws", "throws an unknown exception", "reports an error");
    CAPTURE(failure);

    const size_t failing = manager.emplace_job(
        std::make_unique<FakePrintHost>(
            "printer.local",
            [failure](const auto&, const auto& error_fn) -> bool
            {
                if (failure == "throws") {
                    throw std::runtime_error("The drive refused the check.");
                }
                if (failure == "throws an unknown exception") {
                    throw 42;
                }
                error_fn("The drive refused the check.");
                return false;
            }
        )
    );
    manager.emplace_job(recorded_upload());

    CHECK(wait_for([&]() { return signals.next_uploaded.load(); }));
    REQUIRE(wait_for([&]() { return listener.errors.contains(failing); }));
    if (failure == "throws an unknown exception") {
        CHECK(listener.errors[failing] == "Unknown error");
    } else {
        CHECK(listener.errors[failing] == "The drive refused the check.");
    }
}

TEST_CASE_METHOD(
    PrintHostJobManagerFixture,
    "Cancelling a job that waits for an earlier job to the same host does not wait for it",
    "[PrintHost]"
)
{
    const size_t first   = manager.emplace_job(blocked_upload());
    const size_t waiting = manager.emplace_job(recorded_upload());
    REQUIRE(wait_for([&]() { return signals.first_started.load(); }));

    {
        const Watchdog watchdog(signals.release, 3s);
        const auto start = std::chrono::steady_clock::now();
        manager.cancel_job(waiting);
        CHECK(std::chrono::steady_clock::now() - start < 1s);
        // The cancelled job ends while the earlier one still runs.
        CHECK(wait_for([&]() { return !has_job(waiting); }, 1s));
        signals.release = true;
    }

    CHECK(wait_for([&]() { return !has_job(first); }));
    CHECK_FALSE(signals.next_uploaded);
    CHECK(listener.updates_without_payload == 0);
}

TEST_CASE_METHOD(
    PrintHostJobManagerFixture,
    "Closing the jobs at exit does not wait for a job that waits for an earlier job",
    "[PrintHost]"
)
{
    const size_t first   = exiting->emplace_job(blocked_upload());
    const size_t waiting = exiting->emplace_job(recorded_upload());
    REQUIRE(wait_for([&]() { return signals.first_started.load(); }));

    {
        const Watchdog watchdog(signals.release, 3s);
        // What the job manager does at exit: it stops and joins each job thread, here the
        // waiting one while the earlier one still runs.
        const auto start = std::chrono::steady_clock::now();
        Platform::PlatformServices::instance().job_manager().cancel_job(
            "printhost" + std::to_string(waiting)
        );
        CHECK(std::chrono::steady_clock::now() - start < 1s);
        CHECK_FALSE(signals.next_uploaded);

        // At exit, the main thread queue is closed before the owner of the print host jobs is
        // destroyed, and the job manager joins the remaining jobs after that. Nothing is in
        // flight: the remaining job is blocked in its upload.
        dispatcher.close();
        // Before the owner goes: if the watchdog released the upload already, its result may
        // still be queued for the main thread, and the fixture drains it with the owner alive.
        REQUIRE_FALSE(signals.release.load());
        exiting.reset();
        signals.release = true;
        Platform::PlatformServices::instance().job_manager().cancel_job(
            "printhost" + std::to_string(first)
        );
    }
}
