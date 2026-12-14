#include <catch2/catch_test_macros.hpp>

#include <Slic3r/App/Platform/StdMainThreadDispatcher.hpp>
#include <Slic3r/Biz/FileDownloader/FileDownloaderJob.hpp>
#include <Slic3r/Biz/Network/HttpCurl.hpp>
#include <Slic3r/Biz/Network/HttpFactory.hpp>
#include <Slic3r/Biz/Network/MockHttp.hpp>
#include <Slic3r/Biz/Network/MockHttpFactory.hpp>
#include <Slic3r/Biz/Network/StalledResolver.hpp>
#include <Slic3r/Biz/Platform/PlatformServices.hpp>
#include <Slic3r/TestUtils/JobManagerScope.hpp>
#include <Slic3r/TestUtils/TestTempDir.hpp>

#include <boost/filesystem/operations.hpp>

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

using namespace Slic3r::Biz::FileDownloader;
using namespace Slic3r::Biz;

TEST_CASE("sanitize_filename keeps plain names")
{
    CHECK(sanitize_filename("model.3mf") == "model.3mf");
    CHECK(sanitize_filename(".hidden.stl") == ".hidden.stl");
    CHECK(sanitize_filename("\xc5\xa1koda.3mf") == "\xc5\xa1koda.3mf");
}

TEST_CASE("sanitize_filename strips path components")
{
    CHECK(sanitize_filename("../../evil.txt") == "evil.txt");
    CHECK(sanitize_filename("..\\..\\AppData\\evil.bat") == "evil.bat");
    CHECK(sanitize_filename("/etc/passwd") == "passwd");
    CHECK(sanitize_filename("C:\\Windows\\evil.dll") == "evil.dll");
    CHECK(sanitize_filename("\\\\server\\share\\evil.3mf") == "evil.3mf");
}

TEST_CASE("sanitize_filename removes colons and control characters")
{
    CHECK(sanitize_filename("C:evil.3mf") == "Cevil.3mf");
    CHECK(sanitize_filename("file.3mf:stream") == "file.3mfstream");
    CHECK(sanitize_filename("na\r\nme.3mf") == "name.3mf");
}

TEST_CASE("sanitize_filename rejects names without a usable file name")
{
    CHECK(sanitize_filename("").empty());
    CHECK(sanitize_filename(".").empty());
    CHECK(sanitize_filename("..").empty());
    CHECK(sanitize_filename("...").empty());
    CHECK(sanitize_filename(".. ").empty());
    CHECK(sanitize_filename("dir/").empty());
    CHECK(sanitize_filename("dir/..").empty());
}

TEST_CASE("sanitize_filename prefixes Windows reserved device names")
{
    CHECK(sanitize_filename("COM3.gcode") == "_COM3.gcode");
    CHECK(sanitize_filename("com3.gcode") == "_com3.gcode");
    CHECK(sanitize_filename("nul") == "_nul");
    CHECK(sanitize_filename("NUL .txt") == "_NUL .txt");
    CHECK(sanitize_filename("Nul.tar.gz") == "_Nul.tar.gz");
    CHECK(sanitize_filename("conin$.3mf") == "_conin$.3mf");
    CHECK(sanitize_filename("LPT\xC2\xB9.stl") == "_LPT\xC2\xB9.stl");
    CHECK(sanitize_filename("COM10.gcode") == "COM10.gcode");
    CHECK(sanitize_filename("CONSOLE.stl") == "CONSOLE.stl");
    CHECK(sanitize_filename(".NUL") == ".NUL");
}

