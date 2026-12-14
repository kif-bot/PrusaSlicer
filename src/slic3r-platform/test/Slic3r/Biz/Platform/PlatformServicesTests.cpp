#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/Platform/IAppConfigProvider.hpp"
#include "Slic3r/Biz/Platform/IAppInstanceMessageHandler.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"

#include <atomic>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <thread>

using Slic3r::App::Platform::StdMainThreadDispatcher;
using Slic3r::Biz::JThread::StopToken;
using Slic3r::Biz::Platform::IAppConfigProvider;
using Slic3r::Biz::Platform::IAppInstanceMessageHandler;
using Slic3r::Biz::Platform::PlatformServices;
using Slic3r::Biz::Platform::JobManager::JobManager;
using namespace std::chrono_literals;

namespace {

// Outlives the services, which record their destruction in it.
struct ServiceLifetimes
{
    std::atomic<bool> app_config_provider_destroyed{false};
    std::atomic<bool> message_handler_destroyed{false};
};

class AppConfigProviderStub : public IAppConfigProvider
{
public:
    explicit AppConfigProviderStub(std::shared_ptr<ServiceLifetimes> lifetimes) :
        m_lifetimes{std::move(lifetimes)}
    {}

    ~AppConfigProviderStub() override
    {
        m_lifetimes->app_config_provider_destroyed = true;
    }

    boost::filesystem::path download_dir() const override
    {
        return {};
    }

    std::string last_used_physical_printer() const override
    {
        return {};
    }

    void set_last_used_physical_printer(const std::string&) override {}

    std::string last_used_export_destination() const override
    {
        return {};
    }

    void set_last_used_export_destination(const std::string&) override {}

    bool get_show_step_import_parameters() const override
    {
        return false;
    }

    void set_show_step_import_parameters(bool) override {}

    double get_step_linear_precision() const override
    {
        return 0.;
    }

    void set_step_linear_precision(double) override {}

    double get_step_angle_precision() const override
    {
        return 0.;
    }

    void set_step_angle_precision(double) override {}

private:
    std::shared_ptr<ServiceLifetimes> m_lifetimes;
};

class MessageHandlerStub : public IAppInstanceMessageHandler
{
public:
    explicit MessageHandlerStub(std::shared_ptr<ServiceLifetimes> lifetimes) :
        m_lifetimes{std::move(lifetimes)}
    {}

    ~MessageHandlerStub() override
    {
        m_lifetimes->message_handler_destroyed = true;
    }

    void init(void*) override {}

    void handle_message(const std::string&) override {}

    void multicast_message(const std::string&, const std::string&) override {}

    void on_becoming_primary_instance() override {}

private:
    std::shared_ptr<ServiceLifetimes> m_lifetimes;
};

template <typename Predicate>
bool wait_until(Predicate predicate)
{
    const auto end{std::chrono::steady_clock::now() + 5s};
    while (!predicate()) {
        if (std::chrono::steady_clock::now() > end) {
            return false;
        }
        std::this_thread::sleep_for(1ms);
    }
    return true;
}

} // namespace

// A job runs on its own thread and can use the other platform services, e.g. a download batch
// reads the download folder from the app config provider before each file. The services must
// stop and join it before they destroy what it uses.
TEST_CASE(
    "Destroying the platform services joins the jobs before the services they use",
    "[PlatformServices]"
)
{
    const auto lifetimes{std::make_shared<ServiceLifetimes>()};
    std::atomic<bool> started{false};
    std::atomic<bool> stopped{false};
    std::atomic<bool> provider_alive_after_stop{false};
    std::atomic<bool> handler_alive_after_stop{false};
    {
        PlatformServices services;
        services.set_main_thread_dispatcher(std::make_unique<StdMainThreadDispatcher>());
        services.set_job_manager(std::make_unique<JobManager>(services.main_thread_dispatcher()));
        services.set_app_config_provider(std::make_unique<AppConfigProviderStub>(lifetimes));
        services.set_app_instance_message_handler(std::make_unique<MessageHandlerStub>(lifetimes));

        services.job_manager()
            .create_job(
                "job",
                [&](StopToken stop_token)
                {
                    started = true;
                    if (!wait_until([&]() { return stop_token.stop_requested(); })) {
                        throw std::runtime_error{"The job was not stopped."};
                    }
                    // What the job could still use when it stops.
                    provider_alive_after_stop = !lifetimes->app_config_provider_destroyed;
                    handler_alive_after_stop  = !lifetimes->message_handler_destroyed;
                    stopped                   = true;
                }
            )
            .start();
        REQUIRE(wait_until([&]() { return started.load(); }));
        // As at exit: the results of the jobs are not delivered any more.
        services.main_thread_dispatcher().close();
    }
    REQUIRE(stopped);
    CHECK(provider_alive_after_stop);
    CHECK(handler_alive_after_stop);
}
