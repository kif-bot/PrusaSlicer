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
    if (m_committing) {
        return;
    }
    const std::size_t generation = ++m_generation;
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
                if (generation != m_generation || !plan) {
                    return;
                }
                if (plan->entries.empty()) {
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
                if (generation != m_generation) {
                    return;
                }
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

void LegacyPresetImportController::on_planned(std::size_t generation, LegacyPresetImportPlan plan)
{
    ASSERT(generation == m_generation);
    m_plan = std::move(plan);
    show_plan();
}

void LegacyPresetImportController::show_plan()
{
    if (!m_plan || m_committing) {
        return;
    }
    const std::size_t generation = m_generation;
    const bool shown             = m_navigator.show_legacy_import_report(
        LegacyImportReportModel::from_plan(*m_plan),
        [this, generation](bool import)
        {
            if (generation != m_generation) {
                return;
            }
            if (import) {
                commit();
            } else {
                m_plan.reset();
            }
        }
    );
    if (shown) {
        notification_center().close_notifications_of_type(
            PopNotification::PopNotificationType::LegacyPresetImport
        );
        return;
    }
    // Another dialog is open: the report waits.
    upsert_notification(
        PopNotification::PopNotificationLevel::Regular,
        PopNotification::PopNotificationLayoutTextButtons{
            // TRN Notification when the report of an import of presets of PrusaSlicer 2.9 cannot be shown yet.
            Biz::_u8L("The presets of PrusaSlicer 2.9 are ready to import."),
            {PopNotification::PopNotificationButtonData{
                // TRN Button of a notification of an import of presets of PrusaSlicer 2.9.
                Biz::_u8L("Show report"),
                [this]()
                {
                    show_plan();
                    return false;
                }
            }}
        }
    );
}

void LegacyPresetImportController::commit()
{
    if (!m_plan || m_committing) {
        return;
    }
    CommitInput input{std::move(*m_plan), m_project_interactor.preset_interactor().bundle_paths()};
    m_plan.reset();
    m_committing                             = true;
    const std::size_t printer_configs        = input.plan.printer_configs.size();
    const Biz::Preset::IO::BundlePaths paths = input.paths;

    // Shown by the presets and physical printers loaded again.
    const auto reload = [this, paths]()
    {
        m_project_interactor.preset_interactor().load_preset_bundle(paths);
        m_project_interactor.physical_printer_interactor().reload_storage();
    };

    Biz::Platform::PlatformServices::instance()
        .job_manager()
        .create_job(
            COMMIT_JOB_NAME,
            [](Biz::JThread::StopToken, CommitInput input)
            { return Biz::Preset::commit_legacy_preset_import(input.plan, input.paths); },
            std::move(input)
        )
        .on_result(
            [this, reload, printer_configs](LegacyPresetImportResult result)
            {
                m_committing = false;
                reload();
                on_committed(result, printer_configs);
            }
        )
        .on_exception(
            [this, reload](std::exception_ptr exception)
            {
                m_committing = false;
                // Some files may be written.
                reload();
                notify_error(
                    fmt::format(
                        // TRN Error of an import of presets of PrusaSlicer 2.9. {} is the reason.
                        fmt::runtime(
                            Biz::_u8L("The import of the presets of PrusaSlicer 2.9 failed: {}")
                        ),
                        exception_message(exception)
                    )
                );
            }
        )
        .start();
}

void LegacyPresetImportController::
    on_committed(const LegacyPresetImportResult& result, std::size_t printer_configs)
{
    m_result = LegacyImportReportModel::from_result(result, printer_configs);
    SPDLOG_INFO("Legacy preset import: {}", m_result->summary());

    upsert_notification(
        m_result->has_failures() ?
            PopNotification::PopNotificationLevel::Warning :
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
