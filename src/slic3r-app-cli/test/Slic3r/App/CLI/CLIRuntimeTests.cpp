#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/CLI/CLIRuntime.hpp"
#include "Slic3r/App/Init.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"

#include <atomic>
#include <chrono>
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
} // namespace

// A job can use the project interactor and the workbench of the runtime on its thread, e.g.
// through the access token of an upload. The runtime must stop and join its jobs before it
// destroys them.
TEST_CASE("The CLI runtime stops and joins its jobs when it is destroyed", "[CLIRuntime]")
{
    std::atomic<bool> started{false};
    std::atomic<bool> ended{false};
    {
        const App::InitParams params;
        App::CLI::CLIRuntime runtime{params};
        PlatformServices::instance()
            .job_manager()
            .create_job(
                JOB_NAME,
                [&](StopToken stop_token)
                {
                    started = true;
                    wait_until([&]() { return stop_token.stop_requested(); });
                    ended = true;
                }
            )
            .start();
        REQUIRE(wait_until([&]() { return started.load(); }));
    }
    CHECK(ended);

    // Without the stop in the teardown the job still runs: end it here.
    PlatformServices::instance().job_manager().cancel_job(JOB_NAME);
}
