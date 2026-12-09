#pragma once

#include "Slic3r/App/LegacyImport/LegacyImportReportModel.hpp"
#include "Slic3r/Biz/Preset/LegacyPresetImporter.hpp"

#include <boost/filesystem/path.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App {
class Navigator;
} // namespace Slic3r::App

namespace Slic3r::App::LegacyImport {

/// The job that reads and plans an import (nothing is written); a newer import replaces it.
inline constexpr const char* PLAN_JOB_NAME = "LegacyPresetImportPlan";
/// The job that writes the presets of a confirmed import.
inline constexpr const char* COMMIT_JOB_NAME = "LegacyPresetImportCommit";

/**
 * @brief The import of presets of PrusaSlicer 2.9 in the desktop application (File > Import).
 *
 * The source is read and the import planned in a job, against a copy of the preset bundle. The
 * report dialog shows the plan; Import writes it in another job. The application then loads its
 * presets and physical printers again (nothing is selected), and a notification offers the report.
 * Errors are notifications; nothing is written then. Use it on the main thread.
 */
class LegacyPresetImportController
{
public:
    LegacyPresetImportController(Biz::ProjectInteractor& project_interactor, Navigator& navigator);

    /// Asks for a config bundle of PrusaSlicer 2.9, then start().
    void import_config_bundle(const boost::filesystem::path& default_folder);
    /// Asks for a data directory of PrusaSlicer 2.9 (the first one detected by default), then start().
    void import_data_dir(const boost::filesystem::path& default_folder);

    /**
     * @brief Reads and plans the import of the source in a job, then shows the report. An import
     * still being planned is cancelled, its report is never shown.
     */
    void start(Biz::Preset::LegacyPresetImportSourceType type, const boost::filesystem::path& path);

    /// Whether a confirmed import is being written. No other import starts meanwhile.
    bool committing() const
    {
        return m_committing;
    }

private:
    void on_planned(std::size_t generation, Biz::Preset::LegacyPresetImportPlan plan);
    void show_plan();
    void commit();
    void
    on_committed(const Biz::Preset::LegacyPresetImportResult& result, std::size_t printer_configs);
    void show_result();
    void notify_error(const std::string& message);

    Biz::ProjectInteractor& m_project_interactor;
    Navigator& m_navigator;
    /// Of the last started import; the result of an older plan job is dropped.
    std::size_t m_generation{0};
    bool m_committing{false};
    /// The plan the report dialog shows, until it is imported or cancelled.
    std::optional<Biz::Preset::LegacyPresetImportPlan> m_plan;
    /// The report of the last import.
    std::optional<LegacyImportReportModel> m_result;
};

} // namespace Slic3r::App::LegacyImport
