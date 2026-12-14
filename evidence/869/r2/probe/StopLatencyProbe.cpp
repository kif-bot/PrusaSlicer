// Evidence probe for #869, not part of the repository. Measures how long a real request takes to
// end after a stop, per phase. "callbacks": the stop reaches the request only through its retry and
// progress callbacks (the only way on the base). "token": through IHttp::stop_token() (the head).
// Also: progress callback rates, and the threads and the time of sequential requests by host name.
#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/Network/HttpCurl.hpp"
#include "Slic3r/Biz/Network/StalledResolver.hpp"

#include <boost/asio.hpp>
#include <boost/filesystem.hpp>
#include <jthread/JThread.hpp>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <future>
#include <memory>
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
using Clock = std::chrono::steady_clock;

namespace {

struct Silent
{
    asio::io_context io;
    tcp::acceptor acceptor{io, tcp::endpoint(asio::ip::address_v4::loopback(), 0)};
};

struct Full
{
    asio::io_context io;
    tcp::acceptor acceptor{io};
    std::vector<std::unique_ptr<tcp::socket>> fillers;
    bool full{false};
    Full()
    {
        acceptor.open(tcp::v4());
        acceptor.bind(tcp::endpoint(asio::ip::address_v4::loopback(), 0));
        acceptor.listen(0);
        for (int i = 0; i < 16 && !full; ++i) {
            auto s = std::make_unique<tcp::socket>(io);
            auto r = std::make_shared<std::optional<boost::system::error_code>>();
            s->async_connect(acceptor.local_endpoint(), [r](const boost::system::error_code& e) { *r = e; });
            io.restart();
            io.run_for(300ms);
            if (!r->has_value()) full = true;
            else if (r->value()) break;
            fillers.push_back(std::move(s));
        }
    }
};

unsigned short refused()
{
    asio::io_context io;
    tcp::acceptor a{io, tcp::endpoint(asio::ip::address_v4::loopback(), 0)};
    return a.local_endpoint().port();
}

enum class Mode { Callbacks, Token };

// Starts the request, calls `ready` until it returns true (or the delay passes), stops, measures.
double measure(const std::string& url, Mode mode, HttpRetryOpt opts, std::function<bool(const std::vector<IHttp::Retry>&)> ready)
{
    JThread::StopSource source{std::make_unique<std::atomic<bool>>(false)};
    JThread::StopToken token{source};
    std::mutex m;
    std::vector<IHttp::Retry> retries;
    Clock::time_point ended;
    // The request object lives on the request thread, as in a job: the time includes its
    // destruction, which a job's thread waits for as well.
    auto done = std::async(std::launch::async, [&] {
        {
            HttpCurl http(IHttp::RequestMethod::Get, std::string(url), [&, token, mode](IHttp::Retry r, bool& cancel) {
                { std::lock_guard l(m); retries.push_back(r); }
                if (mode == Mode::Callbacks && token.stop_requested()) cancel = true;
            });
            http.on_progress([token, mode](IHttp::Progress, bool& cancel) {
                if (mode == Mode::Callbacks && token.stop_requested()) cancel = true;
            });
#ifdef PROBE_HAS_STOP_TOKEN
            if (mode == Mode::Token) http.stop_token(token);
#endif
            http.perform_sync(opts);
        }
        ended = Clock::now();
    });
    const auto deadline = Clock::now() + 10s;
    while (Clock::now() < deadline) {
        { std::lock_guard l(m); if (ready(retries)) break; }
        std::this_thread::sleep_for(5ms);
    }
    const auto stopped = Clock::now();
    source->store(true);
    done.wait();
    return std::chrono::duration<double>(ended - stopped).count();
}

// Progress callback calls per second while the request waits for a response that never comes.
double idle_progress_rate()
{
    Silent sv;
    std::atomic<int> calls{0};
    HttpCurl http(IHttp::RequestMethod::Get, "http://127.0.0.1:" + std::to_string(sv.acceptor.local_endpoint().port()) + "/", [](IHttp::Retry, bool&) {});
    http.timeout_total(4);
    http.on_progress([&calls](IHttp::Progress, bool& cancel) { if (!cancel) ++calls; });
    http.perform_sync(HttpRetryOpt::no_retry());
    return calls / 4.0;
}

// Progress callback calls per second while the resolver stalls for the whole request (4 s).
double resolving_progress_rate()
{
    Tests::StalledResolverScope resolver{10s};
    std::atomic<int> calls{0};
    HttpCurl http(IHttp::RequestMethod::Get, "http://" + std::string(Tests::STALLED_HOST) + "/", [](IHttp::Retry, bool&) {});
    http.timeout_total(4);
    http.on_progress([&calls](IHttp::Progress, bool& cancel) { if (!cancel) ++calls; });
    http.perform_sync(HttpRetryOpt::no_retry());
    return calls / 4.0;
}

std::size_t threads()
{
    std::size_t n = 0;
    for (boost::filesystem::directory_iterator it{"/proc/self/task"}, end; it != end; ++it) ++n;
    return n;
}

// Answers every request with "200 ok", on its own thread.
struct Responder
{
    asio::io_context io;
    tcp::acceptor acceptor{io, tcp::endpoint(asio::ip::address_v4::loopback(), 0)};
    std::thread thread;
    Responder() { accept(); thread = std::thread([this] { io.run(); }); }
    ~Responder() { io.stop(); thread.join(); }
    void accept()
    {
        auto socket = std::make_shared<tcp::socket>(io);
        acceptor.async_accept(*socket, [this, socket](const boost::system::error_code& e) {
            if (e) return;
            auto buffer = std::make_shared<asio::streambuf>();
            asio::async_read_until(*socket, *buffer, "\r\n\r\n", [socket, buffer](const boost::system::error_code& e, std::size_t) {
                if (e) return;
                static const std::string response = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\nok";
                asio::async_write(*socket, asio::buffer(response), [socket](const boost::system::error_code&, std::size_t) {
                    boost::system::error_code ignored;
                    socket->shutdown(tcp::socket::shutdown_both, ignored);
                    socket->close(ignored);
                });
            });
            accept();
        });
    }
};

// 20 sequential requests to a host name that the (seam) resolver answers at once.
void sequential_requests_by_name()
{
    Responder responder;
    const std::string url = "http://" + std::string(Tests::LOOPBACK_HOST) + ":" + std::to_string(responder.acceptor.local_endpoint().port()) + "/";
    // One request first, so that one-time initialisations do not count.
    { HttpCurl http(IHttp::RequestMethod::Get, std::string(url), [](IHttp::Retry, bool&) {}); http.perform_sync(); }
    std::this_thread::sleep_for(3s);
    const std::size_t before = threads();
    int completed = 0;
    const auto start = Clock::now();
    for (int i = 0; i < 20; ++i) {
        HttpCurl http(IHttp::RequestMethod::Get, std::string(url), [](IHttp::Retry, bool&) {});
        http.on_complete([&completed](std::string, unsigned) { ++completed; });
        http.perform_sync();
    }
    const double ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count() / 20;
    const std::size_t right_after = threads();
    std::this_thread::sleep_for(3s);
    const std::size_t later = threads();
    std::printf("PROBE 20 sequential requests by host name: %d completed, %.2f ms per request; threads of the process: %zu before, %zu right after, %zu 3 s later\n", completed, ms, before, right_after, later);
}

void run_all(Mode mode, const char* name)
{
    const auto after = [](std::chrono::milliseconds d) {
        auto start = Clock::now();
        return [start, d](const std::vector<IHttp::Retry>&) { return Clock::now() - start >= d; };
    };
    if (Tests::StalledResolverScope::supported()) {
        Tests::StalledResolverScope resolver{15s};
        double s = measure("http://" + std::string(Tests::STALLED_HOST) + "/", mode, HttpRetryOpt::no_retry(),
            [&resolver](const std::vector<IHttp::Retry>&) { return resolver.stalled_count() > 0; });
        std::printf("PROBE resolving (resolver stalls 15 s), stop via %s: request ended (object destroyed) %.3f s after the stop\n", name, s);
    }
    {
        Full f;
        if (f.full) {
            double s = measure("http://127.0.0.1:" + std::to_string(f.acceptor.local_endpoint().port()) + "/", mode, HttpRetryOpt::no_retry(), after(300ms));
            std::printf("PROBE connecting (full listen queue), stop via %s: request ended (object destroyed) %.3f s after the stop\n", name, s);
        }
    }
    {
        Silent sv;
        double s = measure("https://127.0.0.1:" + std::to_string(sv.acceptor.local_endpoint().port()) + "/", mode, HttpRetryOpt::no_retry(), after(300ms));
        std::printf("PROBE TLS handshake (server never answers), stop via %s: request ended (object destroyed) %.3f s after the stop\n", name, s);
    }
    {
        Silent sv;
        double s = measure("http://127.0.0.1:" + std::to_string(sv.acceptor.local_endpoint().port()) + "/", mode, HttpRetryOpt::no_retry(), after(300ms));
        std::printf("PROBE waiting for the response (server never answers), stop via %s: request ended (object destroyed) %.3f s after the stop\n", name, s);
    }
    {
        // Stop right after the retry callback of the back-off, the worst moment for a callback stop.
        double s = measure("http://127.0.0.1:" + std::to_string(refused()) + "/", mode, HttpRetryOpt{3000ms, 3000ms, 1},
            [](const std::vector<IHttp::Retry>& r) { return !r.empty() && !r.back().just_tried; });
        std::printf("PROBE retry back-off (next attempt in 3 s), stop via %s: request ended (object destroyed) %.3f s after the stop\n", name, s);
    }
    std::fflush(stdout);
}

} // namespace

TEST_CASE("probe 869: stop latency per phase", "[.][probe869]")
{
    std::printf("PROBE idle progress callback: %.1f calls per second while waiting 4 s for a response\n", idle_progress_rate());
    if (Tests::StalledResolverScope::supported()) {
        std::printf("PROBE resolving progress callback: %.1f calls per second while the resolver stalls for 4 s\n", resolving_progress_rate());
        sequential_requests_by_name();
    }
    run_all(Mode::Callbacks, "the callbacks");
#ifdef PROBE_HAS_STOP_TOKEN
    run_all(Mode::Token, "the stop token");
#endif
}
