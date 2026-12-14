#pragma once

#include "Slic3r/App/Lua/GCodePostProcessorRunner.hpp"

#include <memory>
#include <string>
#include <vector>

#include <boost/filesystem/path.hpp>
#include <tl/expected.hpp>

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App {
struct MiscParams;
} // namespace Slic3r::App

namespace Slic3r::App::Lua {
class PostProcessPlanResolver;
} // namespace Slic3r::App::Lua

namespace Slic3r::App::CLI {

/**
 * @brief The G-code post-processors of a run of the command line, as scan_post_processors() found
 * them.
 */
struct ScannedPostProcessors
{
    std::shared_ptr<Lua::PostProcessPlanResolver> resolver;
    /** Problems of the bundles given by --plugin-dir, printed as warnings. */
    std::vector<std::string> warnings;
};

/**
 * @brief Scans the plugin bundles of a run (spec E06, 10): the directories given by --plugin-dir
 * first, in their order, each a directory of bundles or a bundle itself; then the bundles shipped
 * with the application and those the user installed, as the desktop app scans them.
 *
 * The first copy of a bundle that is scanned is used: a bundle given by --plugin-dir is used
 * instead of an installed copy of it, also of a newer version. The bundles given by --plugin-dir
 * are not verified (developer directories) and are not installed.
 */
ScannedPostProcessors scan_post_processors(const std::vector<std::string>& plugin_dirs);

/**
 * @brief The limits of the post-processors of a run (spec E06, 8.2): the value given on the
 * command line, otherwise the preference. A negative value is the default, 0 means unlimited.
 */
Lua::GCodePostProcessorLimits post_processor_limits(const MiscParams& misc);

/**
 * @brief The entries of a list of post-processors given on the command line (D21) as the
 * configuration stores them: a JSON entry as it is (an invalid one fails the bed, D20), the short
 * form `<bundle id>.<plugin id>[@<version>]` as an enabled entry without parameters. Without a
 * version, the version of the installed bundle is taken.
 *
 * @return The entries, or the error: a short form that cannot be read, or one without a version of
 * a post-processor that is not installed.
 */
tl::expected<std::vector<std::string>, std::string> expand_post_processor_entries(
    const std::vector<std::string>& entries,
    const Lua::PostProcessPlanResolver& resolver
);

/**
 * @brief Decides where a bed goes when the `on_export` entry points of its post-processors renamed
 * its output file (spec E06, 7.6, name rules of the CLI).
 *
 * A file named by --output is written as it is, the rename only gives a warning. Otherwise (no
 * --output, or a directory) the renamed file is written, unless it is the output of another bed of
 * the run (written or still to write): the bed then fails. An existing file is overwritten, as any
 * output of the command line.
 *
 * @param planned The file the bed was to be written into.
 * @param renamed The file named by the post-processors, in the directory of @p planned.
 * @param named_by_output @p planned is the file named by --output.
 * @param other_outputs The output files of the other beds of the run.
 * @param warnings The warnings are appended to it.
 * @return The file to write, or why the bed fails.
 */
tl::expected<boost::filesystem::path, std::string> decide_renamed_output(
    const boost::filesystem::path& planned,
    const boost::filesystem::path& renamed,
    bool named_by_output,
    const std::vector<boost::filesystem::path>& other_outputs,
    std::vector<std::string>& warnings
);

/**
 * @brief Connects the G-code post-processors to the slicing and to the export of a run of the
 * command line, as Lua::PostProcessPlugins does in the desktop app: the plans of the beds are
 * resolved against the scanned plugins, the chains run in the slicing and the `on_export` entry
 * points before each exported file is written.
 */
class CLIPostProcessing final
{
public:
    CLIPostProcessing(Biz::ProjectInteractor& project_interactor, const MiscParams& misc);
    ~CLIPostProcessing();

    CLIPostProcessing(const CLIPostProcessing&)            = delete;
    CLIPostProcessing& operator=(const CLIPostProcessing&) = delete;
    CLIPostProcessing(CLIPostProcessing&&)                 = delete;
    CLIPostProcessing& operator=(CLIPostProcessing&&)      = delete;

    const Lua::PostProcessPlanResolver& resolver() const;

    /** Problems of the bundles given by --plugin-dir, see ScannedPostProcessors. */
    const std::vector<std::string>& warnings() const;

private:
    Biz::ProjectInteractor& m_project_interactor;
    ScannedPostProcessors m_scanned;
    std::shared_ptr<Lua::GCodePostProcessorRunner> m_runner;
};

} // namespace Slic3r::App::CLI
