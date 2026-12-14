#include <catch2/catch_test_macros.hpp>
#include <atomic>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include <tl/expected.hpp>
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"

using Slic3r::App::Platform::StdMainThreadDispatcher;
using Slic3r::Biz::JThread::StopToken;
using Slic3r::Biz::Platform::IMainThreadDispatcher;
using Slic3r::Biz::Platform::JobManager::JobManager;
using namespace std::chrono_literals;
using std::chrono::high_resolution_clock;
using std::chrono::seconds;
using namespace std::chrono_literals;
using Slic3r::Biz::Platform::JobManager::IJobManagerStatusChangedListener;
using Slic3r::Biz::Platform::JobManager::JobManagerStatus;
using Slic3r::Biz::Platform::JobManager::Progress;
using Slic3r::Biz::Platform::JobManager::ProgressTracker;
using Slic3r::Domain::JobStatus;
using Slic3r::Domain::Percentage;

struct MyData
{
    std::unique_ptr<int> data;
};

struct JobManagerStatusListener : public Slic3r::Biz::Platform::JobManager::IJobManagerStatusChangedListener
{
    void on_job_manager_status_changed(const JobManagerStatus& job_manager_status) override
    {
        REQUIRE(job_manager_status.size() == 1);
        REQUIRE(job_manager_status.contains("test_job"));
        progress.push_back(job_manager_status.at("test_job"));
        statuses.insert(progress.back().status);
    }

    std::vector<Progress> progress;
    std::set<JobStatus> statuses;
};

struct JobManagerFixture
{
    JobManagerFixture()
    {
        job_manager.add_listener<IJobManagerStatusChangedListener>(&listener);
    }

    ~JobManagerFixture()
    {
        dispatcher.close();
    }

    JobManagerStatusListener listener;
    StdMainThreadDispatcher dispatcher;
    JobManager job_manager{dispatcher};

    bool wait_for_status(const JobStatus status, const seconds& timeout)
    {
        const auto start{high_resolution_clock::now()};
        while (true) {
            dispatcher.dispatch_enqueued();
            if (listener.statuses.contains(status)) {
                return true;
            }
            const auto now{high_resolution_clock::now()};
            if (now - start > timeout) {
                return false;
            }
        }
    }
};

TEST_CASE_METHOD(JobManagerFixture, "JobManager job works with move only data", "[JobManager]")
{
    const auto job{[&](StopToken, MyData&& my_data) -> MyData { return std::move(my_data); }};

    bool result_recieved{false};
    job_manager.create_job("test_job", job, MyData{})
        .on_result([&](const MyData& result) { result_recieved = true; })
        .start();

    REQUIRE(wait_for_status(JobStatus::Finished, 3s));
    CHECK(result_recieved);
}

TEST_CASE_METHOD(JobManagerFixture, "JobManager job works with value copy", "[JobManager]")
{
    const auto job{[&](StopToken, const std::string data) { return data; }};

    bool result_recieved{false};
    const std::string data{"Some reasonably long data in a string!"};
    job_manager.create_job("test_job", job, data)
        .on_result([&](const std::string& data) { result_recieved = true; })
        .start();

    REQUIRE(wait_for_status(JobStatus::Finished, 3s));
    CHECK(result_recieved);
}

TEST_CASE_METHOD(JobManagerFixture, "JobManager job can be cancelled", "[JobManager]")
{
    const auto job{
        [&](StopToken stop_token)
        {
            const auto start{high_resolution_clock::now()};
            while (!stop_token.stop_requested()) {
                std::this_thread::sleep_for(1ms);
                const auto now{high_resolution_clock::now()};
                if (now - start > 5s) {
                    throw std::runtime_error{"Timeout!"};
                }
            }
        }
    };

    bool result_recieved{false};
    job_manager.create_job("test_job", job).on_result([&]() { result_recieved = true; }).start();
    std::this_thread::sleep_for(10ms);
    job_manager.cancel_job("test_job");

    REQUIRE(wait_for_status(JobStatus::Finished, 3s));
    CHECK(result_recieved);
}

struct StopRequested : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

TEST_CASE_METHOD(JobManagerFixture, "JobManager job can be cancelled by starting annother job", "[JobManager]")
{
    const auto job{
        [&](StopToken stop_token)
        {
            const auto start{high_resolution_clock::now()};
            while (true) {
                std::this_thread::sleep_for(1ms);

                if (stop_token.stop_requested()) {
                    throw StopRequested{""};
                }

                const auto now{high_resolution_clock::now()};
                if (now - start > 5s) {
                    throw std::runtime_error{"Timeout!"};
                }
            }
        }
    };

    bool stop_requested{true};
    job_manager.create_job("test_job", job)
        .on_exception(
            [&](const std::exception_ptr& exception)
            {
                try {
                    std::rethrow_exception(exception);
                } catch (const StopRequested&) {
                    stop_requested = true;
                }
            }
        )
        .start();
    std::this_thread::sleep_for(10ms);

    bool result_recieved{false};
    job_manager.create_job("test_job", [](StopToken) {})
        .on_result([&]() { result_recieved = true; })
        .start();

    REQUIRE(wait_for_status(JobStatus::Finished, 3s));
    CHECK(stop_requested);
    CHECK(result_recieved);
}

