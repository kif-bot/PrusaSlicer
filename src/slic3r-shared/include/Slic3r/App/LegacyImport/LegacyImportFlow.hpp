#pragma once

#include "Slic3r/Biz/Preset/IO/BundlePaths.hpp"
#include "Slic3r/Biz/Preset/LegacyPresetImporter.hpp"

#include <boost/filesystem/path.hpp>

#include <cstddef>
#include <functional>
#include <optional>
#include <string>

// The steps of the import of presets of PrusaSlicer 2.9 in the desktop application that do not need
// the UI: whether an import is busy, and the commit with the reload that follows it.

namespace Slic3r::App::LegacyImport {

/**
 * @brief Which import runs, and whether a new one may start.
 *
 * An import is busy from the start of its plan until its report dialog closes or its error is
 * shown: the import menu items are disabled meanwhile, so a running plan job is never replaced (a
 * replaced job is joined on the main thread). A plan whose dialog could not open yet waits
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
    };

    /// The generation of the new import, or nullopt when an import is busy or after shut_down().
    std::optional<std::size_t> start();
    /// Whether the plan job of `generation` should show its report: false for a dropped import.
    bool is_current(std::size_t generation) const;
    /// The plan of `generation` is ready: its dialog is open (Reviewing) or waits (Pending).
    void planned(std::size_t generation, bool dialog_open);
    /// The waiting plan of `generation` gets its dialog. False when it is no longer current.
    bool reviewing(std::size_t generation);
    /// The import of `generation` ends: its dialog closed, or its error is shown.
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
        return m_state == State::Planning || m_state == State::Reviewing;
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
    /// Why the presets or the physical printers could not be loaded again after the commit. The
    /// written files appear after a restart then.
    std::string reload_error;
};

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
 * one fails; their errors are collected, not thrown.
 */
LegacyImportCommitOutcome commit_and_reload(
    const Biz::Preset::LegacyPresetImportPlan& plan,
    const Biz::Preset::IO::BundlePaths& paths,
    const std::function<void()>& reload_presets,
    const std::function<void()>& reload_physical_printers,
    const boost::filesystem::path& physical_printer_dir = {}
);

} // namespace Slic3r::App::LegacyImport
