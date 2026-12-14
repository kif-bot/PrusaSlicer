#include "Slic3r/App/ConfigExport.hpp"

#include "Slic3r/App/AppServices.hpp"
#include "Slic3r/App/IDialogManager.hpp"
#include "Slic3r/App/PopNotification/PopNotificationCenter.hpp"
#include "Slic3r/App/Wildcards.hpp"
#include "Slic3r/Biz/Config/ConfigFile.hpp"
#include "Slic3r/Biz/I18N/I18N.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Project.hpp"

#include <fmt/format.h>

#include <chrono>
#include <vector>

namespace Slic3r::App::ConfigExport {

namespace {

using namespace std::chrono_literals;

void notify(
    const PopNotification::PopNotificationLevel level,
    const std::chrono::seconds timeout,
    const std::string& header,
    const std::string& text
)
{
    PopNotification::PopNotificationCenter& notification_center =
        AppServices::instance().pop_notification_center();
    // Only the outcome of the last export is shown.
    notification_center.close_notifications_of_type(
        PopNotification::PopNotificationType::ConfigExport
    );
    notification_center.upsert_notification(
        PopNotification::PopNotificationData{
            PopNotification::PopNotificationType::ConfigExport,
            level,
            timeout,
            PopNotification::PopNotificationLayoutHeaderText{header, text}
        },
        PopNotification::never_equal_matcher
    );
}

} // namespace

const Domain::ConfigContainer*
exported_config_container(const Biz::ProjectInteractor& project_interactor)
{
    const Domain::SelectionId project_id = project_interactor.selected_project_id();
    if (project_id == Domain::INVALID_ID || !project_interactor.project_exists(project_id)) {
        return nullptr;
    }
    return project_interactor.project(project_id)
        .find_config_container(project_interactor.selected_config_container_id());
}

std::optional<std::string>
export_config(const Domain::ConfigContainer& config_container, const boost::filesystem::path& path)
{
    const tl::expected<void, std::string> written =
        Biz::Config::write_configuration_file(config_container, path);
    if (written.has_value()) {
        return std::nullopt;
    }
    return fmt::format(
        // TRN Error of File > Export > Export Config. The first {} is a file, the second {} the reason given by the system.
        fmt::runtime(Biz::_u8L("The configuration could not be written to {}: {}")),
        path.string(),
        written.error()
    );
}

void export_config_with_dialog(
    const Biz::ProjectInteractor& project_interactor,
    const boost::filesystem::path& default_folder
)
{
    AppServices::instance().dialog_manager().show_file_dialog(
        FileDialogType::Save,
        // TRN Title of the file dialog of File > Export > Export Config.
        Biz::_u8L("Save configuration as:"),
        default_folder,
        DEFAULT_FILE_NAME,
        Wildcards::generate_wildcards(Wildcards::TypeFlag::Config),
        [&project_interactor](bool result, const std::vector<boost::filesystem::path>& file_paths)
        {
            if (!result || file_paths.empty()) {
                return;
            }
            // The printer as it is when the file is chosen.
            const Domain::ConfigContainer* config_container =
                exported_config_container(project_interactor);
            if (config_container == nullptr) {
                return;
            }
            const boost::filesystem::path& path = file_paths.front();
            if (const std::optional<std::string> error = export_config(*config_container, path)) {
                notify(
                    PopNotification::PopNotificationLevel::Error,
                    0s,
                    // TRN Header of an export notification.
                    Biz::_u8L("Export failed"),
                    *error
                );
                return;
            }
            notify(
                PopNotification::PopNotificationLevel::Regular,
                10s,
                // TRN Header of a notification of File > Export > Export Config.
                Biz::_u8L("Configuration exported"),
                path.string()
            );
        }
    );
}

} // namespace Slic3r::App::ConfigExport
