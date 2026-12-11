#include "Slic3r/App/CLI/CLIPostProcessing.hpp"

#include "Slic3r/App/CLI/OutputFileReservations.hpp"

#include "Slic3r/App/AppConfig.hpp"
#include "Slic3r/App/AppServices.hpp"
#include "Slic3r/App/Init.hpp"
#include "Slic3r/App/Lua/PluginBundle.hpp"
#include "Slic3r/App/Lua/PluginRegistry.hpp"
#include "Slic3r/App/Lua/PostProcessPlanResolver.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Domain/PostProcessorEntry.hpp"

#include <algorithm>
#include <exception>
#include <optional>
#include <string>

#include <boost/filesystem/directory.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>
#include <fmt/format.h>

namespace Slic3r::App::CLI {

namespace fs = boost::filesystem;

namespace {

/**
 * @return The bundle directories of a directory given by --plugin-dir: the directory itself when
 * it is a bundle, otherwise its subdirectories which are bundles.
 */
std::vector<std::string> given_bundle_dirs(const std::string& plugin_dir)
{
    if (Lua::PluginBundle::is_plugin_bundle_dir(plugin_dir)) {
        return {plugin_dir};
    }
    std::vector<std::string> result;
    boost::system::error_code ec;
    for (fs::directory_iterator it{fs::path{plugin_dir}, ec}, end; !ec && it != end;
         it.increment(ec))
    {
        const std::string path{it->path().string()};
        if (fs::is_directory(it->path(), ec) && Lua::PluginBundle::is_plugin_bundle_dir(path)) {
            result.push_back(path);
        }
        ec.clear();
    }
    return result;
}

/**
 * @return The problems of the bundles given by --plugin-dir after the scan of the registry.
 */
std::vector<std::string> given_bundle_warnings(
    const std::vector<std::string>& plugin_dirs,
    const Lua::PluginRegistry& registry
)
{
    std::vector<std::string> warnings;
    std::vector<fs::path> given_paths;
    std::vector<std::string> used_given;
    for (const std::string& plugin_dir : plugin_dirs) {
        const std::vector<std::string> bundle_dirs{given_bundle_dirs(plugin_dir)};
        if (bundle_dirs.empty()) {
            warnings.push_back(
                fmt::format("No plugin bundle was found in the plugin directory {}.", plugin_dir)
            );
        }
        given_paths.insert(given_paths.end(), bundle_dirs.begin(), bundle_dirs.end());
        for (const std::string& bundle_dir : bundle_dirs) {
            const auto bundle = std::ranges::find_if(
                registry.plugin_bundles(),
                [&bundle_dir](const Lua::PluginBundle& candidate)
                { return fs::path{candidate.path()} == fs::path{bundle_dir}; }
            );
            if (bundle == registry.plugin_bundles().end()) {
                warnings.push_back(
                    fmt::format(
                        "The plugin bundle {} was not loaded: its manifest cannot be read, or it does "
                        "not support this version of PrusaSlicer (see the log, --loglevel 3).",
                        bundle_dir
                    )
                );
            } else if (!bundle->load_error().empty()) {
                warnings.push_back(
                    fmt::format(
                        "The plugin bundle {} was not loaded: {}",
                        bundle_dir,
                        bundle->load_error()
                    )
                );
            } else if (!bundle->shadowed_by().empty()) {
                warnings.push_back(
                    fmt::format(
                        "The plugin bundle {} is not used, {} of the same bundle is used instead.",
                        bundle_dir,
                        bundle->shadowed_by()
                    )
                );
            } else {
                used_given.push_back(bundle_dir);
            }
        }
    }
    // An installed or shipped copy of a bundle given by --plugin-dir is not used, whatever its
    // version (D28).
    for (const std::string& bundle_dir : used_given) {
        const Lua::PluginBundle& given = *std::ranges::find_if(
            registry.plugin_bundles(),
            [&bundle_dir](const Lua::PluginBundle& candidate)
            { return fs::path{candidate.path()} == fs::path{bundle_dir}; }
        );
        for (const Lua::PluginBundle& other : registry.plugin_bundles()) {
            if (other.meta().id == given.meta().id
                && std::ranges::find(given_paths, fs::path{other.path()}) == given_paths.end())
            {
                warnings.push_back(
                    fmt::format(
                        "The plugin bundle {} {} is not used, {} {} given by --plugin-dir is used "
                        "instead.",
                        other.path(),
                        other.meta().version.to_string(),
                        bundle_dir,
                        given.meta().version.to_string()
                    )
                );
            }
        }
    }
    return warnings;
}

int limit_preference(const std::optional<int>& given, const std::string_view preference)
{
    if (given.has_value()) {
        return *given;
    }
    return AppServices::instance().app_config().get<int>(std::string{preference});
}

} // namespace

ScannedPostProcessors scan_post_processors(const std::vector<std::string>& plugin_dirs)
{
    Lua::PluginRegistry registry;
    std::vector<std::string> scan_warnings;
    // A directory that cannot be read gives a warning, the other bundles are still used.
    const auto scan = [&scan_warnings](const std::string& dir, const auto& scan_dir)
    {
        try {
            scan_dir();
        } catch (const std::exception& e) {
            scan_warnings.push_back(
                fmt::format("The plugin directory {} cannot be read: {}", dir, e.what())
            );
        }
    };
    for (const std::string& plugin_dir : plugin_dirs) {
        scan(
            plugin_dir,
            [&registry, &plugin_dir]
            {
                if (Lua::PluginBundle::is_plugin_bundle_dir(plugin_dir)) {
                    registry.scan_bundle(plugin_dir, false);
                } else {
                    registry.scan(plugin_dir, false);
                }
            }
        );
    }
    // As the desktop app scans them (PlaterRenderModule).
    const std::string shipped_dir{resources_dir() + "/lua"};
    scan(shipped_dir, [&registry, &shipped_dir] { registry.scan(shipped_dir, true); });
    const std::string installed_dir{data_dir() + "/lua"};
    scan(installed_dir, [&registry, &installed_dir] { registry.scan(installed_dir, false); });

    ScannedPostProcessors result{
        .resolver = std::make_shared<Lua::PostProcessPlanResolver>(),
        .warnings = given_bundle_warnings(plugin_dirs, registry),
    };
    result.warnings.insert(result.warnings.end(), scan_warnings.begin(), scan_warnings.end());
    result.resolver->update(registry);
    return result;
}

Lua::GCodePostProcessorLimits post_processor_limits(const MiscParams& misc)
{
    return Lua::limits_from_preferences(
        limit_preference(misc.post_process_timeout, Lua::PROCESS_TIMEOUT_PREFERENCE),
        limit_preference(misc.post_process_memory_limit, Lua::MEMORY_LIMIT_PREFERENCE),
        limit_preference(misc.post_process_output_limit, Lua::OUTPUT_LIMIT_PREFERENCE),
        limit_preference(misc.post_process_export_timeout, Lua::EXPORT_TIMEOUT_PREFERENCE)
    );
}

tl::expected<std::vector<std::string>, std::string> expand_post_processor_entries(
    const std::vector<std::string>& entries,
    const Lua::PostProcessPlanResolver& resolver
)
{
    std::vector<std::string> result;
    result.reserve(entries.size());
    for (const std::string& entry : entries) {
        if (Domain::is_post_processor_json_text(entry)) {
            // Kept as it is, also when it is not a valid entry (D20).
            result.push_back(entry);
            continue;
        }
        const tl::expected<Domain::PostProcessorShorthand, std::string> shorthand{
            Domain::PostProcessorShorthand::parse(entry)
        };
        if (!shorthand.has_value()) {
            return tl::unexpected{shorthand.error()};
        }
        if (shorthand->version.has_value()) {
            result.push_back(shorthand->entry(*shorthand->version).serialize());
            continue;
        }
        const std::optional<Semver> version{resolver.installed_version(shorthand->plugin)};
        if (!version.has_value()) {
            return tl::unexpected{fmt::format(
                "The post-processor {} is not installed. Install it, give its directory with "
                "--plugin-dir, or give its version as {}@<version>.",
                shorthand->plugin,
                shorthand->plugin
            )};
        }
        result.push_back(shorthand->entry(version->to_string()).serialize());
    }
    return result;
}

tl::expected<fs::path, std::string> decide_renamed_output(
    const fs::path& planned,
    const fs::path& renamed,
    const bool named_by_output,
    const std::vector<fs::path>& other_outputs,
    std::vector<std::string>& warnings
)
{
    if (named_by_output) {
        warnings.push_back(
            fmt::format(
                "A post-processor renamed the output to {}, the file {} given by --output is written "
                "instead.",
                renamed.filename().string(),
                planned.string()
            )
        );
        return planned;
    }

    // Compared by the file system, as the outputs of the beds are before they are written. The
    // reservations end before the file is written.
    OutputFileReservations reservations;
    for (const fs::path& other : other_outputs) {
        (void) reservations.reserve(other);
    }
    const OutputFileReservations::Result result = reservations.reserve(renamed);
    switch (result.status) {
    case OutputFileReservations::Status::Reserved:
        return renamed;
    case OutputFileReservations::Status::Collision:
        return tl::unexpected{fmt::format(
            "A post-processor renamed the output to {}, which is the output of another bed. "
            "Nothing was written for this bed.",
            renamed.string()
        )};
    case OutputFileReservations::Status::Failed:
        break;
    }
    return tl::unexpected{fmt::format(
        "A post-processor renamed the output to {}, which cannot be created: {}.",
        renamed.string(),
        result.error
    )};
}

CLIPostProcessing::
    CLIPostProcessing(Biz::ProjectInteractor& project_interactor, const MiscParams& misc) :
    m_project_interactor(project_interactor),
    m_scanned(scan_post_processors(misc.plugin_dirs)),
    m_runner(
        std::make_shared<Lua::GCodePostProcessorRunner>(
            post_processor_limits(misc),
            fs::path{data_dir()} / "lua_store"
        )
    )
{
    m_project_interactor.slicing_interactor().set_post_processing(m_runner, m_scanned.resolver);
    m_project_interactor.set_gcode_export_hook(m_runner);
}

CLIPostProcessing::~CLIPostProcessing()
{
    m_project_interactor.set_gcode_export_hook(nullptr);
    m_project_interactor.slicing_interactor().set_post_processing(nullptr, nullptr);
}

const Lua::PostProcessPlanResolver& CLIPostProcessing::resolver() const
{
    return *m_scanned.resolver;
}

const std::vector<std::string>& CLIPostProcessing::warnings() const
{
    return m_scanned.warnings;
}

} // namespace Slic3r::App::CLI
