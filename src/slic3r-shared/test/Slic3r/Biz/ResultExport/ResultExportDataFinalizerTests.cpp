#include "Slic3r/Biz/ResultExport/ResultExportDataFinalizer.hpp"

#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/libpgcode/LineView.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Log.hpp"
#include "Slic3r/TestUtils/ScopedThreadDispatcher.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <memory>
#include <optional>
#include <sstream>
#include <string>

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

#ifndef _WIN32
#include <csignal>
#include <sys/resource.h>
#endif

using namespace Slic3r::Biz;

namespace fs = boost::filesystem;

namespace {

struct FinalizeResult : public ResultExport::IResultExportBinarizeListener
{
    std::optional<fs::path> source_path;
    std::optional<std::string> error;

    void on_result_export_binarize_success(
        PhysicalPrinter::PhysicalPrinterConfig,
        PrintHost::PrintHostJobData data
    ) override
    {
        source_path = data.source_path;
    }

    void on_result_export_binarize_fail(const std::string& message) override
    {
        error = message;
    }
};

/**
 * @brief Sets the temporary folder, where the finalizer writes the result, for the lifetime of the
 * object.
 */
class ScopedTempDirOverride final
{
public:
    explicit ScopedTempDirOverride(const fs::path& path)
    {
        Slic3r::set_temp_dir(path);
    }

    ~ScopedTempDirOverride()
    {
        Slic3r::set_temp_dir({});
    }

    ScopedTempDirOverride(const ScopedTempDirOverride&)            = delete;
    ScopedTempDirOverride& operator=(const ScopedTempDirOverride&) = delete;
};

/**
 * @brief Runs the finalizer with an ASCII G-code and delivers its result.
 * @param before_finalize Called right before the finalizer writes the file.
 */
template <typename Function>
FinalizeResult finalize_gcode(std::string gcode, Function&& before_finalize)
{
    Slic3r::App::Platform::StdMainThreadDispatcher dispatcher;
    ResultExport::ResultExportDataFinalizer finalizer(dispatcher);
    const Tests::ScopedThreadDispatcher close_dispatcher(dispatcher);

    FinalizeResult result;
    finalizer.add_listener<ResultExport::IResultExportBinarizeListener>(&result);

    PrintHost::PrintHostJobData
        data{std::make_shared<const libpgcode::LineView>(std::move(gcode)), "result.gcode"};
    {
        const auto scope = before_finalize();
        // The finalizer joins its worker thread before it returns.
        finalizer.finalize(PhysicalPrinter::PhysicalPrinterConfig{}, std::move(data));
    }
    while (dispatcher.dispatch_enqueued()) {
    }

    finalizer.remove_listener<ResultExport::IResultExportBinarizeListener>(&result);
    return result;
}

struct NoLimit
{};

/**
 * @brief A G-code of 5000 bytes, longer than one block (4096 bytes) of a file stream.
 */
std::string make_gcode()
{
    std::string gcode;
    while (gcode.size() < 5000) {
        gcode += "; comment\n";
    }
    return gcode;
}

} // namespace

TEST_CASE("Result export finalizer writes the G-code", "[ResultExport]")
{
    const Tests::TestTempDir temp_dir;
    const ScopedTempDirOverride temp_dir_override(temp_dir.path());
    const std::string gcode = make_gcode();

    const FinalizeResult result = finalize_gcode(gcode, [] { return NoLimit{}; });

    REQUIRE_FALSE(result.error.has_value());
    REQUIRE(result.source_path.has_value());
    boost::nowide::ifstream written(result.source_path->string(), std::ios::binary);
    std::ostringstream content;
    content << written.rdbuf();
    CHECK(content.str() == gcode);
}

