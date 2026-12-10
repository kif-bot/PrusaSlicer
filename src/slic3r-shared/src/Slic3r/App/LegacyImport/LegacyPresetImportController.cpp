#include "Slic3r/App/LegacyImport/LegacyPresetImportController.hpp"

#include "Slic3r/App/AppServices.hpp"
#include "Slic3r/App/IDialogManager.hpp"
#include "Slic3r/App/LegacyImport/LegacyImportReportDialog.hpp"
#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/App/PopNotification/PopNotificationCenter.hpp"
#include "Slic3r/App/Wildcards.hpp"
#include "Slic3r/Biz/I18N/I18N.hpp"
#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterInteractor.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Biz/Preset/IO/BundlePaths.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Domain/Workbench.hpp"
#include "Slic3r/Assert.hpp"
#include "Slic3r/Log.hpp"

#include <fmt/format.h>

#include <chrono>
#include <exception>
#include <set>
#include <utility>

namespace Slic3r::App::LegacyImport {

namespace {

using namespace std::chrono_literals;
using Biz::Preset::LegacyPresetImportPlan;
using Biz::Preset::LegacyPresetImportResult;
using Biz::Preset::LegacyPresetImportSourceType;

struct PlanInput
{
    LegacyPresetImportSourceType type{LegacyPresetImportSourceType::DataDir};
    boost::filesystem::path path;
    Domain::Preset::Bundle bundle;
    std::vector<std::string> physical_printer_names;
};

struct CommitInput
{
    LegacyPresetImportPlan plan;
    Biz::Preset::IO::BundlePaths paths;
};

std::string exception_message(const std::exception_ptr& exception)
{
    try {
        std::rethrow_exception(exception);
    } catch (const std::exception& e) {
        return e.what();
    } catch (...) {
        return Biz::_u8L("Unknown error");
    }
}

PopNotification::PopNotificationCenter& notification_center()
{
    return AppServices::instance().pop_notification_center();
}

void upsert_notification(
    PopNotification::PopNotificationLevel level,
    PopNotification::PopNotificationLayout layout
)
{
    notification_center().upsert_notification(
        PopNotification::PopNotificationData{
            PopNotification::PopNotificationType::LegacyPresetImport,
            level,
            0s,
            std::move(layout)
        },
        PopNotification::always_equal_matcher
    );
}

/**
 * @brief The names of the physical printers of the user (stored ones; neither the printers of the
 * Prusa Account nor the runtime printers of a project), so that an imported one gets another name.
 */
std::vector<std::string>
stored_physical_printer_names(const Biz::PhysicalPrinter::PhysicalPrinterInteractor& interactor)
{
    std::vector<std::string> names;
    const auto& list = interactor.observable_list();
    for (std::size_t index = 0; index < list.size(); ++index) {
        const Biz::PhysicalPrinter::PhysicalPrinterConfig& printer = list.at(index);
        if (!printer.is_runtime && !Biz::PhysicalPrinter::is_connect_printer(printer)) {
            names.push_back(printer.name);
        }
    }
    return names;
}

} // namespace

LegacyPresetImportController::
    LegacyPresetImportController(Biz::ProjectInteractor& project_interactor, Navigator& navigator) :
    m_project_interactor(project_interactor),
    m_navigator(navigator)
{}

void
LegacyPresetImportController::import_config_bundle(const boost::filesystem::path& default_folder)
{
    AppServices::instance().dialog_manager().show_file_dialog(
        FileDialogType::Open,
        // TRN Title of the file dialog of File > Import > Import Config Bundle.
        Biz::_u8L("Import a config bundle of PrusaSlicer 2.9"),
        default_folder,
        "",
        Wildcards::generate_wildcards(
            Wildcards::TypeFlag::Ini | Wildcards::TypeFlag::AllFiles,
            Wildcards::TypeFlag::Ini
        ),
        [this](bool result, const std::vector<boost::filesystem::path>& paths)
        {
            if (result && !paths.empty()) {
                start(LegacyPresetImportSourceType::ConfigBundle, paths.front());
            }
        }
    );
}

void LegacyPresetImportController::import_data_dir(const boost::filesystem::path& default_folder)
{
    const std::vector<boost::filesystem::path> candidates = legacy_datadir_candidates();
    AppServices::instance().dialog_manager().show_file_dialog(
        FileDialogType::Directory,
        // TRN Title of the folder dialog of File > Import > Import Presets from PrusaSlicer 2.9.
        Biz::_u8L("Select the data folder of PrusaSlicer 2.9"),
        candidates.empty() ? default_folder : candidates.front(),
        "",
        "",
        [this](bool result, const std::vector<boost::filesystem::path>& paths)
        {
            if (result && !paths.empty()) {
                start(LegacyPresetImportSourceType::DataDir, paths.front());
            }
        }
    );
}

void LegacyPresetImportController::
    start(LegacyPresetImportSourceType type, const boost::filesystem::path& path)
{
    // Busy while a plan job runs or its dialog is open: the menu items are disabled then. A running
    // plan job is not replaced, as JobManager would join it on the main thread.
    const std::optional<std::size_t> started = m_session.start();
    if (!started) {
        return;
    }
    const std::size_t generation = *started;
    m_plan.reset();
    notification_center().close_notifications_of_type(
        PopNotification::PopNotificationType::LegacyPresetImport
    );

    // Copied here: the job must not read the presets of the application while it changes them.
    PlanInput input{
        type,
        path,
        m_project_interactor.workbench().preset_bundle(),
        stored_physical_printer_names(m_project_interactor.physical_printer_interactor())
    };
    Biz::Platform::PlatformServices::instance()
        .job_manager()
        .create_job(
            PLAN_JOB_NAME,
            [](Biz::JThread::StopToken stop_token,
               PlanInput input) -> std::optional<LegacyPresetImportPlan>
            {
                LegacyPresetImportPlan plan = Biz::Preset::plan_legacy_preset_import(
                    input.type,
                    input.path,
                    input.bundle,
                    input.physical_printer_names
                );
                if (stop_token.stop_requested()) {
                    return std::nullopt;
                }
                return plan;
            },
            std::move(input)
        )
        .on_result(
            [this, generation, path](std::optional<LegacyPresetImportPlan> plan)
            {
                if (!m_session.is_current(generation)) {
                    return;
                }
                if (!plan) {
                    m_session.finished(generation);
                    return;
                }
                if (plan->entries.empty()) {
                    m_session.finished(generation);
                    notify_error(
                        fmt::format(
                            // TRN Error of an import of presets of PrusaSlicer 2.9. {} is a folder or a file.
                            fmt::runtime(
                                Biz::_u8L("No presets of PrusaSlicer 2.9 were found in {}.")
                            ),
                            path.string()
                        )
                    );
                    return;
                }
                on_planned(generation, std::move(*plan));
            }
        )
        .on_exception(
            [this, generation](std::exception_ptr exception)
            {
                if (!m_session.is_current(generation)) {
                    return;
                }
                m_session.finished(generation);
                notify_error(
                    fmt::format(
                        // TRN Error of an import of presets of PrusaSlicer 2.9. {} is the reason.
                        fmt::
                            runtime(Biz::_u8L("The presets of PrusaSlicer 2.9 cannot be read: {}")),
                        exception_message(exception)
                    )
                );
            }
        )
        .start();
}

void LegacyPresetImportController::import_config(const boost::filesystem::path& default_folder)
{
    AppServices::instance().dialog_manager().show_file_dialog(
        FileDialogType::Open,
        // TRN Title of the file dialog of File > Import > Import Config.
        Biz::_u8L("Import a configuration of PrusaSlicer 2.x"),
        default_folder,
        "",
        Wildcards::generate_wildcards(
            Wildcards::TypeFlag::LegacyConfig
                | Wildcards::TypeFlag::Ini
                | Wildcards::TypeFlag::GCode
                | Wildcards::TypeFlag::BinaryGCode
                | Wildcards::TypeFlag::AllFiles,
            Wildcards::TypeFlag::LegacyConfig
        ),
        [this](bool result, const std::vector<boost::filesystem::path>& paths)
        {
            if (result && !paths.empty()) {
                start_config(LegacyConfigSourceType::ConfigFile, paths.front());
            }
        }
    );
}

void LegacyPresetImportController::import_config_from_project(
    const boost::filesystem::path& default_folder
)
{
    AppServices::instance().dialog_manager().show_file_dialog(
        FileDialogType::Open,
        // TRN Title of the file dialog of File > Import > Import Config from Project.
        Biz::_u8L("Import the configuration of a project of PrusaSlicer 2.x"),
        default_folder,
        "",
        Wildcards::generate_wildcards(
            Wildcards::TypeFlag::Project3mf | Wildcards::TypeFlag::AllFiles,
            Wildcards::TypeFlag::Project3mf
        ),
        [this](bool result, const std::vector<boost::filesystem::path>& paths)
        {
            if (result && !paths.empty()) {
                start_config(LegacyConfigSourceType::Project, paths.front());
            }
        }
    );
}

void LegacyPresetImportController::
    start_config(LegacyConfigSourceType type, const boost::filesystem::path& path)
{
    // One import at a time, as start(): the import menu items are disabled while the job runs.
    const std::optional<std::size_t> started = m_session.start();
    if (!started) {
        return;
    }
    const std::size_t generation = *started;
    notification_center().close_notifications_of_type(
        PopNotification::PopNotificationType::LegacyPresetImport
    );

    using Loaded = tl::expected<LegacyConfigLoad, std::string>;

    struct ConfigInput
    {
        LegacyConfigSourceType type{LegacyConfigSourceType::ConfigFile};
        boost::filesystem::path path;
        Domain::Preset::Bundle bundle;
    };

    // Copied here: the job must not read the presets of the application while it changes them.
    ConfigInput input{type, path, m_project_interactor.workbench().preset_bundle()};
    Biz::Platform::PlatformServices::instance()
        .job_manager()
        .create_job(
            CONFIG_JOB_NAME,
            [](Biz::JThread::StopToken stop_token, ConfigInput input) -> std::optional<Loaded>
            {
                Loaded loaded = load_legacy_config(input.type, input.path, input.bundle);
                if (stop_token.stop_requested()) {
                    return std::nullopt;
                }
                return loaded;
            },
            std::move(input)
        )
        .on_result(
            [this, generation, path](std::optional<Loaded> loaded)
            {
                if (!m_session.is_current(generation)) {
                    return;
                }
                m_session.finished(generation);
                if (!loaded) {
                    return;
                }
                if (!*loaded) {
                    notify_error(loaded->error());
                    return;
                }
                on_config_loaded(path, std::move(**loaded));
            }
        )
        .on_exception(
            [this, generation](std::exception_ptr exception)
            {
                if (!m_session.is_current(generation)) {
                    return;
                }
                m_session.finished(generation);
                notify_error(
                    fmt::format(
                        // TRN Error of File > Import > Import Config. {} is the reason.
                        fmt::runtime(
                            Biz::_u8L("The configuration of PrusaSlicer 2.x cannot be read: {}")
                        ),
                        exception_message(exception)
                    )
                );
            }
        )
        .start();
}

void LegacyPresetImportController::
    on_config_loaded(const boost::filesystem::path& path, LegacyConfigLoad loaded)
{
    const tl::expected<Domain::SelectionId, std::string> project =
        m_project_interactor.new_project_with_preset(loaded.preset_and_config);
    if (!project) {
        notify_error(
            fmt::format(
                // TRN Error of File > Import > Import Config. {} is the reason.
                fmt::runtime(Biz::_u8L("No project can be opened with the configuration: {}")),
                project.error()
            )
        );
        return;
    }
    m_result = LegacyImportReportModel::from_config_report(loaded.report, path.filename().string());
    SPDLOG_INFO("Legacy config import: {}", m_result->summary());
    if (loaded.report.issues.empty()) {
        upsert_notification(
            PopNotification::PopNotificationLevel::Regular,
            PopNotification::PopNotificationLayoutText{m_result->result_notification_text()}
        );
        return;
    }
    upsert_notification(
        PopNotification::PopNotificationLevel::Regular,
        PopNotification::PopNotificationLayoutTextButtons{
            m_result->result_notification_text(),
            {
                PopNotification::PopNotificationButtonData{
                    // TRN Button of a notification of an import of presets of PrusaSlicer 2.9.
                    Biz::_u8L("Show report"),
                    [this]()
                    {
                        show_result();
                        return false;
                    }
                },
                PopNotification::PopNotificationButtonData{
                    // TRN Button of a notification of an import of presets of PrusaSlicer 2.9.
                    Biz::_u8L("Save report..."),
                    [this]()
                    {
                        if (m_result) {
                            save_report_with_dialog(m_result->report_text());
                        }
                        return false;
                    }
                },
            }
        }
    );
}

void LegacyPresetImportController::shut_down()
{
    // A plan job may still run, and its result or a confirmed write may be queued. Platform close
    // drains and closes the main thread dispatcher later: the callbacks it runs then find the
    // import dropped, so nothing opens on a navigator being torn down and nothing is written.
    m_session.shut_down();
    m_plan.reset();
}

void LegacyPresetImportController::on_planned(std::size_t generation, LegacyPresetImportPlan plan)
{
    m_plan = std::move(plan);
    if (open_plan_dialog(generation)) {
        m_session.planned(generation, true);
        return;
    }
    // Another dialog is open: the report waits, and does not block a new import.
    m_session.planned(generation, false);
    upsert_notification(
        PopNotification::PopNotificationLevel::Regular,
        PopNotification::PopNotificationLayoutTextButtons{
            // TRN Notification when the report of an import of presets of PrusaSlicer 2.9 cannot be shown yet.
            Biz::_u8L("The presets of PrusaSlicer 2.9 are ready to import."),
            {PopNotification::PopNotificationButtonData{
                // TRN Button of a notification of an import of presets of PrusaSlicer 2.9.
                Biz::_u8L("Show report"),
                [this, generation]()
                {
                    show_pending_plan(generation);
                    return false;
                }
            }}
        }
    );
}

void LegacyPresetImportController::show_pending_plan(std::size_t generation)
{
    if (!m_plan
        || m_session.state() != LegacyImportSession::State::Pending
        || !m_session.is_current(generation))
    {
        return;
    }
    if (open_plan_dialog(generation)) {
        m_session.reviewing(generation);
        notification_center().close_notifications_of_type(
            PopNotification::PopNotificationType::LegacyPresetImport
        );
    }
}

bool LegacyPresetImportController::open_plan_dialog(std::size_t generation)
{
    return m_navigator.show_legacy_import_report(
        LegacyImportReportModel::from_plan(*m_plan),
        [this, generation](bool import)
        {
            if (!m_session.is_current(generation) || !m_plan) {
                return;
            }
            if (!import) {
                m_session.finished(generation);
                m_plan.reset();
                return;
            }
            // Busy until the write has run: no other import starts, clears or drops this plan.
            m_session.confirmed(generation);
            LegacyPresetImportPlan plan = std::move(*m_plan);
            m_plan.reset();
            // After the dialog is gone, not from its button.
            const bool queued =
                Biz::Platform::PlatformServices::instance()
                    .main_thread_dispatcher()
                    .dispatch_on_main_thread_after(
                        [this, generation, plan = std::move(plan)]() { commit(generation, plan); }
                    );
            if (!queued) {
                m_session.finished(generation);
            }
        }
    );
}

void
LegacyPresetImportController::commit(std::size_t generation, const LegacyPresetImportPlan& plan)
{
    // Not after shut_down().
    if (!m_session.is_current(generation)) {
        return;
    }

    // On the main thread, with the reload in the same step: the desktop saves the presets of the
    // user on the main thread too (the settings timer, Save Preset, the save at exit), so no save
    // runs between the commit (which reads, merges and writes printer_configs.json and the user
    // presets) and the reload, and none can use preset names older than the import. The trade-off:
    // the UI blocks while the files are written, which is small file IO.
    const Biz::Preset::IO::BundlePaths paths =
        m_project_interactor.preset_interactor().bundle_paths();
    const LegacyImportCommitOutcome outcome = commit_and_reload(
        plan,
        paths,
        [this, &paths]() { m_project_interactor.preset_interactor().load_preset_bundle(paths); },
        [this]() { m_project_interactor.physical_printer_interactor().reload_storage(); },
        {},
        [this, &plan, &paths](const LegacyPresetImportResult& result)
        {
            std::set<std::string> uuids;
            const auto& printers =
                m_project_interactor.physical_printer_interactor().observable_list();
            for (std::size_t index = 0; index < printers.size(); ++index) {
                uuids.insert(printers.at(index).uuid);
            }
            return count_not_loaded(
                plan,
                result,
                paths,
                m_project_interactor.workbench().preset_bundle(),
                uuids
            );
        }
    );
    m_session.finished(generation);

    if (outcome.result) {
        on_committed(
            *outcome.result,
            plan.printer_configs.size(),
            outcome.reload_error,
            outcome.not_loaded
        );
        return;
    }
    if (!outcome.reload_error.empty()) {
        SPDLOG_ERROR("Legacy preset import: the reload failed: {}", outcome.reload_error);
    }
    notify_error(
        fmt::format(
            // TRN Error of an import of presets of PrusaSlicer 2.9. {} is the reason.
            fmt::runtime(Biz::_u8L("The import of the presets of PrusaSlicer 2.9 failed: {}")),
            outcome.commit_error
        )
    );
}

void LegacyPresetImportController::on_committed(
    const LegacyPresetImportResult& result,
    std::size_t printer_configs,
    const std::string& reload_error,
    std::size_t not_loaded
)
{
    m_result = LegacyImportReportModel::from_result(result, printer_configs);
    SPDLOG_INFO("Legacy preset import: {}", m_result->summary());

    std::string text = m_result->result_notification_text();
    if (!reload_error.empty()) {
        SPDLOG_ERROR("Legacy preset import: the reload failed: {}", reload_error);
    }
    if (not_loaded > 0) {
        SPDLOG_ERROR("Legacy preset import: {} written items are not loaded", not_loaded);
        text +=
            "\n"
            + fmt::format(
                // TRN Notification of an import of presets of PrusaSlicer 2.9, after the presets were written but some could not be loaded. {} is their number.
                fmt::runtime(
                    Biz::_u8L(
                        "The presets were written, but {} presets, printer configurations or "
                        "physical printers could not be loaded now. Check that the profile folder "
                        "can be read, then restart PrusaSlicer."
                    )
                ),
                not_loaded
            );
    } else if (!reload_error.empty()) {
        // TRN Notification of an import of presets of PrusaSlicer 2.9, after the presets were written but could not be loaded.
        text +=
            "\n"
            + Biz::_u8L(
                "The presets were written, but they could not be loaded now. Check that the profile "
                "folder can be read, then restart PrusaSlicer."
            );
    }

    upsert_notification(
        m_result->has_failures() || !reload_error.empty() || not_loaded > 0 ?
            PopNotification::PopNotificationLevel::Warning :
            PopNotification::PopNotificationLevel::Regular,
        PopNotification::PopNotificationLayoutTextButtons{
            std::move(text),
            {
                PopNotification::PopNotificationButtonData{
                    // TRN Button of a notification of an import of presets of PrusaSlicer 2.9.
                    Biz::_u8L("Show report"),
                    [this]()
                    {
                        show_result();
                        return false;
                    }
                },
                PopNotification::PopNotificationButtonData{
                    // TRN Button of a notification of an import of presets of PrusaSlicer 2.9.
                    Biz::_u8L("Save report..."),
                    [this]()
                    {
                        if (m_result) {
                            save_report_with_dialog(m_result->report_text());
                        }
                        return false;
                    }
                },
            }
        }
    );
}

void LegacyPresetImportController::show_result()
{
    if (m_result) {
        m_navigator.show_legacy_import_report(*m_result, [](bool) {});
    }
}

void LegacyPresetImportController::notify_error(const std::string& message)
{
    SPDLOG_ERROR("Legacy preset import: {}", message);
    upsert_notification(
        PopNotification::PopNotificationLevel::Error,
        PopNotification::PopNotificationLayoutText{message}
    );
}

} // namespace Slic3r::App::LegacyImport
