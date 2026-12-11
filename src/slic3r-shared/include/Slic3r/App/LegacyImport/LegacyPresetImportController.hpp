#pragma once

#include "Slic3r/App/LegacyImport/LegacyImportFlow.hpp"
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

/// The job that reads and plans an import (nothing is written).
inline constexpr const char* PLAN_JOB_NAME = "LegacyPresetImportPlan";
/// The job that reads one configuration for Import Config (nothing is written).
inline constexpr const char* CONFIG_JOB_NAME = "LegacyConfigImport";

/**
 * @brief The import of presets of PrusaSlicer 2.9 in the desktop application (File > Import).
 *
 * The source is read and the import planned in a job, against a copy of the preset bundle. The
 * report dialog shows the plan. Import writes it on the main thread and loads the presets and the
 * physical printers again in the same step (commit_and_reload(), nothing is selected), then a
 * notification offers the report. Errors are notifications. Use it on the main thread.
 */
class LegacyPresetImportController
{
public:
    LegacyPresetImportController(Biz::ProjectInteractor& project_interactor, Navigator& navigator);

    /// Asks for a config bundle of PrusaSlicer 2.9, then start().
    void import_config_bundle(const boost::filesystem::path& default_folder);
    /// Asks for a data directory of PrusaSlicer 2.9 (the first one detected by default), then start().
    void import_data_dir(const boost::filesystem::path& default_folder);
    /// Import Config: asks for an INI, G-code or binary G-code file of PrusaSlicer 2.x, then
    /// start_config().
    void import_config(const boost::filesystem::path& default_folder);
    /// Import Config from Project: asks for a 3MF project of PrusaSlicer 2.x, then start_config().
    void import_config_from_project(const boost::filesystem::path& default_folder);

    /**
     * @brief Reads one configuration of PrusaSlicer 2.x in a job (load_legacy_config()), then opens
     * a new project with it on the main thread, as a 2.x project is opened: the converted values
     * are the presets of the project. A notification offers the report of the values not
     * imported as they were; an error is an Error notification and opens no project. Does nothing
     * while another import is busy.
     */
    void start_config(LegacyConfigSourceType type, const boost::filesystem::path& path);

    /**
     * @brief Reads and plans the import of the source in a job, then shows the report. Does nothing
     * while another import is busy (see LegacyImportSession).
     */
    void start(Biz::Preset::LegacyPresetImportSourceType type, const boost::filesystem::path& path);

    /// Whether an import is planned, its report dialog is open or its confirmed plan is not
    /// written yet; no other import starts then.
    bool busy() const
    {
        return m_session.busy();
    }

    /**
     * @brief At application shutdown, before the navigator is torn down: the result of a plan job
     * and a confirmed write still queued do nothing when platform close drains the main thread
     * dispatcher, and no import starts any more.
     */
    void shut_down();

private:
    void on_planned(std::size_t generation, Biz::Preset::LegacyPresetImportPlan plan);
    bool open_plan_dialog(std::size_t generation);
    void show_pending_plan(std::size_t generation);
    void commit(std::size_t generation, const Biz::Preset::LegacyPresetImportPlan& plan);
    void on_committed(
        const Biz::Preset::LegacyPresetImportResult& result,
        std::size_t printer_configs,
        const std::string& reload_error,
        std::size_t not_loaded
    );
    void on_config_loaded(const boost::filesystem::path& path, LegacyConfigLoad loaded);
    void show_result();
    void notify_error(const std::string& message);

    Biz::ProjectInteractor& m_project_interactor;
    Navigator& m_navigator;
    LegacyImportSession m_session;
    /// The plan the report dialog shows, until it is imported or cancelled.
    std::optional<Biz::Preset::LegacyPresetImportPlan> m_plan;
    /// The report of the last import (of presets, or of one configuration).
    std::optional<LegacyImportReportModel> m_result;
};

} // namespace Slic3r::App::LegacyImport
