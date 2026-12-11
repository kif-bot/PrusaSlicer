#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/Network/HttpCurl.hpp"
#include "Slic3r/Biz/Network/StalledResolver.hpp"

#include <boost/asio.hpp>

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace Slic3r::Biz;
using Network::HttpCurl;
using Network::HttpRetryOpt;
using Network::IHttp;
using namespace std::chrono_literals;
namespace asio = boost::asio;
using asio::ip::tcp;

namespace {

using Clock = std::chrono::steady_clock;

// A stop ends the request within this time. The request checks its stop token every
// IHttp::STOP_CHECK_INTERVAL (0.1 s); the rest is a margin for a loaded machine.
constexpr double STOP_BOUND_SECONDS = 1.0;

static_assert(IHttp::STOP_CHECK_INTERVAL <= 100ms);

double seconds_between(Clock::time_point from, Clock::time_point to)
{
    return std::chrono::duration<double>(to - from).count();
}

std::string loopback_url(const std::string& scheme, unsigned short port)
{
    return scheme + "://127.0.0.1:" + std::to_string(port) + "/";
}

/**
 * @brief A listening socket that never accepts: the system completes the TCP handshake and nobody
 * answers. A request waits for the response, or for the TLS handshake over https.
 */
class SilentServer
{
public:
    unsigned short port() const
    {
        return m_acceptor.local_endpoint().port();
    }

private:
    asio::io_context m_io;
    tcp::acceptor m_acceptor{m_io, tcp::endpoint(asio::ip::address_v4::loopback(), 0)};
};

/**
 * @brief A listening socket with a full accept queue: the system answers no further connection
 * attempt, so a request waits in the connect, as with a host that drops the packets.
 */
class FullServer
{
public:
    FullServer()
    {
        m_acceptor.open(tcp::v4());
        m_acceptor.bind(tcp::endpoint(asio::ip::address_v4::loopback(), 0));
        m_acceptor.listen(0);
        const tcp::endpoint endpoint = m_acceptor.local_endpoint();
        // Connections the system queues for accept() complete at once. The first one that does
        // not complete shows that the queue is full.
        for (int i = 0; i < 16; ++i) {
            auto socket = std::make_unique<tcp::socket>(m_io);
            auto result = std::make_shared<std::optional<boost::system::error_code>>();
            socket->async_connect(
                endpoint,
                [result](const boost::system::error_code& error) { *result = error; }
            );
            m_io.restart();
            m_io.run_for(300ms);
            if (!result->has_value()) {
                m_full = true;
            } else if (result->value()) {
                // Refused: this system does not queue the connection.
                return;
            }
            m_fillers.push_back(std::move(socket));
            if (m_full) {
                return;
            }
        }
    }

    bool full() const
    {
        return m_full;
    }

    unsigned short port() const
    {
        return m_acceptor.local_endpoint().port();
    }

private:
    asio::io_context m_io;
    tcp::acceptor m_acceptor{m_io};
    std::vector<std::unique_ptr<tcp::socket>> m_fillers;
    bool m_full{false};
};

/**
 * @brief A port that refuses connections: a request fails at once with a transient error.
 */
unsigned short refused_port()
{
    asio::io_context io;
    tcp::acceptor acceptor{io, tcp::endpoint(asio::ip::address_v4::loopback(), 0)};
    return acceptor.local_endpoint().port();
}

/**
 * @brief Answers one request with a fixed response, on its own thread.
 */
class OneShotServer
{
public:
    explicit OneShotServer(std::string response) : m_response(std::move(response))
    {
        m_acceptor.async_accept(
            m_socket,
            [this](const boost::system::error_code& error)
            {
                if (!error) {
                    read_request();
                }
            }
        );
        m_thread = std::thread([this] { m_io.run(); });
    }

    ~OneShotServer()
    {
        m_io.stop();
        m_thread.join();
    }

    OneShotServer(const OneShotServer&)            = delete;
    OneShotServer& operator=(const OneShotServer&) = delete;

