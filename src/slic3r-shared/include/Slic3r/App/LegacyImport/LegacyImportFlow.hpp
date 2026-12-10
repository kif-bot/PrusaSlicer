#pragma once

#include "Slic3r/Biz/Config/ConfigLoad.hpp"
#include "Slic3r/Biz/Config/LegacyConfigImport.hpp"
#include "Slic3r/Biz/Preset/IO/BundlePaths.hpp"
#include "Slic3r/Biz/Preset/LegacyPresetImporter.hpp"
#include "Slic3r/Domain/Preset/Bundle.hpp"

#include <boost/filesystem/path.hpp>

#include <cstddef>
#include <functional>
#include <optional>
#include <set>
#include <string>

#include <tl/expected.hpp>

// The steps of the import of presets of PrusaSlicer 2.9 in the desktop application that do not need
// the UI: whether an import is busy, and the commit with the reload that follows it. Also the
// import of one configuration of PrusaSlicer 2.x (Import Config, Import Config from Project).

namespace Slic3r::App::LegacyImport {

/**
 * @brief Which import runs, and whether a new one may start.
 *
 * An import is busy from the start of its plan until its report dialog is cancelled, its error is
 * shown, or its confirmed plan is written and loaded again: the import menu items are disabled
 * meanwhile, so a running plan job is never replaced (a replaced job is joined on the main thread)
 * and a confirmed plan waiting for its write is never dropped. A plan whose dialog could not open yet waits
 * (Pending) and does not block a new import, which drops it.
 */
class LegacyImportSession
{
public:
    enum class State
    {
        Idle,
        // The plan job runs.
        Planning,
        // The report dialog of the plan is open.
        Reviewing,
        // The plan is ready, its dialog waits for another modal dialog to close.
        Pending,
        // The plan is confirmed, its write and reload are queued on the main thread.
        Committing,
    };

    /// The generation of the new import, or nullopt when an import is busy or after shut_down().
    std::optional<std::size_t> start();
    /// Whether the plan job of `generation` should show its report: false for a dropped import.
    bool is_current(std::size_t generation) const;
    /// The plan of `generation` is ready: its dialog is open (Reviewing) or waits (Pending).
    void planned(std::size_t generation, bool dialog_open);
    /// The waiting plan of `generation` gets its dialog. False when it is no longer current.
    bool reviewing(std::size_t generation);
    /// The reviewed plan of `generation` is confirmed; it stays busy until finished().
    void confirmed(std::size_t generation);
    /// The import of `generation` ends: its dialog is cancelled, its error is shown, or its plan is
    /// written.
    void finished(std::size_t generation);
    /**
     * @brief At application shutdown: drops the current import, so that a late result of its plan
     * job does nothing, and no import starts any more.
     */
    void shut_down();

    State state() const
    {
        return m_state;
    }

    /// Whether the import menu items are disabled.
    bool busy() const
    {
        return m_state == State::Planning
            || m_state == State::Reviewing
            || m_state == State::Committing;
    }

private:
    State m_state{State::Idle};
    std::size_t m_generation{0};
    bool m_shut_down{false};
};

/// What a confirmed import did, see commit_and_reload().
struct LegacyImportCommitOutcome
{
    /// Of the commit; nullopt when it failed (see commit_error).
    std::optional<Biz::Preset::LegacyPresetImportResult> result;
    /// Why the commit failed; some files may be written then.
    std::string commit_error;
    /// Why the presets or the physical printers could not be loaded again after the commit; the
    /// written files stay.
    std::string reload_error;
    /// How many presets, printer configurations and physical printers the commit wrote are not
    /// loaded after the reload (see count_not_loaded()).
    std::size_t not_loaded{0};
};

/**
 * @brief How many of the presets, the printer configurations and the physical printers that
 * `result` wrote are missing from the loaded `presets` (a user preset of its kind and name, a
 * printer configuration of its id) and `physical_printer_uuids`.
 *
 * The loaders log a file they cannot read and go on, so a reload that does not throw may still
 * miss a written file.
 */
std::size_t count_not_loaded(
    const Biz::Preset::LegacyPresetImportPlan& plan,
    const Biz::Preset::LegacyPresetImportResult& result,
    const Biz::Preset::IO::BundlePaths& paths,
    const Domain::Preset::Bundle& presets,
    const std::set<std::string>& physical_printer_uuids
);

/**
 * @brief Writes a confirmed import, then loads the presets and the physical printers again, in
 * one call on the main thread.
 *
 * The desktop application saves the presets of the user (its settings timer, Save Preset, the save
 * at exit) on the main thread too, so no save runs between the commit, which reads, merges and
 * writes printer_configs.json and the user presets, and the reload: they cannot overwrite each
 * other. The commit is small file IO, the UI blocks for its duration.
 *
 * Both reloads are tried, also after a failed commit (files may be written) and when the other
 * one fails; their errors are collected, not thrown. After a commit, `count_not_loaded` gives
 * LegacyImportCommitOutcome::not_loaded.
 */
LegacyImportCommitOutcome commit_and_reload(
    const Biz::Preset::LegacyPresetImportPlan& plan,
    const Biz::Preset::IO::BundlePaths& paths,
    const std::function<void()>& reload_presets,
    const std::function<void()>& reload_physical_printers,
    const boost::filesystem::path& physical_printer_dir = {},
    const std::function<std::size_t(const Biz::Preset::LegacyPresetImportResult&)>&
        count_not_loaded = {}
);

/// Where Import Config reads the configuration of PrusaSlicer 2.x from.
enum class LegacyConfigSourceType
{
    /// An INI file written by Export Config, or a G-code or binary G-code with its configuration.
    ConfigFile,
    /// A project (3MF), its configuration only.
    Project,
};

/// A configuration of PrusaSlicer 2.x, ready for a new project.
struct LegacyConfigLoad
{
    Biz::Config::PresetAndConfig preset_and_config;
    /// The values not imported as they were.
    Biz::LegacyImportReport report;
};

/**
 * @brief Reads a configuration of PrusaSlicer 2.x and makes the preset and configuration of a new
 * project from it, on the printer of `bundle` its printer model matches, as `--load` of the
 * command line does. Nothing is written. Runs in a job.
 *
 * @return Why there is none, a translated message: the file cannot be read or is not a
 * configuration of PrusaSlicer 2.x, or the configuration does not fit a printer of `bundle`.
 */
tl::expected<LegacyConfigLoad, std::string> load_legacy_config(
    LegacyConfigSourceType type,
    const boost::filesystem::path& path,
    const Domain::Preset::Bundle& bundle
);

} // namespace Slic3r::App::LegacyImport