// A stopped job must not start a transfer: libcurl calls no progress callback while it connects,
// so the stop would only come with the connection or the connect timeout. The HTTP layer asks the
// retry callback before it starts, as HttpCurl::perform_sync() does.
TEST_CASE("A stopped download does not start its transfer", "[FileDownloader]")
{
    Tests::TestTempDir dest_folder;
    Slic3r::App::Platform::StdMainThreadDispatcher dispatcher;
    bool transfer_started{false};
    std::vector<std::unique_ptr<trompeloeil::expectation>> expectations;
    Network::configure_http_factory_with_mock();
    Network::MockHttpProvider::get().set_create_fn(
        [&](Network::IHttp::RequestMethod method,
            const std::string& url,
            Network::IHttp::RetryFn retry_fn)
        {
            auto http = std::make_unique<Network::MockHttp>(method, url, std::move(retry_fn));
            expectations.push_back(NAMED_ALLOW_CALL(*http, size_limit_mock(trompeloeil::_)));
            expectations.push_back(NAMED_ALLOW_CALL(*http, restrict_redirects_mock(trompeloeil::_)));
            expectations.push_back(NAMED_ALLOW_CALL(*http, set_range_mock(trompeloeil::_)));
            http->set_perform_override_fn(
                [&](Network::MockHttp* performed, const Network::HttpRetryOpt&)
                {
                    if (performed->invoke_retry()) {
                        // HttpCurl reports a cancelled request through the progress callback.
                        performed->invoke_progress(0, 0);
                        return;
                    }
                    transfer_started = true;
                    performed->invoke_complete("model", 200);
                }
            );
            return http;
        }
    );

    JThread::StopSource stop_source{std::make_unique<std::atomic<bool>>(true)};
    FileDownloaderJobInput input;
    input.file_name = "model.3mf";
    input.file_url  = "https://example.com/model.3mf";
    FileDownloaderJobData data{std::move(input), 1, dest_folder.path(), 0.0, 1.0, 1, nullptr};
    Platform::JobManager::ProgressTracker progress{
        dispatcher, [](Platform::JobManager::Progress) {}
    };
    // As the job manager does before it runs a job.
    progress.set_status_unsafe(Slic3r::Domain::JobStatus::Started);

    CHECK_THROWS_AS(
        perform_job(JThread::StopToken{stop_source}, dispatcher, progress, std::move(data)),
        FileDownloadFailed
    );
    CHECK_FALSE(transfer_started);
    // Neither the file nor its temporary file is left.
    CHECK(boost::filesystem::is_empty(dest_folder.path()));

    Network::MockHttpProvider::get().set_create_fn(nullptr);
    dispatcher.close();
}

// At exit the job manager stops and joins every job (cancel_all_jobs()). A download whose host
// name does not resolve, e.g. because the DNS server is unreachable, must not hold the exit until
// the system resolver gives up.
TEST_CASE(
    "A download job is stopped at once while its host name resolves",
    "[FileDownloader][HttpStop]"
)
{
    using namespace std::chrono_literals;
    if (!Tests::StalledResolverScope::supported()) {
        SKIP("The resolver test seam needs Linux with glibc.");
    }
    Tests::TestTempDir dest_folder;
    Slic3r::App::Platform::StdMainThreadDispatcher dispatcher;
    Tests::JobManagerScope job_manager_scope{dispatcher};
    // Real requests, not the mock.
    Network::HttpFactory::instance().set_create_fn(Network::HttpCurl::creator({}));

    struct HttpFactoryReset
    {
        ~HttpFactoryReset()
        {
            Network::HttpFactory::instance().set_create_fn(nullptr);
        }
    } http_factory_reset;

    // Stalls longer than the bound below.
    Tests::StalledResolverScope resolver{5s};

    FileDownloaderJobInput input;
    input.file_name = "model.3mf";
    input.file_url  = "http://" + std::string(Tests::STALLED_HOST) + "/model.3mf";
    FileDownloaderJobData data{std::move(input), 1, dest_folder.path(), 0.0, 1.0, 1, nullptr};
    Platform::JobManager::JobManager& job_manager =
        Platform::PlatformServices::instance().job_manager();
    job_manager.create_job("file_download1", perform_job, std::move(data))
        .on_result([](FileDownloaderJobData) {})
        .on_exception([](const std::exception_ptr&) {})
        .start();
    REQUIRE(resolver.wait_for_stall(10s));

    const auto stopping = std::chrono::steady_clock::now();
    job_manager.cancel_all_jobs();
    const double seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - stopping).count();
    CHECK(seconds < 1.0);

    dispatcher.dispatch_enqueued();
    dispatcher.close();
}