    unsigned short port() const
    {
        return m_port;
    }

private:
    void read_request()
    {
        asio::async_read_until(
            m_socket,
            m_request,
            "\r\n\r\n",
            [this](const boost::system::error_code& error, std::size_t)
            {
                if (error) {
                    return;
                }
                asio::async_write(
                    m_socket,
                    asio::buffer(m_response),
                    [this](const boost::system::error_code&, std::size_t)
                    {
                        boost::system::error_code ignored;
                        m_socket.shutdown(tcp::socket::shutdown_both, ignored);
                        m_socket.close(ignored);
                    }
                );
            }
        );
    }

    std::string m_response;
    asio::io_context m_io;
    tcp::acceptor m_acceptor{m_io, tcp::endpoint(asio::ip::address_v4::loopback(), 0)};
    unsigned short m_port{m_acceptor.local_endpoint().port()};
    tcp::socket m_socket{m_io};
    asio::streambuf m_request;
    std::thread m_thread;
};

/**
 * @brief What the callbacks of a request saw.
 */
struct Outcome
{
    std::mutex mutex;
    bool completed{false};
    bool failed{false};
    bool cancel_reported{false};
    std::string body;
    std::string error;
    unsigned http_status{0};
    std::string headers;
    std::string ip;
    std::vector<IHttp::Retry> retries;
};

/**
 * @brief Runs a real request on its own thread. A stop requested through stop() reaches the request
 * only through its stop token: the callbacks do not look at it, so a test sees the token alone.
 */
class StoppableRequest
{
public:
    explicit StoppableRequest(
        std::string url,
        HttpRetryOpt retry_opts                    = HttpRetryOpt::no_retry(),
        std::function<void(IHttp&)> configure      = {},
        std::function<void(bool& cancel)> on_retry = {}
    ) :
        m_http(IHttp::RequestMethod::Get, std::move(url), make_retry_fn(std::move(on_retry))),
        m_retry_opts(retry_opts)
    {
        m_http.stop_token(JThread::StopToken{m_stop_source});
        m_http.on_complete(
            [this](std::string body, unsigned http_status)
            {
                std::lock_guard lock(outcome.mutex);
                outcome.completed   = true;
                outcome.body        = std::move(body);
                outcome.http_status = http_status;
            }
        );
        m_http.on_error(
            [this](std::string body, std::string error, unsigned http_status)
            {
                std::lock_guard lock(outcome.mutex);
                outcome.failed      = true;
                outcome.body        = std::move(body);
                outcome.error       = std::move(error);
                outcome.http_status = http_status;
            }
        );
        // HttpCurl reports a cancelled request by one more call with `cancel` already set.
        m_http.on_progress(
            [this](IHttp::Progress, bool& cancel)
            {
                if (cancel) {
                    std::lock_guard lock(outcome.mutex);
                    outcome.cancel_reported = true;
                }
            }
        );
        m_http.on_headers_read(
            [this](const std::string& headers)
            {
                std::lock_guard lock(outcome.mutex);
                outcome.headers = headers;
            }
        );
        m_http.on_ip_resolve(
            [this](std::string ip)
            {
                std::lock_guard lock(outcome.mutex);
                outcome.ip = std::move(ip);
            }
        );
        if (configure) {
            configure(m_http);
        }
    }

    ~StoppableRequest()
    {
        if (m_done.valid()) {
            stop();
            m_done.wait();
        }
    }

    StoppableRequest(const StoppableRequest&)            = delete;
    StoppableRequest& operator=(const StoppableRequest&) = delete;

    void start()
    {
        m_done = std::async(
            std::launch::async,
            [this]
            {
                m_http.perform_sync(m_retry_opts);
                m_ended_at = Clock::now();
            }
        );
    }

    void stop()
    {
        if (!m_stop_source->exchange(true)) {
            m_stopped_at = Clock::now();
        }
    }

    // Runs the request on the calling thread.
    void perform()
    {
        m_http.perform_sync(m_retry_opts);
    }

    // Waits until the request ends, at most for the timeout.
    bool wait_end(std::chrono::seconds timeout) const
    {
        return m_done.wait_for(timeout) == std::future_status::ready;
    }

    // Seconds from the stop to the end of the request.
    double stop_latency() const
    {
        return seconds_between(m_stopped_at, m_ended_at);
    }

