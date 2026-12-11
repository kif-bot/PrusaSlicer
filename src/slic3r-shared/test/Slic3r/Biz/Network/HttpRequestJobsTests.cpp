#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/Network/HttpRequestJobs.hpp"
#include "Slic3r/Biz/Network/MockHttp.hpp"
#include "Slic3r/Biz/Network/MockHttpFactory.hpp"
#include "Slic3r/TestUtils/DispatchUtils.hpp"
#include "Slic3r/TestUtils/FinishedJobsCounter.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>

using namespace Slic3r::Biz;
using Network::HttpRequestJobs;
using namespace std::chrono_literals;

namespace {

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

struct HttpRequestJobsFixture
{
    using PerformFn = std::function<void(Network::MockHttp&)>;

    HttpRequestJobsFixture()
    {
        Network::configure_http_factory_with_mock();
        Network::MockHttpProvider::get().set_create_fn(
            [this](
                Network::IHttp::RequestMethod method,
                const std::string& url,
                Network::IHttp::RetryFn retry_fn
            )
            {
                auto http = std::make_unique<Network::MockHttp>(method, url, std::move(retry_fn));
                http->set_perform_override_fn(
                    [this](Network::MockHttp* performed, const Network::HttpRetryOpt&)
                    {
                        perform(*performed);
                        performed_requests.fetch_add(1);
                    }
                );
                return http;
            }
        );
    }

    ~HttpRequestJobsFixture()
    {
        requests.reset();
        dispatcher.close();
        Network::MockHttpProvider::get().set_create_fn(nullptr);
    }

    // Runs the main thread until the response arrives.
    HttpRequestJobs::Response response_of(
        Network::IHttp::RequestMethod method,
        const std::string& url,
        Network::IHttp::ProgressFn progress_fn = {}
    )
    {
        std::optional<HttpRequestJobs::Response> response;
        requests->start(
            method,
            url,
            {},
            [&](HttpRequestJobs::Response received) { response = std::move(received); },
            {},
            std::move(progress_fn)
        );
        const bool arrived{wait_until(
            [&]()
            {
                dispatcher.dispatch_enqueued();
                return response.has_value();
            }
        )};
        REQUIRE(arrived);
        return *response;
    }

    PerformFn perform;
    std::atomic<int> performed_requests{0};
    Slic3r::App::Platform::StdMainThreadDispatcher dispatcher;
    Tests::JobManagerScope job_manager_scope{dispatcher};
    Tests::FinishedJobsCounter finished_jobs;
    std::optional<HttpRequestJobs> requests{std::in_place, "http_request_jobs_test"};
};

} // namespace

TEST_CASE_METHOD(
    HttpRequestJobsFixture,
    "A request job delivers the response of the server",
    "[HttpRequestJobs]"
)
{
    perform = [](Network::MockHttp& http) { http.invoke_complete("body", 200); };

    const HttpRequestJobs::Response response{
        response_of(Network::IHttp::RequestMethod::Get, "https://example.com/list")
    };

    CHECK(response.completed);
    CHECK_FALSE(response.cancelled);
    CHECK(response.body == "body");
    CHECK(response.http_status == 200);
    CHECK(response.error.empty());
}

TEST_CASE_METHOD(
    HttpRequestJobsFixture,
    "A request job reports a failure with its error and status",
    "[HttpRequestJobs]"
)
{
    perform = [](Network::MockHttp& http) { http.invoke_error("refused", "Unauthorized", 401); };

    const HttpRequestJobs::Response response{
        response_of(Network::IHttp::RequestMethod::Post, "https://example.com/graphql")
    };

    CHECK_FALSE(response.completed);
    CHECK_FALSE(response.cancelled);
    CHECK(response.error == "Unauthorized");
    CHECK(response.http_status == 401);
}

// The HTTP layer reports an HTTP error status without an error message.
TEST_CASE_METHOD(
    HttpRequestJobsFixture,
    "A request job reports a failure without an error message as a failure",
    "[HttpRequestJobs]"
)
{
    perform = [](Network::MockHttp& http) { http.invoke_error("", "", 401); };

    const HttpRequestJobs::Response response{
        response_of(Network::IHttp::RequestMethod::Get, "https://example.com/list")
    };

    CHECK_FALSE(response.completed);
    CHECK_FALSE(response.cancelled);
    CHECK(response.error.empty());
    CHECK(response.http_status == 401);
}

TEST_CASE_METHOD(
    HttpRequestJobsFixture,
    "A request job reports a request which its progress callback cancels as cancelled",
    "[HttpRequestJobs]"
)
{
    // Like the HTTP layer: a cancelled request calls neither on_complete nor on_error.
    perform = [](Network::MockHttp& http)
    {
        if (!http.invoke_progress(0, 0)) {
            http.invoke_complete("not cancelled", 200);
        }
    };

    const HttpRequestJobs::Response response{response_of(
        Network::IHttp::RequestMethod::Get,
        "https://example.com/list",
        [](Network::IHttp::Progress, bool& cancel) { cancel = true; }
    )};

    CHECK_FALSE(response.completed);
    CHECK(response.cancelled);
    CHECK(response.error.empty());
}

TEST_CASE_METHOD(
    HttpRequestJobsFixture,
    "A request job reports an exception of the request as a failure",
    "[HttpRequestJobs]"
)
{
    perform = [](Network::MockHttp&) { throw std::runtime_error{"no network"}; };

    const HttpRequestJobs::Response response{
        response_of(Network::IHttp::RequestMethod::Get, "https://example.com/list")
    };

    CHECK_FALSE(response.completed);
    CHECK_FALSE(response.cancelled);
    CHECK(response.error == "no network");
}

TEST_CASE_METHOD(
    HttpRequestJobsFixture,
    "Destroying the request jobs stops the running request and drops its response",
    "[HttpRequestJobs]"
)
{
    std::atomic<bool> entered{false};
    std::atomic<bool> cancelled{false};
    perform = [&](Network::MockHttp& http)
    {
        entered = true;
        const auto end{std::chrono::steady_clock::now() + 5s};
        while (std::chrono::steady_clock::now() < end) {
            if (http.invoke_progress(0, 0)) {
                cancelled = true;
                return;
            }
            std::this_thread::sleep_for(1ms);
        }
        http.invoke_complete("late", 200);
    };
    std::atomic<bool> delivered{false};
    requests->start(
        Network::IHttp::RequestMethod::Get,
        "https://example.com/list",
        {},
        [&](HttpRequestJobs::Response) { delivered = true; }
    );
    REQUIRE(wait_until([&]() { return entered.load(); }));

    requests.reset();

    // The response of the stopped request reaches the main thread, which drops it.
    REQUIRE(Tests::dispatch_until(dispatcher, [&]() { return finished_jobs.count() == 1; }));
    CHECK(performed_requests.load() == 1);
    CHECK(cancelled);
    CHECK_FALSE(delivered);
}
