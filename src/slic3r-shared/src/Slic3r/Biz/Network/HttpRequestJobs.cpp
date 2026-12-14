#include "Slic3r/Biz/Network/HttpRequestJobs.hpp"

#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Log.hpp"

#include <fmt/format.h>

#include <exception>
#include <memory>
#include <utility>

namespace Slic3r::Biz::Network {

namespace {
std::string describe(const std::exception_ptr& exception)
{
    try {
        std::rethrow_exception(exception);
    } catch (const std::exception& e) {
        return e.what();
    } catch (...) {
        return "Unknown error";
    }
}
} // namespace

HttpRequestJobs::HttpRequestJobs(std::string name_prefix) : m_name_prefix(std::move(name_prefix)) {}

HttpRequestJobs::~HttpRequestJobs()
{
    // Without waiting: the requests use nothing of the owner, and m_lifetime drops their responses.
    Platform::PlatformServices& services = Platform::PlatformServices::instance();
    if (!services.has_job_manager()) {
        return;
    }
    for (const std::string& job_name : m_running_jobs) {
        services.job_manager().request_job_stop(job_name);
    }
}

void HttpRequestJobs::start(
    IHttp::RequestMethod method,
    std::string url,
    ConfigureFn configure,
    OnResponseFn on_response,
    IHttp::RetryFn retry_fn,
    IHttp::ProgressFn progress_fn
)
{
    using JThread::StopToken;

    // Unique in the job manager, also among several owners with the same prefix: a job of the
    // same name would be replaced.
    static size_t job_count    = 0;
    const std::string job_name = fmt::format("{} #{}", m_name_prefix, ++job_count);
    m_running_jobs.insert(job_name);
    const Lifetime::Token alive = m_lifetime.token();

    Platform::PlatformServices::instance()
        .job_manager()
        .create_job(
            job_name,
            [method,
             url         = std::move(url),
             configure   = std::move(configure),
             retry_fn    = std::move(retry_fn),
             progress_fn = std::move(progress_fn)](StopToken stop_token) -> Response
            {
                Response response;
                bool failed = false;
                std::unique_ptr<IHttp> http = IHttp::create(
                    method,
                    url,
                    [&retry_fn, stop_token](IHttp::Retry retry, bool& cancel)
                    {
                        if (stop_token.stop_requested()) {
                            cancel = true;
                            return;
                        }
                        if (retry_fn) {
                            retry_fn(retry, cancel);
                        }
                    }
                );
                http->stop_token(stop_token);
                if (configure) {
                    configure(*http);
                }
                http->on_complete(
                    [&response](std::string body, unsigned http_status)
                    {
                        response.completed   = true;
                        response.body        = std::move(body);
                        response.http_status = http_status;
                    }
                );
                http->on_error(
                    [&response, &failed](std::string body, std::string error, unsigned http_status)
                    {
                        failed               = true;
                        response.body        = std::move(body);
                        response.error       = std::move(error);
                        response.http_status = http_status;
                    }
                );
                http->on_progress(
                    [&progress_fn, stop_token](IHttp::Progress progress, bool& cancel)
                    {
                        if (stop_token.stop_requested()) {
                            cancel = true;
                            return;
                        }
                        if (progress_fn) {
                            progress_fn(progress, cancel);
                        }
                    }
                );
                http->perform_sync(HttpRetryOpt::default_retry());
                // The HTTP layer calls neither on_complete nor on_error for a cancelled request.
                response.cancelled = !response.completed && !failed;
                return response;
            }
        )
        .on_result(
            [this, alive, job_name, on_response](Response response)
            {
                if (alive.expired()) {
                    return;
                }
                m_running_jobs.erase(job_name);
                if (on_response) {
                    on_response(std::move(response));
                }
            }
        )
        .on_exception(
            [this, alive, job_name, on_response](const std::exception_ptr& exception)
            {
                if (alive.expired()) {
                    return;
                }
                m_running_jobs.erase(job_name);
                Response response;
                response.error = describe(exception);
                SPDLOG_ERROR("HTTP request {} failed: {}", job_name, response.error);
                if (on_response) {
                    on_response(std::move(response));
                }
            }
        )
        .start();
}

} // namespace Slic3r::Biz::Network