    Outcome outcome;

private:
    IHttp::RetryFn make_retry_fn(std::function<void(bool& cancel)> on_retry)
    {
        return [this, on_retry = std::move(on_retry)](IHttp::Retry retry, bool& cancel)
        {
            {
                std::lock_guard lock(outcome.mutex);
                outcome.retries.push_back(retry);
            }
            if (on_retry) {
                on_retry(cancel);
            }
        };
    }

    JThread::StopSource m_stop_source{std::make_unique<std::atomic<bool>>(false)};
    HttpCurl m_http;
    HttpRetryOpt m_retry_opts;
    std::future<void> m_done;
    Clock::time_point m_stopped_at;
    Clock::time_point m_ended_at;
};

// Stops a running request after the delay, and checks that it ends within the bound as a
// cancelled request.
void check_stop_ends_request(StoppableRequest& request, std::chrono::milliseconds stop_after)
{
    std::this_thread::sleep_for(stop_after);
    REQUIRE_FALSE(request.wait_end(0s));
    request.stop();
    REQUIRE(request.wait_end(30s));
    CHECK(request.stop_latency() < STOP_BOUND_SECONDS);
    CHECK(request.outcome.cancel_reported);
    CHECK_FALSE(request.outcome.failed);
    CHECK_FALSE(request.outcome.completed);
}

} // namespace

TEST_CASE("A request stopped while the host name resolves ends at once", "[HttpCurl][HttpStop]")
{
    if (!Tests::StalledResolverScope::supported()) {
        SKIP("The resolver test seam needs Linux with glibc.");
    }
    // Longer than the bound, so that a request which waits for the resolver fails the check.
    Tests::StalledResolverScope resolver{5s};
    StoppableRequest request{"http://" + std::string(Tests::STALLED_HOST) + ":8080/"};
    request.start();
    REQUIRE(resolver.wait_for_stall(10s));
    check_stop_ends_request(request, 0ms);
}

TEST_CASE("A request stopped while it connects ends at once", "[HttpCurl][HttpStop]")
{
    FullServer server;
    if (!server.full()) {
        SKIP("This system does not leave a connection to a full listen queue unanswered.");
    }
    StoppableRequest request{loopback_url("http", server.port())};
    request.start();
    check_stop_ends_request(request, 300ms);
}

TEST_CASE("A request stopped in the TLS handshake ends at once", "[HttpCurl][HttpStop]")
{
    SilentServer server;
    StoppableRequest request{loopback_url("https", server.port())};
    request.start();
    check_stop_ends_request(request, 300ms);
}

TEST_CASE("A request stopped while it waits for the response ends at once", "[HttpCurl][HttpStop]")
{
    SilentServer server;
    StoppableRequest request{loopback_url("http", server.port())};
    request.start();
    check_stop_ends_request(request, 300ms);
}

TEST_CASE(
    "A request stopped while it waits for the next retry ends at once",
    "[HttpCurl][HttpStop]"
)
{
    // The first attempt fails at once; the next one would come after 3 s.
    const HttpRetryOpt retry_opts{3000ms, 3000ms, 1};
    StoppableRequest request{loopback_url("http", refused_port()), retry_opts};
    request.start();
    // The retry callback is called before the first attempt, then in the wait for the next one.
    const auto deadline = Clock::now() + 10s;
    while (Clock::now() < deadline) {
        {
            std::lock_guard lock(request.outcome.mutex);
            if (!request.outcome.retries.empty() && !request.outcome.retries.back().just_tried) {
                break;
            }
        }
        std::this_thread::sleep_for(10ms);
    }
    {
        std::lock_guard lock(request.outcome.mutex);
        REQUIRE(request.outcome.retries.size() == 2);
        REQUIRE_FALSE(request.outcome.retries.back().just_tried);
    }
    check_stop_ends_request(request, 0ms);
    std::lock_guard lock(request.outcome.mutex);
    // No further attempt.
    CHECK(request.outcome.retries.size() == 2);
}

TEST_CASE("A request stopped before it starts makes no attempt", "[HttpCurl][HttpStop]")
{
    // A request to this server would complete.
    OneShotServer server{"HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\nok"};
    StoppableRequest request{loopback_url("http", server.port())};
    request.stop();
    request.perform();
    CHECK(request.outcome.cancel_reported);
    CHECK_FALSE(request.outcome.completed);
    CHECK_FALSE(request.outcome.failed);
}