TEST_CASE("JobManager cancels all jobs and waits for them", "[JobManager]")
{
    StdMainThreadDispatcher dispatcher;
    JobManager job_manager{dispatcher};
    std::atomic<int> started{0};
    std::atomic<int> ended{0};
    const auto job{
        [&](StopToken stop_token)
        {
            ++started;
            const auto start{high_resolution_clock::now()};
            while (!stop_token.stop_requested()) {
                std::this_thread::sleep_for(1ms);
                if (high_resolution_clock::now() - start > 5s) {
                    throw std::runtime_error{"Timeout!"};
                }
            }
            ++ended;
        }
    };
    job_manager.create_job("first", job).start();
    job_manager.create_job("second", job).start();
    const auto start{high_resolution_clock::now()};
    while (started < 2 && high_resolution_clock::now() - start < 5s) {
        std::this_thread::sleep_for(1ms);
    }
    REQUIRE(started == 2);

    job_manager.cancel_all_jobs();

    CHECK(ended == 2);
    CHECK_FALSE(job_manager.has_job("first"));
    CHECK_FALSE(job_manager.has_job("second"));
    dispatcher.close();
}

namespace {
// Calls a function when it is destroyed, like an owner that cancels its job in its destructor.
struct CallOnDestroy
{
    explicit CallOnDestroy(std::function<void()> function) : function{std::move(function)} {}
    ~CallOnDestroy() { function(); }
    std::function<void()> function;
};
} // namespace

// What a job owns may call back into the manager when it is destroyed, e.g. BackupStore cancels
// its job when the store goes away.
TEST_CASE("JobManager cancels all jobs whose destruction calls back into it", "[JobManager]")
{
    StdMainThreadDispatcher dispatcher;
    JobManager job_manager{dispatcher};
    std::atomic<int> started{0};
    std::atomic<int> ended{0};
    std::vector<std::string> seen_jobs;
    const auto wait_for_stop{
        [&](const StopToken& stop_token)
        {
            ++started;
            const auto start{high_resolution_clock::now()};
            while (!stop_token.stop_requested() && high_resolution_clock::now() - start < 5s) {
                std::this_thread::sleep_for(1ms);
            }
            ++ended;
        }
    };
    // Each job owns an object that cancels the other job when it is destroyed.
    const auto cancel_on_destroy{
        [&](const std::string& other)
        {
            return std::make_shared<CallOnDestroy>(
                [&, other]()
                {
                    if (job_manager.has_job(other)) {
                        seen_jobs.push_back(other);
                    }
                    job_manager.cancel_job(other);
                }
            );
        }
    };
    job_manager
        .create_job(
            "first",
            [&, owned = cancel_on_destroy("second")](StopToken stop_token)
            { wait_for_stop(stop_token); }
        )
        .start();
    job_manager
        .create_job(
            "second",
            [&, owned = cancel_on_destroy("first")](StopToken stop_token)
            { wait_for_stop(stop_token); }
        )
        .start();
    const auto start{high_resolution_clock::now()};
    while (started < 2 && high_resolution_clock::now() - start < 5s) {
        std::this_thread::sleep_for(1ms);
    }
    REQUIRE(started == 2);

    job_manager.cancel_all_jobs();

    CHECK(ended == 2);
    // The jobs were out of the manager while they were destroyed.
    CHECK(seen_jobs.empty());
    CHECK_FALSE(job_manager.has_job("first"));
    CHECK_FALSE(job_manager.has_job("second"));
    dispatcher.close();
}

TEST_CASE_METHOD(JobManagerFixture, "JobManager job can use the dispatcher", "[JobManager]")
{
    std::size_t event_recieved{0};
    const auto job{
        [&](StopToken, IMainThreadDispatcher& dispatcher)
        {
            for (std::size_t _{}; _ < 42; ++_) {
                (void) dispatcher.dispatch_on_main_thread([&]() { event_recieved++; });
                std::this_thread::sleep_for(1ms);
            }
        }
    };

    job_manager.create_job("test_job", job).on_result([&]() {}).start();

    REQUIRE(wait_for_status(JobStatus::Finished, 3s));
    CHECK(event_recieved == 42);
}

TEST_CASE_METHOD(JobManagerFixture, "JobManager job can use the progress", "[JobManager]")
{
    const auto job{[&](StopToken, ProgressTracker progress) { progress.set(Percentage{10}); }};

    job_manager.create_job("test_job", job).on_result([&]() {}).start();

    REQUIRE(wait_for_status(JobStatus::Finished, 3s));
    REQUIRE(listener.progress.size() == 3);
    CHECK(listener.progress[1].percent == Percentage{10});
}

