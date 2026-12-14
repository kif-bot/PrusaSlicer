#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/ConnectPrinter/ConnectPrinterService.hpp"
#include "Slic3r/Biz/Network/MockHttp.hpp"
#include "Slic3r/Biz/Network/MockHttpFactory.hpp"
#include "Slic3r/Biz/UserAccount/UserAccountInteractor.hpp"
#include "Slic3r/TestUtils/DispatchUtils.hpp"
#include "Slic3r/TestUtils/FinishedJobsCounter.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"

#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <thread>

using namespace Slic3r::Biz;
using namespace std::chrono_literals;

namespace {

template <typename Predicate>
bool wait_until(Predicate predicate, std::chrono::milliseconds timeout = 10s)
{
    const auto end{std::chrono::steady_clock::now() + timeout};
    while (!predicate()) {
        if (std::chrono::steady_clock::now() > end) {
            return false;
        }
        std::this_thread::sleep_for(1ms);
    }
    return true;
}

// A printer list request which waits until the test releases it, or until it is cancelled
// through its progress callback. It gives up after 5 s.
struct BlockingRequest
{
    // Waits for the release only, without calling the progress callback.
    std::atomic<bool> ignores_cancel{false};
    std::atomic<bool> entered{false};
    std::atomic<bool> released{false};
    std::atomic<bool> cancelled{false};
    std::atomic<bool> returned{false};
};

struct ConnectPrinterServiceFixture
{
    ConnectPrinterServiceFixture()
    {
        Network::configure_http_factory_with_mock();
        Network::MockHttpProvider::get().set_create_fn(
            [request = request](
                Network::IHttp::RequestMethod method,
                const std::string& url,
                Network::IHttp::RetryFn retry_fn
            )
            {
                auto http = std::make_unique<Network::MockHttp>(method, url, std::move(retry_fn));
                http->set_perform_override_fn(
                    [request](Network::MockHttp* performed, const Network::HttpRetryOpt&)
                    {
                        request->entered = true;
                        const auto end{std::chrono::steady_clock::now() + 5s};
                        while (!request->released && std::chrono::steady_clock::now() < end) {
                            if (!request->ignores_cancel && performed->invoke_progress(0, 0)) {
                                request->cancelled = true;
                                request->returned  = true;
                                return;
                            }
                            std::this_thread::sleep_for(1ms);
                        }
                        // Not a printer list: the service applies nothing.
                        performed->invoke_complete("not a printer list", 200);
                        request->returned = true;
                    }
                );
                return http;
            }
        );
        service.emplace(dispatcher, user_account_interactor);
    }

    ~ConnectPrinterServiceFixture()
    {
        request->released = true;
        wait_until([&]() { return request->returned.load(); });
        service.reset();
        dispatcher.close();
        Network::MockHttpProvider::get().set_create_fn(nullptr);
    }

    // Runs the main thread until the job of the request has finished there.
    bool dispatch_until_request_finished()
    {
        return Tests::dispatch_until(dispatcher, [&]() { return finished_jobs.count() == 1; });
    }

    std::shared_ptr<BlockingRequest> request{std::make_shared<BlockingRequest>()};
    Slic3r::App::Platform::StdMainThreadDispatcher dispatcher;
    Tests::JobManagerScope job_manager_scope{dispatcher};
    Tests::FinishedJobsCounter finished_jobs;
    UserAccount::UserAccountInteractor user_account_interactor{dispatcher};
    std::optional<ConnectPrinter::ConnectPrinterService> service;
};

} // namespace

// The callbacks of the caller may refer to objects that go away with the service.
TEST_CASE_METHOD(
    ConnectPrinterServiceFixture,
    "A printer list request does not call back after the service is destroyed",
    "[ConnectPrinterService]"
)
{
    // The request returns only when the test releases it, so the destruction cannot wait for it.
    request->ignores_cancel = true;
    bool called_back{false};
    service->fetch_printer_list(
        [&](const std::string&) { called_back = true; },
        [&](const std::string&) { called_back = true; },
        {},
        {}
    );
    REQUIRE(wait_until([&]() { return request->entered.load(); }));

    service.reset();
    // The destruction did not wait for the request.
    CHECK_FALSE(request->returned);

    request->released = true;
    REQUIRE(dispatch_until_request_finished());

    CHECK(request->returned);
    CHECK_FALSE(called_back);
}

// The welcome dialog cancels its request when the user moves on, and then shows its own state.
TEST_CASE_METHOD(
    ConnectPrinterServiceFixture,
    "A printer list request which the caller cancels does not call back",
    "[ConnectPrinterService]"
)
{
    bool called_back{false};
    service->fetch_printer_list(
        [&](const std::string&) { called_back = true; },
        [&](const std::string&) { called_back = true; },
        {},
        [](Network::IHttp::Progress, bool& cancel) { cancel = true; }
    );

    REQUIRE(dispatch_until_request_finished());

    CHECK(request->cancelled);
    CHECK_FALSE(called_back);
}

// Logout and exit must not wait for a request which nobody needs any more.
TEST_CASE_METHOD(
    ConnectPrinterServiceFixture,
    "Destroying the service stops its printer list request",
    "[ConnectPrinterService]"
)
{
    service->fetch_printer_list({}, {}, {}, {});
    REQUIRE(wait_until([&]() { return request->entered.load(); }));

    service.reset();

    REQUIRE(wait_until([&]() { return request->returned.load(); }));
    CHECK(request->cancelled);
}

TEST_CASE_METHOD(
    ConnectPrinterServiceFixture,
    "A printer list response reaches the caller on the main thread",
    "[ConnectPrinterService]"
)
{
    const std::thread::id main_thread{std::this_thread::get_id()};
    std::thread::id called_on;
    std::atomic<bool> called_back{false};
    const auto record_thread{
        [&](const std::string&)
        {
            called_on = std::this_thread::get_id();
            called_back.store(true);
        }
    };
    service->fetch_printer_list(record_thread, record_thread, {}, {});
    request->released = true;
    REQUIRE(wait_until(
        [&]()
        {
            dispatcher.dispatch_enqueued();
            return called_back.load();
        }
    ));
    CHECK(called_on == main_thread);
}
