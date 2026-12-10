#include "Slic3r/App/AppServices.hpp"

#include "Slic3r/App/PopNotification/PopNotificationCenter.hpp"
#include "Slic3r/App/IDialogManager.hpp"
#include "Slic3r/App/Platform/IFileExplorerHandler.hpp"
#include "Slic3r/App/AppConfig.hpp"
#include "Slic3r/App/AppConfigInteractor.hpp"
#include "Slic3r/App/PresetUpdater/PresetUpdaterController.hpp"
#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/App/Theme.hpp"
#include "Slic3r/App/Mouse3D/Mouse3DController.hpp"
#include "Slic3r/Biz/Network/ServerTrustStore.hpp"
#include "Slic3r/Biz/Utils/FileLock.hpp"
#include "Slic3r/Log.hpp"

#include <algorithm>
#include <chrono>
#include <utility>

namespace Slic3r::App {

AppServices& AppServices::instance()
{
    static AppServices instance;
    return instance;
}

AppServices::AppServices() :
    m_server_trust_store(std::make_unique<Biz::Network::ServerTrustStore>())
{}

AppServices::~AppServices() = default;

void AppServices::save_before_exit()
{
    if (m_app_config == nullptr || m_exit_save_given_up) {
        return;
    }
    // The final saves: they wait longer for another instance which saves the same file, as what
    // they do not save is lost. Several calls before one exit (the desktop application, then
    // main()) wait once in all, not once each.
    const auto now = std::chrono::steady_clock::now();
    if (!m_exit_save_deadline) {
        m_exit_save_deadline = now + Biz::Utils::lock_budget(Biz::Utils::SaveAttempt::Final);
    }
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::max(*m_exit_save_deadline - now, std::chrono::steady_clock::duration::zero())
    );
    if (m_app_config->save_if_changed(left)) {
        return;
    }
    if (std::chrono::steady_clock::now() >= *m_exit_save_deadline) {
        // No later call makes an attempt, so this is the last one.
        m_exit_save_given_up = true;
        SPDLOG_ERROR(
            "The settings changed since the last save are lost: they could not be written before "
            "the application closed."
        );
    }
}

Biz::Network::ServerTrustStore& AppServices::server_trust_store() const
{
    return *m_server_trust_store;
}

void AppServices::set_account_service_switcher(AccountServiceSwitcher* switcher)
{
    m_account_service_switcher = switcher;
}

AccountServiceSwitcher& AppServices::account_service_switcher() const
{
    ASSERT(m_account_service_switcher != nullptr);
    return *m_account_service_switcher;
}

void AppServices::set_legacy_preset_import(LegacyImport::LegacyPresetImportController* controller)
{
    m_legacy_preset_import = controller;
}

LegacyImport::LegacyPresetImportController* AppServices::legacy_preset_import() const
{
    return m_legacy_preset_import;
}

void AppServices::set_pop_notification_center(
    std::unique_ptr<PopNotification::PopNotificationCenter>&& ptr
)
{
    m_pop_notification_center = std::move(ptr);
}

void AppServices::set_dialog_manager(std::unique_ptr<IDialogManager>&& manager)
{
    m_dialog_manager = std::move(manager);
}

void AppServices::set_navigator(std::unique_ptr<Navigator>&& navigator)
{
    m_navigator = std::move(navigator);
}


void AppServices::set_file_explorer_handler(
    std::unique_ptr<Platform::IFileExplorerHandler>&& handler
)
{
    m_file_explorer_handler = std::move(handler);
}

void AppServices::set_app_config(std::unique_ptr<AppConfig>&& app_config)
{
    m_app_config = std::move(app_config);
    ASSERT(m_app_config != nullptr);
    m_exit_save_deadline.reset();
    m_exit_save_given_up = false;
    m_app_config_interactor =
        std::make_unique<AppConfigInteractor>(m_app_config->get_config_box_ptr());
}

void AppServices::set_preset_updater_controller(
    std::unique_ptr<PresetUpdater::PresetUpdaterController>&& controller
)
{
    m_preset_updater_controller = std::move(controller);
}

void AppServices::set_theme(std::unique_ptr<Theme>&& theme)
{
    m_theme = std::move(theme);
}

void AppServices::set_mouse_3d_controller(std::unique_ptr<Mouse3D::Mouse3DController>&& controller)
{
    m_mouse_3d_controller = std::move(controller);
}

PopNotification::PopNotificationCenter& AppServices::pop_notification_center() const
{
    ASSERT(m_pop_notification_center != nullptr);
    return *m_pop_notification_center;
}

IDialogManager& AppServices::dialog_manager() const
{
    ASSERT(m_dialog_manager != nullptr);
    return *m_dialog_manager;
}

Navigator& AppServices::navigator() const
{
    ASSERT(m_navigator != nullptr);
    return *m_navigator;
}


Platform::IFileExplorerHandler& AppServices::file_explorer_handler() const
{
    ASSERT(m_file_explorer_handler != nullptr);
    return *m_file_explorer_handler;
}

AppConfig& AppServices::app_config() const
{
    ASSERT(m_app_config != nullptr);
    return *m_app_config;
}

AppConfigInteractor& AppServices::app_config_interactor() const
{
    ASSERT(m_app_config_interactor != nullptr);
    return *m_app_config_interactor;
}

PresetUpdater::PresetUpdaterController& AppServices::preset_updater_controller() const
{
    ASSERT(m_preset_updater_controller != nullptr);
    return *m_preset_updater_controller;
}

bool AppServices::has_preset_updater_controller() const
{
    return m_preset_updater_controller != nullptr;
}

Theme& AppServices::theme() const
{
    ASSERT(m_theme);
    return *m_theme;
}

Mouse3D::Mouse3DController& AppServices::mouse_3d_controller() const
{
    ASSERT(m_mouse_3d_controller != nullptr);
    return *m_mouse_3d_controller;
}

bool AppServices::has_mouse_3d_controller() const
{
    return m_mouse_3d_controller != nullptr;
}

} // namespace Slic3r::App
