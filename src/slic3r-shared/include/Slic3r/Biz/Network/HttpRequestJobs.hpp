#pragma once

#include "Slic3r/Biz/Lifetime.hpp"
#include "Slic3r/Biz/Network/IHttp.hpp"

#include <functional>
#include <set>
#include <string>

namespace Slic3r::Biz::Network {

/**
 * @brief Runs the HTTP requests of an owner as jobs of the job manager of the platform services.
 *
 * A request runs on the thread of its job and uses only what start() got. Its response reaches
 * the owner on the main thread, and only while this object lives. Destroying it asks the running
 * requests to stop and does not wait for them.
 *
 * The HTTP layer can stop a request only in its progress and retry callbacks. Between retries it
 * calls the retry callback every second, and libcurl calls the progress callback about every
 * second once it is connected. It calls neither while it resolves the host and connects (libcurl
 * 8.21.0):
 * - a request stopped while it connects ends with the connection or with the connect timeout,
 *   10 s by default;
 * - a request stopped while the system resolves the host name ends only when the resolution
 *   does. The connect timeout does not limit that: with the glibc defaults an unreachable DNS
 *   server takes about 10 s, each further one as long again.
 * Its job keeps running that long, and destroying the job manager at exit joins it, so the exit
 * waits as well.
 *
 * A member of the owner, declared after everything the response callbacks use. All functions
 * must be called on the main thread.
 */
class HttpRequestJobs
{
public:
    struct Response
    {
        // True if the server answered with a success status.
        bool completed{false};
        // True if the request ended without an answer and without a failure: it was stopped, or
        // the progress or retry callback of the caller cancelled it. Callers ignore such a
        // response, as they did when they ran the request themselves.
        bool cancelled{false};
        std::string body;
        // Why the request failed. Empty if it completed or was cancelled, and may be empty on a
        // failure with an HTTP error status.
        std::string error;
        unsigned http_status{0};
    };

    using ConfigureFn  = std::function<void(IHttp&)>;
    using OnResponseFn = std::function<void(Response)>;

    /**
     * @param name_prefix The jobs are named "<prefix> #<number>".
     */
    explicit HttpRequestJobs(std::string name_prefix);
    ~HttpRequestJobs();

    HttpRequestJobs(const HttpRequestJobs&)            = delete;
    HttpRequestJobs& operator=(const HttpRequestJobs&) = delete;

    /**
     * @brief Starts a request in a new job.
     *
     * @param configure Sets the headers and the body on the request thread.
     * @param on_response Called on the main thread with the response, unless this object was
     *   destroyed before.
     * @param retry_fn, progress_fn Called on the request thread, after the stop of the job was
     *   checked.
     */
    void start(
        IHttp::RequestMethod method,
        std::string url,
        ConfigureFn configure,
        OnResponseFn on_response,
        IHttp::RetryFn retry_fn       = {},
        IHttp::ProgressFn progress_fn = {}
    );

private:
    std::string m_name_prefix;
    std::set<std::string> m_running_jobs;
    // Last: expires first when this object is destroyed.
    Lifetime m_lifetime;
};

} // namespace Slic3r::Biz::Network