TEST_CASE("A request completes with the body, the status and the headers", "[HttpCurl]")
{
    OneShotServer server{
        "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nX-Test: yes\r\nConnection: close\r\n\r\nhello"
    };
    StoppableRequest request{loopback_url("http", server.port())};
    request.perform();
    CHECK(request.outcome.completed);
    CHECK_FALSE(request.outcome.failed);
    CHECK_FALSE(request.outcome.cancel_reported);
    CHECK(request.outcome.body == "hello");
    CHECK(request.outcome.http_status == 200);
    CHECK(request.outcome.headers.find("X-Test: yes") != std::string::npos);
    CHECK(request.outcome.ip == "127.0.0.1");
    REQUIRE(request.outcome.retries.size() == 1);
    CHECK(request.outcome.retries.front().attempt == 1);
    CHECK(request.outcome.retries.front().just_tried);
}

TEST_CASE("A response with an error status calls the error callback", "[HttpCurl]")
{
    OneShotServer server{
        "HTTP/1.1 404 Not Found\r\nContent-Length: 4\r\nConnection: close\r\n\r\ngone"
    };
    StoppableRequest request{loopback_url("http", server.port())};
    request.perform();
    CHECK(request.outcome.failed);
    CHECK_FALSE(request.outcome.completed);
    CHECK_FALSE(request.outcome.cancel_reported);
    CHECK(request.outcome.error.empty());
    CHECK(request.outcome.http_status == 404);
    CHECK(request.outcome.body == "gone");
}

TEST_CASE("A request that exceeds its total timeout fails", "[HttpCurl]")
{
    SilentServer server;
    StoppableRequest request{
        loopback_url("http", server.port()),
        HttpRetryOpt::no_retry(),
        [](IHttp& http) { http.timeout_total(1); }
    };
    const auto started = Clock::now();
    request.perform();
    const double seconds = seconds_between(started, Clock::now());
    CHECK(request.outcome.failed);
    CHECK_FALSE(request.outcome.cancel_reported);
    CHECK(request.outcome.http_status == 0);
    CHECK(
        request.outcome.error.find("[Error " + std::to_string(CURLE_OPERATION_TIMEDOUT) + "]")
        != std::string::npos
    );
    CHECK(seconds >= 0.9);
    CHECK(seconds < 5.0);
}

TEST_CASE("A refused connection is retried, then fails", "[HttpCurl]")
{
    const HttpRetryOpt retry_opts{100ms, 200ms, 2};
    StoppableRequest request{loopback_url("http", refused_port()), retry_opts};
    request.perform();
    CHECK(request.outcome.failed);
    CHECK_FALSE(request.outcome.cancel_reported);
    CHECK(
        request.outcome.error.find("[Error " + std::to_string(CURLE_COULDNT_CONNECT) + "]")
        != std::string::npos
    );
    std::vector<size_t> attempts;
    for (const IHttp::Retry& retry : request.outcome.retries) {
        if (retry.just_tried) {
            attempts.push_back(retry.attempt);
        }
    }
    CHECK(attempts == std::vector<size_t>{1, 2, 3});
}

TEST_CASE("A request cancelled by its progress callback is reported as cancelled", "[HttpCurl]")
{
    SilentServer server;
    bool cancel_reported = false;
    StoppableRequest request{
        loopback_url("http", server.port()),
        HttpRetryOpt::no_retry(),
        [&cancel_reported](IHttp& http)
        {
            http.on_progress(
                [&cancel_reported](IHttp::Progress, bool& cancel)
                {
                    if (cancel) {
                        cancel_reported = true;
                    }
                    cancel = true;
                }
            );
        }
    };
    request.perform();
    CHECK(cancel_reported);
    CHECK_FALSE(request.outcome.failed);
    CHECK_FALSE(request.outcome.completed);
}

TEST_CASE("A request cancelled by its retry callback makes no attempt", "[HttpCurl]")
{
    OneShotServer server{"HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\nok"};
    StoppableRequest request{
        loopback_url("http", server.port()),
        HttpRetryOpt::no_retry(),
        {},
        [](bool& cancel) { cancel = true; }
    };
    request.perform();
    CHECK(request.outcome.cancel_reported);
    CHECK_FALSE(request.outcome.failed);
    CHECK_FALSE(request.outcome.completed);
}