TEST_CASE_METHOD(JobManagerFixture, "JobManager job can use the progress and dispatcher", "[JobManager]")
{
    bool event_recieved{false};
    const auto job{
        [&](StopToken, IMainThreadDispatcher& dispatcher, ProgressTracker progress)
        {
            progress.set(Percentage{10});
            (void) dispatcher.dispatch_on_main_thread([&]() { event_recieved = true; });
        }
    };

    job_manager.create_job("test_job", job).on_result([&]() {}).start();

    REQUIRE(wait_for_status(JobStatus::Finished, 3s));
    REQUIRE(listener.progress.size() == 3);
    CHECK(listener.progress[1].percent == Percentage{10});
    CHECK(event_recieved);
}

TEST_CASE_METHOD(JobManagerFixture, "By default exception thrown in the thread is rethrown in main thread", "[JobManager]")
{
    const auto job{[&](StopToken) { throw std::runtime_error{""}; }};

    job_manager.create_job("test_job", job).on_result([&]() { REQUIRE(false); }).start();
    CHECK_THROWS_AS(wait_for_status(JobStatus::Failed, 3s), std::runtime_error);
}

TEST_CASE_METHOD(JobManagerFixture, "Exception handling can be configured (swallowed in this case)", "[JobManager]")
{
    const auto job{[&](StopToken) { throw std::runtime_error{"My error"}; }};

    bool exception_recieved{false};
    job_manager.create_job("test_job", job)
        .on_exception(
            [&](const std::exception_ptr) { exception_recieved = true; }
        )
        .on_result([&]() { REQUIRE(false); })
        .start();
    REQUIRE(wait_for_status(JobStatus::Failed, 3s));
    CHECK(exception_recieved);
}

#if (defined(__linux__) && defined(__GLIBC__)) || defined(__APPLE__)
#include <pthread.h>

#include <atomic>
#include <memory>

namespace {
// Stack size of the calling thread.
std::size_t current_stack_size()
{
#ifdef __APPLE__
    return pthread_get_stacksize_np(pthread_self());
#else
    pthread_attr_t attributes;
    std::size_t bytes{0};
    if (pthread_getattr_np(pthread_self(), &attributes) == 0) {
        pthread_attr_getstacksize(&attributes, &bytes);
        pthread_attr_destroy(&attributes);
    }
    return bytes;
#endif
}

#ifdef __GLIBC__
// Sets the default stack size of new threads for its lifetime and keeps the other defaults.
class DefaultStackSize
{
public:
    DefaultStackSize(const DefaultStackSize&)            = delete;
    DefaultStackSize& operator=(const DefaultStackSize&) = delete;

    explicit DefaultStackSize(std::size_t bytes)
    {
        REQUIRE(pthread_getattr_default_np(&m_previous) == 0);
        pthread_attr_t attributes;
        if (pthread_getattr_default_np(&attributes) != 0) {
            pthread_attr_destroy(&m_previous);
            FAIL("pthread_getattr_default_np failed");
        }
        const bool set = pthread_attr_setstacksize(&attributes, bytes) == 0
            && pthread_setattr_default_np(&attributes) == 0;
        pthread_attr_destroy(&attributes);
        if (!set) {
            pthread_attr_destroy(&m_previous);
            FAIL("The default stack size was not set");
        }
    }

    ~DefaultStackSize()
    {
        CHECK(pthread_setattr_default_np(&m_previous) == 0);
        pthread_attr_destroy(&m_previous);
    }

private:
    pthread_attr_t m_previous;
};
#endif

// Stack size of a job, measured in its thread.
std::size_t job_stack(JobManagerFixture& fixture)
{
    // The result outlives the test if the job finishes after a timeout.
    const auto result = std::make_shared<std::atomic<std::size_t>>(0);
    fixture.job_manager.create_job("test_job", [](StopToken) { return current_stack_size(); })
        .on_result([result](std::size_t bytes) { result->store(bytes); })
        .start();
    REQUIRE(fixture.wait_for_status(JobStatus::Finished, 3s));
    return result->load();
}

// 2.x gave its worker threads the same stack.
constexpr std::size_t minimum_job_stack = (sizeof(void*) == 4) ? (2048 * 1024) : (4096 * 1024);
} // namespace

TEST_CASE_METHOD(JobManagerFixture, "JobManager job has a stack of at least 4 MB", "[JobManager]")
{
    // A secondary thread on macOS gets 512 kB, which is too little for e.g. CGAL corefinement.
#ifdef __GLIBC__
    const DefaultStackSize macos_default{512 * 1024};
#endif

    CHECK(job_stack(*this) >= minimum_job_stack);
}

#ifdef __GLIBC__
TEST_CASE_METHOD(
    JobManagerFixture,
    "JobManager job keeps a larger default stack of the platform",
    "[JobManager]"
)
{
    constexpr std::size_t larger_default = 16 * 1024 * 1024;
    const DefaultStackSize stack{larger_default};

    CHECK(job_stack(*this) >= larger_default);
}
#endif
#endif