#ifndef _WIN32
TEST_CASE("Result export finalizer reports a failure to flush the G-code", "[ResultExport]")
{
    /**
     * @brief Limits the size of the files the process may write (as a full disk would), for the
     * lifetime of the object. Writing beyond the limit fails with EFBIG.
     */
    class ScopedFileSizeLimit final
    {
    public:
        explicit ScopedFileSizeLimit(const rlim_t limit)
        {
            m_original_handler = std::signal(SIGXFSZ, SIG_IGN);
            REQUIRE(getrlimit(RLIMIT_FSIZE, &m_original_limit) == 0);
            rlimit new_limit   = m_original_limit;
            new_limit.rlim_cur = limit;
            REQUIRE(setrlimit(RLIMIT_FSIZE, &new_limit) == 0);
        }

        ~ScopedFileSizeLimit()
        {
            setrlimit(RLIMIT_FSIZE, &m_original_limit);
            std::signal(SIGXFSZ, m_original_handler);
        }

        ScopedFileSizeLimit(const ScopedFileSizeLimit&)            = delete;
        ScopedFileSizeLimit& operator=(const ScopedFileSizeLimit&) = delete;

    private:
        rlimit m_original_limit{};
        void (*m_original_handler)(int){nullptr};
    };

    const Tests::TestTempDir temp_dir;
    const ScopedTempDirOverride temp_dir_override(temp_dir.path());

    // The G-code is written with one fwrite() call, which writes all complete blocks and keeps
    // the rest in the buffer of the stream. Writing that rest when the file is closed exceeds the
    // limit, as a disk getting full at the end of the export would.
    const FinalizeResult result =
        finalize_gcode(make_gcode(), [] { return std::make_unique<ScopedFileSizeLimit>(4096); });

    CHECK_FALSE(result.source_path.has_value());
    CHECK(result.error.has_value());
    // The partially written result does not stay in the temporary folder.
    CHECK(fs::is_empty(temp_dir.path()));
}
#endif

TEST_CASE("Result export finalizer reports a missing temporary folder", "[ResultExport]")
{
    const Tests::TestTempDir temp_dir;
    // For example removed while the application runs.
    const ScopedTempDirOverride temp_dir_override(temp_dir.path() / "missing");

    const FinalizeResult result = finalize_gcode(make_gcode(), [] { return NoLimit{}; });

    CHECK_FALSE(result.source_path.has_value());
    REQUIRE(result.error.has_value());
    CHECK(result.error->find("temporary folder") != std::string::npos);
    CHECK_FALSE(fs::exists(temp_dir.path() / "missing"));
}

#ifndef _WIN32
TEST_CASE(
    "Result export finalizer reports a temporary folder that is not a folder",
    "[ResultExport]"
)
{
    /**
     * @brief Sets the TMPDIR environment variable for the lifetime of the object.
     */
    class ScopedTmpDir final
    {
    public:
        explicit ScopedTmpDir(const fs::path& path)
        {
            if (const char* original = std::getenv("TMPDIR"); original != nullptr) {
                m_original = original;
            }
            REQUIRE(setenv("TMPDIR", path.c_str(), 1) == 0);
        }

        ~ScopedTmpDir()
        {
            if (m_original.has_value()) {
                setenv("TMPDIR", m_original->c_str(), 1);
            } else {
                unsetenv("TMPDIR");
            }
        }

        ScopedTmpDir(const ScopedTmpDir&)            = delete;
        ScopedTmpDir& operator=(const ScopedTmpDir&) = delete;

    private:
        std::optional<std::string> m_original;
    };

    const Tests::TestTempDir temp_dir;
    const fs::path not_a_folder = temp_dir.path() / "not_a_folder";
    boost::nowide::ofstream(not_a_folder.string()) << "a file";
    // The system temporary folder is used, the one named by TMPDIR.
    const ScopedTempDirOverride no_override({});

    const FinalizeResult result =
        finalize_gcode(make_gcode(), [&] { return std::make_unique<ScopedTmpDir>(not_a_folder); });

    CHECK_FALSE(result.source_path.has_value());
    CHECK(result.error.has_value());
}
#endif
