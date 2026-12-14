#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/CLI/CLIRuntime.hpp"
#include "Slic3r/App/Init.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

using namespace Slic3r;
using Biz::JThread::StopToken;
using Biz::Platform::PlatformServices;
using namespace std::chrono_literals;

namespace {
const std::string JOB_NAME{"cli_runtime_test_job"};

template <typename Predicate>
bool wait_until(Predicate predicate)
{
    const auto end{std::chrono::steady_clock::now() + 10s};
    while (!predicate()) {
        if (std::chrono::steady_clock::now() > end) {
            return false;
        }
        std::this_thread::sleep_for(1ms);
    }
    return true;
}

// Owned by the project interactor: tells when the interactor destroys it.
class ObservedUndoProvider : public Biz::NoopUndoProvider
{
public:
    explicit ObservedUndoProvider(std::atomic<bool>& alive) : m_alive{alive} { m_alive = true; }
    ~ObservedUndoProvider() override { m_alive = false; }

private:
    std::atomic<bool>& m_alive;
};
} // namespace

// A job can use the project interactor and the workbench of the runtime on its thread, e.g.
// through the access token of an upload. The runtime must stop and join its jobs before it
// destroys them. The workbench outlives the project interactor.
TEST_CASE("The CLI runtime stops and joins its jobs when it is destroyed", "[CLIRuntime]")
{
    std::atomic<bool> started{false};
    std::atomic<bool> ended{false};
    std::atomic<bool> interactor_alive{false};
    std::atomic<bool> interactor_alive_at_stop{false};
    {
        const App::InitParams params;
        App::CLI::CLIRuntime runtime{params};
        runtime.project_interactor().set_undo_provider(
            std::make_unique<ObservedUndoProvider>(interactor_alive)
        );
        PlatformServices::instance()
            .job_manager()
            .create_job(
                JOB_NAME,
                [&](StopToken stop_token)
                {
                    started = true;
                    wait_until([&]() { return stop_token.stop_requested(); });
                    interactor_alive_at_stop = interactor_alive.load();
                    ended = true;
                }
            )
            .start();
        REQUIRE(wait_until([&]() { return started.load(); }));
    }
    CHECK(ended);
    // Stopped before the project interactor was destroyed.
    CHECK(interactor_alive_at_stop);
    CHECK_FALSE(interactor_alive);

    // Without the stop in the teardown the job still runs: end it here.
    PlatformServices::instance().job_manager().cancel_job(JOB_NAME);
}
