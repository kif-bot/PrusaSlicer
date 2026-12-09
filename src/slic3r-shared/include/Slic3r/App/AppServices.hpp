#pragma once

#include <functional>
#include <memory>

namespace Slic3r::App::PopNotification {
class PopNotificationCenter;
} // namespace Slic3r::App::PopNotification

namespace Slic3r::App::Platform {
class IFileExplorerHandler;
} // namespace Slic3r::App::Platform

namespace Slic3r::App::PresetUpdater {
class PresetUpdaterController;
} // namespace Slic3r::App::PresetUpdater

namespace Slic3r::App::LegacyImport {
class LegacyPresetImportController;
} // namespace Slic3r::App::LegacyImport

namespace Slic3r::App::Mouse3D {
class Mouse3DController;
} // namespace Slic3r::App::Mouse3D

namespace Slic3r::Biz::Network {
class ServerTrustStore;
} // namespace Slic3r::Biz::Network

namespace Slic3r::App {

class AccountServiceSwitcher;
class AppConfig;
class IDialogManager;
class AppConfigInteractor;
class Theme;
class Navigator;

class AppServices
{
public:
    static AppServices& instance();
    ~AppServices();

    /**
     * @brief Saves the settings when they changed since they were loaded or saved
     * (AppConfig::save_if_changed()). Nothing saves them later: ~AppConfig() does not, as this
     * object is a static one, destroyed after the definitions the settings are serialized with.
     *
     * The entry points call it on every way out which ends the process normally: before main()
     * returns, before std::exit(), and when the desktop application exits (wxApp::OnExit(), which
     * also runs when Windows ends the session, and the macOS notice that the application
     * terminates). It only saves: the settings and the services which use them stay, for code
     * which still runs (workers, the teardown of the application). A further call saves only
     * what changed since; without settings it does nothing. Call it on the main thread, as the
     * settings are used there without a lock.
     */
    void save_before_exit();

    void set_pop_notification_center(std::unique_ptr<PopNotification::PopNotificationCenter>&& ptr);
    void set_dialog_manager(std::unique_ptr<IDialogManager>&& manager);
    void set_navigator(std::unique_ptr<Navigator>&& navigator);
    void set_file_explorer_handler(std::unique_ptr<Platform::IFileExplorerHandler>&& handler);
    void set_app_config(std::unique_ptr<AppConfig>&& app_config);
    void set_preset_updater_controller(std::unique_ptr<PresetUpdater::PresetUpdaterController>&& controller);
    void set_theme(std::unique_ptr<Theme>&& theme);
    void set_mouse_3d_controller(std::unique_ptr<Mouse3D::Mouse3DController>&& controller);

    PopNotification::PopNotificationCenter& pop_notification_center() const;
    IDialogManager& dialog_manager() const;
    Navigator& navigator() const;
    Platform::IFileExplorerHandler& file_explorer_handler() const;
    AppConfig& app_config() const;
    AppConfigInteractor& app_config_interactor() const;
    PresetUpdater::PresetUpdaterController& preset_updater_controller() const;
    bool has_preset_updater_controller() const;
    Theme& theme() const;

    Mouse3D::Mouse3DController& mouse_3d_controller() const;
    bool has_mouse_3d_controller() const;

    /**
     * @brief The certificate trust in effect for the Connect Local server. Always present.
     */
    Biz::Network::ServerTrustStore& server_trust_store() const;

    /**
     * @brief The switcher is owned by the application, which registers it here for its lifetime.
     */
    void set_account_service_switcher(AccountServiceSwitcher* switcher);
    AccountServiceSwitcher& account_service_switcher() const;

    /**
     * @brief The import of presets of PrusaSlicer 2.9 is owned by the desktop application, which
     * registers it here for its lifetime. nullptr when there is none (e.g. the command line).
     */
    void set_legacy_preset_import(LegacyImport::LegacyPresetImportController* controller);
    LegacyImport::LegacyPresetImportController* legacy_preset_import() const;

private:
    AppServices();

    std::unique_ptr<Biz::Network::ServerTrustStore> m_server_trust_store;
    AccountServiceSwitcher* m_account_service_switcher{nullptr};
    LegacyImport::LegacyPresetImportController* m_legacy_preset_import{nullptr};
    std::unique_ptr<PopNotification::PopNotificationCenter> m_pop_notification_center;
    std::unique_ptr<IDialogManager> m_dialog_manager{};
    std::unique_ptr<Navigator> m_navigator;
    std::unique_ptr<Platform::IFileExplorerHandler> m_file_explorer_handler;
    std::unique_ptr<AppConfig> m_app_config;
    std::unique_ptr<AppConfigInteractor> m_app_config_interactor;
    std::unique_ptr<PresetUpdater::PresetUpdaterController> m_preset_updater_controller;
    std::unique_ptr<Theme> m_theme;
    std::unique_ptr<Mouse3D::Mouse3DController> m_mouse_3d_controller;
};

} // namespace Slic3r::App
