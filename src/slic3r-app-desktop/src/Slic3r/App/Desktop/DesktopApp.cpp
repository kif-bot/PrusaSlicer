#include "DesktopApp.hpp"

#include "MainFrame.hpp"
#include "Testing/TestDialogs.hpp"
#include "Testing/TestMode.hpp"
#include "Slic3r/App/Undo/Store.hpp"
#include "SplashScreen.hpp"
#include <wx/weakref.h>
#include "AppInstanceCheck.hpp"
#include "SecretStoreFactory.hpp"

#include <Slic3r/Log.hpp>
#include <Slic3r/App/Platform/WX/WXMainThreadDispatcher.hpp>
#include <Slic3r/App/WX/WidgetsConfig.hpp>
#include <Slic3r/App/Init.hpp>
#include <Slic3r/App/Localization.hpp>
#include <Slic3r/App/ResourceResolver.hpp>
#include <Slic3r/App/ThumbnailStore.hpp>
#include <Slic3r/App/ThumbnailStoreUpdater.hpp>
#include <Slic3r/App/PopNotification/PopNotificationCenter.hpp>
#include <Slic3r/App/LegacyImport/LegacyPresetImportController.hpp>
#include <Slic3r/App/AppServices.hpp>
#include <Slic3r/App/PresetUpdater/PresetUpdaterController.hpp>
#include <Slic3r/App/AppConfig.hpp>
#include <Slic3r/App/AppConfigInteractor.hpp>
#include <Slic3r/App/AppConfigProvider.hpp>
#include <Slic3r/App/Desktop/Mouse3D/Mouse3DBackend.hpp>
#include <Slic3r/App/Mouse3D/Mouse3DController.hpp>
#include <Slic3r/App/WX/FileExplorerHandler.hpp>
#include <Slic3r/App/Theme.hpp>
#include <Slic3r/App/Plater/ThumbnailImageGenerator.hpp>
#include <Slic3r/App/WX/StringConversions.hpp>
#include <Slic3r/App/WX/DialogManager.hpp>
#include "Slic3r/App/Browser/BrowserLogicPluginMarketplace.hpp"
#include <Slic3r/App/WX/WindowMetrics.hpp>
#include <Slic3r/App/WX/UrlProtocolRegistration.hpp>
#include <Slic3r/App/ProjectSaver.hpp>

#include <Slic3r/Directories.hpp>
#include <Slic3r/App/Render/TextureManager.hpp>
#include <Slic3r/App/Yoga/Item.hpp>

#include <Slic3r/Biz/Platform/PlatformServices.hpp>
#include <Slic3r/Biz/Platform/JobManager/JobManager.hpp>
#include <Slic3r/Biz/Platform/Termination.hpp>
#include <Slic3r/Biz/Slicing/SlicingInteractor.hpp>
#include <Slic3r/Biz/ResultExport/ResultExportInteractor.hpp>
#include <Slic3r/Biz/UserAccount/UserAccountInteractor.hpp>
#include <Slic3r/Biz/UserAccount/UserAccountTokenStore.hpp>
#include <Slic3r/Biz/AppInstance/AppInstanceMessageHandlerFactory.hpp>
#include <Slic3r/Biz/AppInstance/AppInstanceUtils.hpp>
#include <Slic3r/Biz/FileOpen/FileOpeningInteractor.hpp>
#include <Slic3r/Biz/FileLoadingLogic.hpp>
#include <Slic3r/Biz/Preset/PresetEvaluator.hpp>
#include "Slic3r/Biz/WX/FontManager.hpp"

#include "Slic3r/Biz/Scene/BedGeometry.hpp"
#include <boost/filesystem/exception.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/algorithm/string.hpp>

#include <Slic3r/App/WX/format.hpp>
#include <Slic3r/App/WX/I18N.hpp>

#include <algorithm>
#include <cstdint>
#include <map>
#include <span>

#ifdef WIN32
#include <dbt.h>
#include <shlobj.h>
static GUID GUID_DEVINTERFACE_HID =
    {0x4D1E55B2, 0xF16F, 0x11CF, 0x88, 0xCB, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30};
#endif // WIN32

wxIMPLEMENT_APP_NO_MAIN(Slic3r::App::Desktop::DesktopApp);

namespace fs = boost::filesystem;

namespace Slic3r::App::Desktop {

namespace {

#ifdef WIN32

/**
 * @brief Before the window is published to other instances, see AppInstanceMessageHandlerWin32::init().
 */
void register_win32_instance_message_handler()
{
    wxWindow::MSWRegisterMessageHandler(
        WM_COPYDATA,
        [](wxWindow* win, WXUINT /* nMsg */, WXWPARAM wParam, WXLPARAM lParam)
        {
            auto* app_instance = dynamic_cast<Slic3r::App::Desktop::DesktopApp*>(wxTheApp);
            COPYDATASTRUCT* copy_data_structure = {0};
            copy_data_structure                 = (COPYDATASTRUCT*) lParam;
            if (copy_data_structure->dwData == 1) {
                LPCWSTR arguments = (LPCWSTR) copy_data_structure->lpData;
                std::string args  = WX::into_u8(arguments);
                SPDLOG_INFO("MSG {}", Biz::AppInstance::redact_app_urls(args));
                app_instance->handle_app_instance_message(args);
            }
            return true;
        }
    );
}

void register_win32_device_notification_event()
{
    wxWindow::MSWRegisterMessageHandler(
        WM_DEVICECHANGE,
        [](wxWindow* win, WXUINT /* nMsg */, WXWPARAM wParam, WXLPARAM lParam)
        {
            auto* app_instance      = dynamic_cast<Slic3r::App::Desktop::DesktopApp*>(wxTheApp);
            PDEV_BROADCAST_HDR lpdb = (PDEV_BROADCAST_HDR) lParam;
            switch (wParam) {
            case DBT_DEVICEARRIVAL:
                if (lpdb->dbch_devicetype == DBT_DEVTYP_VOLUME) {
                    app_instance->handle_volumes_changed_event();
                } else if (lpdb->dbch_devicetype == DBT_DEVTYP_DEVICEINTERFACE) {
                    PDEV_BROADCAST_DEVICEINTERFACE lpdbi = (PDEV_BROADCAST_DEVICEINTERFACE) lpdb;
                    if (lpdbi->dbcc_classguid == GUID_DEVINTERFACE_HID) {
                        app_instance->handle_HID_device_attached_event(
                            WX::into_u8(lpdbi->dbcc_name)
                        );
                    }
                }
                break;
            case DBT_DEVICEREMOVECOMPLETE:
                if (lpdb->dbch_devicetype == DBT_DEVTYP_VOLUME) {
                    app_instance->handle_volumes_changed_event();
                } else if (lpdb->dbch_devicetype == DBT_DEVTYP_DEVICEINTERFACE) {
                    PDEV_BROADCAST_DEVICEINTERFACE lpdbi = (PDEV_BROADCAST_DEVICEINTERFACE) lpdb;
                    if (lpdbi->dbcc_classguid == GUID_DEVINTERFACE_HID) {
                        app_instance->handle_HID_device_detached_event(
                            WX::into_u8(lpdbi->dbcc_name)
                        );
                    }
                }
                break;
            default:
                break;
            }
            return true;
        }
    );

    wxWindow::MSWRegisterMessageHandler(
        WM_INPUT,
        [](wxWindow* win, WXUINT /* nMsg */, WXWPARAM wParam, WXLPARAM lParam)
        {
            if (GET_RAWINPUT_CODE_WPARAM(wParam) == RIM_INPUT) {
                RAWINPUT raw_input;
                UINT raw_input_size    = sizeof(RAWINPUT);
                const UINT copied_size = ::GetRawInputData(
                    reinterpret_cast<HRAWINPUT>(lParam),
                    RID_INPUT,
                    &raw_input,
                    &raw_input_size,
                    sizeof(RAWINPUTHEADER)
                );

                AppServices& app_services = AppServices::instance();
                if (copied_size != static_cast<UINT>(-1)
                    && raw_input.header.dwType == RIM_TYPEHID
                    && app_services.has_mouse_3d_controller())
                {
                    app_services.mouse_3d_controller().handle_hid_report(
                        std::span<const std::uint8_t>(
                            raw_input.data.hid.bRawData,
                            raw_input.data.hid.dwSizeHid
                        )
                    );
                }
            }

            // DefWindowProc must still be called to clean up after RIM_INPUT.
            return false;
        }
    );

    wxWindow::MSWRegisterMessageHandler(
        WM_USER_MEDIACHANGED,
        [](wxWindow* win, WXUINT /* nMsg */, WXWPARAM wParam, WXLPARAM lParam)
        {
            auto* app_instance = dynamic_cast<Slic3r::App::Desktop::DesktopApp*>(wxTheApp);
            wchar_t sPath[MAX_PATH];
            if (lParam == SHCNE_MEDIAINSERTED || lParam == SHCNE_MEDIAREMOVED) {
                struct _ITEMIDLIST* pidl = *reinterpret_cast<struct _ITEMIDLIST**>(wParam);
                if (!SHGetPathFromIDList(pidl, sPath)) {
                    return false;
                }
            }
            switch (lParam) {
            case SHCNE_MEDIAINSERTED: {
                app_instance->handle_volumes_changed_event();
                break;
            }
            case SHCNE_MEDIAREMOVED: {
                app_instance->handle_volumes_changed_event();
                break;
            }
            default:
                break;
            }
            return true;
        }
    );
}
#endif // WIN32
} // namespace

int run(const Slic3r::App::InitParams& init_params, AppServices& app_services)
{
#ifdef __WXGTK__
    // https://github.com/prusa3d/PrusaSlicer/issues/12969
    ::setenv("WEBKIT_DISABLE_COMPOSITING_MODE", "1", /* replace */ false);
    ::setenv("WEBKIT_DISABLE_DMABUF_RENDERER", "1", /* replace */ false);

    // On Linux, wxGTK has no support for Wayland, and the app crashes on
    // startup if gtk3 is used. This env var has to be set explicitly to
    // instruct the window manager to fall back to X server mode.
    ::setenv("GDK_BACKEND", "x11", /* replace */ true);

    if (app_services.app_config().get<Theme::Style>("theme") == Theme::Style::Light) {
        setenv("GTK_THEME", "Adwaita:light", 1);
    } else {
        setenv("GTK_THEME", "Adwaita:dark", 1);
    }
#endif

    bool single_instance_app_config =
        init_params.misc.single_instance.has_value() && init_params.misc.single_instance;
    if (AppInstance::instance_check(init_params, single_instance_app_config)) {
        return 1;
    }
    Render::TextureManager::set_resource_resolver(
        std::make_unique<ResourceResolver>(resources_dir(), data_dir())
    );

    Biz::Scene::BedGeometry::set_resolver(
        [](const std::string& p) -> std::string
        { return Render::TextureManager::resource_resolver().resolve(p); }
    );
    auto* app = new Slic3r::App::Desktop::DesktopApp();
    Slic3r::App::Desktop::DesktopApp::SetInstance(app);
    int argc    = init_params.argc;
    char** argv = init_params.argv;
    app->set_init_params(init_params); // this is called before OnInit.
    return wxEntry(argc, argv);
}

/**
 * @brief The printer presets a new project may start with when there is no last selection: the
 * favorite printer presets, each with the printer configuration it was made a favorite in, when
 * only the favorites are shown. None otherwise. The first one which still exists is used, see
 * PresetInteractor::keep_last_selection_for_new_projects().
 */
static std::vector<Biz::Preset::FavoritePrinter> favorite_printers()
{
    const AppConfig& app_config{AppServices::instance().app_config()};
    const AppSettingsAdvanced& app_settings_advanced{app_config.app_settings_advanced()};
    const AppSettingsAdvanced::PrinterFavoritePresets& printer_favorite_presets{
        app_settings_advanced.printer_favorite_presets
    };
    if (!app_config.get<bool>("printers_only_favorites")) {
        return {};
    }
    std::vector<Biz::Preset::FavoritePrinter> favorites;
    for (const std::string& id : printer_favorite_presets) {
        favorites.push_back(
            {.printer_preset_id = id,
             .hw_config_id      = app_settings_advanced.printer_favorite_config_id(id)}
        );
    }
    return favorites;
}

/**
 * @brief Stores each favorite material which is the id of a variant of a preset of
 * @p preset_interactor, as earlier versions stored it (the variant for the nozzle selected then),
 * by the id of its root, so that it is a favorite with all its variants. Call it after each load
 * of the presets which can bring presets the previous load did not have.
 */
static void
use_root_ids_for_material_favorites(const Biz::Preset::PresetInteractor& preset_interactor)
{
    AppServices::instance()
        .app_config()
        .app_settings_advanced()
        .use_root_ids_for_material_favorites(preset_interactor.material_variant_root_ids());
}

bool DesktopApp::OnInit()
{
    // First, so that no wx dialog is shown in test mode, not even during startup.
    if (m_init_params.misc.test_mode) {
        m_test_dialogs = std::make_shared<Testing::TestDialogs>();
        m_modal_hook   = std::make_unique<Testing::ModalHook>(m_test_dialogs);
        m_modal_hook->Register();
    }

    auto& app_services{AppServices::instance()};

    // A changed setting is saved within a second, not only when the application closes normally:
    // a crash, a forced quit or a logout must not take back what the user set.
    m_settings_save_timer.Bind(
        wxEVT_TIMER,
        [this](wxTimerEvent&)
        {
            AppServices::instance().app_config().save_if_changed();
            save_user_preset_state();
            // Presets are evaluated again after a preset update and for a loaded project.
            report_preset_value_issues();
        }
    );
    m_settings_save_timer.Start(settings_save_interval_ms);

    Theme::Style style = app_services.app_config().get<Theme::Style>("theme");

    app_services.set_theme(std::make_unique<Theme>(style));
    app_services.theme().set_transparent_window_alpha(
        app_services.app_config().get<double>("transparent_window_alpha")
    );
    Yoga::Item::set_wheel_changes_value(
        app_services.app_config().get<bool>("scroll_wheel_changes_value")
    );

    const AppearanceResult result = SetAppearance(
        style == Theme::Style::Dark ? wxAppBase::Appearance::Dark : wxAppBase::Appearance::Light
    );

    if (result == AppearanceResult::Failure) {
        SPDLOG_WARN("Failure to change wxWidgets appearance");
    } else if (result == AppearanceResult::CannotChange) {
        SPDLOG_WARN("wxWidgets appearance cannot be changed");
    }

    // Set initialization of image handlers before any UI actions - See GH issue #7469
    wxInitAllImageHandlers();

    WX::WidgetsConfig::instance(style == Theme::Style::Dark, true);

    const wxString dots = WX::from_u8("...");

    bool is_editor     = true; // is_editor();
    const std::string last_crash_reason =
        app_services.app_config().get<std::string>("crash_reason");
    if (app_services.app_config().get<bool>("show_splash_screen")) {
        // Detect position (display) to show the splash screen
        // Now this position is equal to the mainframe position
        wxPoint splashscreen_pos = wxDefaultPosition;
        const std::string metrics_string =
            app_services.app_config().get<std::string>("mainframe_window_metrics");
        if (!metrics_string.empty() && app_services.app_config().get<bool>("restore_win_position"))
        {
            if (auto metrics = WX::WindowMetrics::deserialize(metrics_string);
                metrics != boost::none)
            {
                splashscreen_pos = metrics->get_rect().GetPosition();
            }
        }

        // workaround for crash related to the positioning of the window on secondary monitor
        app_services.app_config().record_crash("splashscreen_pos", "show_splash_screen");

        // create splash screen with updated bmp
        m_splash_screen = new SplashScreen(is_editor, splashscreen_pos);

        // revert "crash_reason" value if application wasn't crashed
        // on set position for splashscreen
        app_services.app_config().resolve_crash(last_crash_reason, "show_splash_screen");

        wxYield();
        if (m_splash_screen)
            m_splash_screen->SetText(WX::_L("Loading configurations") + dots);
    }

    using Biz::Platform::PlatformServices;
    using Biz::Platform::JobManager::JobManager;
    using Platform::WX::WXMainThreadDispatcher;

    auto& platform_services{PlatformServices::instance()};
    init_translations();
    WX::register_prusaslicer_url();

    platform_services.set_main_thread_dispatcher(std::make_unique<WXMainThreadDispatcher>());

    // Before any window exists, so that a slicer whose server can't start exits cleanly.
    if (m_init_params.misc.test_mode) {
        m_test_mode = std::make_unique<Testing::TestMode>(
            m_init_params.misc.test_mode->port,
            m_init_params.misc.test_mode->password,
            m_test_dialogs
        );
        if (!m_test_mode->start()) {
            SetErrorExitCode(EXIT_FAILURE);
            return false;
        }
    }

    platform_services.set_secret_store(SecretStoreFactory::create_secret_store());
    // Reset Token store if Account not allowed in app_config
    if (!app_services.app_config().is_account_service_enabled()) {
        Biz::UserAccount::TokenStore::reset_all_modes();
    }
    platform_services.set_job_manager(
        std::make_unique<JobManager>(platform_services.main_thread_dispatcher())
    );

    platform_services.set_app_config_provider(std::make_unique<AppConfigProvider>());

    platform_services.set_app_instance_message_handler(
        Biz::AppInstance::create_app_instance_message_handler(
            platform_services.main_thread_dispatcher()
        )
    );
    platform_services.app_instance_message_handler()
        .add_listener<Biz::Platform::IAppInstanceMessageContentListener>(this);

    m_thumbnail_image_generator = std::make_shared<Plater::ThumbnailImageGenerator>();

    m_project_interactor = std::make_unique<Biz::ProjectInteractor>(
        m_workbench,
        platform_services.main_thread_dispatcher(),
        *m_thumbnail_image_generator
    );

    m_account_service_switcher = std::make_unique<AccountServiceSwitcher>(
        app_services.app_config(),
        app_services.app_config_interactor(),
        make_account_service_backend(m_project_interactor->user_account_interactor())
    );
    app_services.set_account_service_switcher(m_account_service_switcher.get());

    auto undo_store_ptr{std::make_unique<Undo::Store>(*m_project_interactor)};
    m_undo_store = undo_store_ptr.get();

    m_project_interactor->set_undo_provider(std::move(undo_store_ptr));

    m_thumbnail_store = std::make_shared<App::ThumbnailStore>(*m_project_interactor);
    platform_services.set_job_manager(
        std::make_unique<JobManager>(platform_services.main_thread_dispatcher())
    );
    m_thumbnail_store_updater =
        std::make_shared<App::ThumbnailStoreUpdater>(*m_thumbnail_image_generator, m_thumbnail_store);

    if (m_test_dialogs) {
        app_services.set_dialog_manager(std::make_unique<Testing::TestDialogManager>(m_test_dialogs));
    } else {
        app_services.set_dialog_manager(std::make_unique<WX::DialogManager>());
    }

    app_services.set_navigator(std::make_unique<Navigator>());
    Navigator& navigator{app_services.navigator()};

    app_services.set_pop_notification_center(
        std::make_unique<PopNotification::PopNotificationCenter>(*m_project_interactor.get())
    );

    m_legacy_preset_import = std::make_unique<
        LegacyImport::LegacyPresetImportController>(*m_project_interactor, navigator);
    app_services.set_legacy_preset_import(m_legacy_preset_import.get());

    app_services.set_mouse_3d_controller(
        std::make_unique<Mouse3D::Mouse3DController>(
            app_services.app_config(),
            app_services.app_config_interactor(),
            platform_services.main_thread_dispatcher()
        )
    );
    Bind(
        wxEVT_ACTIVATE_APP,
        [](wxActivateEvent& event)
        {
            AppServices::instance().mouse_3d_controller().set_application_active(event.GetActive());
            event.Skip();
        }
    );

    app_services.set_file_explorer_handler(std::make_unique<WX::FileExplorerHandler>());
    app_services.file_explorer_handler()
        .add_listener<Platform::IFileExplorerErrorListener>(
            &app_services.pop_notification_center()
        );
    platform_services.job_manager()
        .add_listener<Biz::Platform::JobManager::IJobManagerStatusChangedListener>(
            &app_services.pop_notification_center()
        );
    platform_services.job_manager()
        .create_job(
            "prune_webview_data",
            [](Biz::JThread::StopToken) { prune_stale_webview_data_dirs(); }
        )
        .start();
    platform_services.job_manager()
        .create_job(
            "prune_archive_workspaces",
            [](Biz::JThread::StopToken) { Biz::FileOpen::remove_stale_extractions(); }
        )
        .start();
    m_project_interactor->user_account_interactor()
        .add_listener<Biz::UserAccount::IUserAccountListener>(
            &app_services.pop_notification_center()
        );
    m_project_interactor->connect_message_handler()
        .add_listener<Biz::Connect::IConnectHandlerListener>(
            &app_services.pop_notification_center()
        );
    m_project_interactor->result_export_interactor()
        .add_listener<Biz::ResultExport::IResultExportFailedListener>(
            &app_services.pop_notification_center()
        );
    m_project_interactor->result_export_interactor()
        .add_listener<Biz::ResultExport::IResultExportWarningsListener>(
            &app_services.pop_notification_center()
        );
    m_project_interactor->physical_printer_interactor()
        .printer_preset_selector()
        .add_listener<Biz::Preset::IPrinterPresetSelectorListener>(
            &app_services.pop_notification_center()
        );
    PresetUpdater::ControllerEnvironment preset_updater_environment;
    preset_updater_environment.timer_queue = &platform_services.timer_queue();
    preset_updater_environment.online_allowed =
        []() { return AppServices::instance().app_config().get<bool>("enable_preset_update"); };
    preset_updater_environment.request_render = []()
    {
        Biz::Platform::PlatformServices::instance().render_request_handler().request_render();
    };

    app_services.set_preset_updater_controller(
        std::make_unique<PresetUpdater::PresetUpdaterController>(
            m_project_interactor->preset_updater_interactor(),
            std::move(preset_updater_environment)
        )
    );

    PresetUpdater::PresetUpdaterController& preset_updater_controller =
        app_services.preset_updater_controller();
    preset_updater_controller.set_forced_state_callback(
        [this](bool has_forced) { on_preset_updater_forced_state(has_forced); }
    );
    preset_updater_controller.set_show_dialog_callback(
        [this, &navigator]()
        {
            if (m_init_completed) {
                navigator.set_modal_dialog(ModalDialog::PresetUpdater);
            } else {
                m_loading_module->set_opened_preset_updater(true);
            }
        }
    );
    preset_updater_controller.set_presets_installed_callback(
        [this]()
        {
            if (m_init_completed) {
                m_project_interactor->preset_interactor().load_preset_bundle(m_bundle_paths);
                // A vendor installed now can have favorites an earlier version stored.
                use_root_ids_for_material_favorites(m_project_interactor->preset_interactor());
                return;
            }
            // Whether the install cleared the forced state is the check's answer to give, not ours:
            // it reports presets installed even when some of the vendors failed.
            AppServices::instance().preset_updater_controller().start();
        }
    );

    m_loading_module =
        std::make_unique<LoadingRenderModule>(preset_updater_controller, navigator);

    m_project_saver = std::make_shared<ProjectSaver>(*m_project_interactor, *m_thumbnail_store);

    m_main_frame = new MainFrame(m_workbench, *m_project_interactor, navigator, m_project_saver);
    if (m_init_params.misc.test_mode) {
        m_main_frame->show_testing_title(m_init_params.misc.test_mode->port);
        Yoga::Item::set_test_mode(true);
    }
#ifdef WIN32
    // Another instance may send its files as soon as init() lets it find this window.
    register_win32_instance_message_handler();
#endif
    platform_services.app_instance_message_handler().init(m_main_frame->GetHandle());
    Platform::WX::WXRenderCanvas& canvas = m_main_frame->get_render_canvas();
    m_gl_context                         = canvas.release_context();
    platform_services.set_render_request_handler(&canvas);

    // Queued as early as it can be: the job manager reports through the render request handler,
    // which only exists now, and nothing preset related has been touched yet.
    preset_updater_controller.start();

    navigator.set_canvas(canvas);

    canvas.set_render_module(m_loading_module.get());

    m_main_frame->update_graphics_settings();

    // The main thread dispatcher is drained from the canvas only once the window is up, so the
    // answer of the check started above cannot arrive before this point.
    m_main_frame->Show();

    if (m_test_mode) {
        m_test_mode->attach(canvas, navigator);
    }

    return true;
}

void DesktopApp::on_preset_updater_forced_state(bool has_forced)
{
    if (!has_forced) {
        finish_init();
        return;
    }

    // Past the loading module the preset updater asks for its own dialog through the navigator.
    if (m_init_completed) {
        return;
    }

    if (m_splash_screen) {
        m_splash_screen->Destroy();
    }
    m_loading_module->set_opened_preset_updater(true);
}

void DesktopApp::finish_init()
{
    if (m_init_completed) {
        return;
    }
    m_init_completed = true;

    auto& app_services{AppServices::instance()};
    auto& platform_services{Biz::Platform::PlatformServices::instance()};

    const wxString dots = WX::from_u8("...");

    auto& preset_interactor = m_project_interactor->preset_interactor();

    preset_interactor.print_tool_cbi().set_app_config_cbol(
        app_services.app_config_interactor().app_config_cbi().config_box_list()
    );

    // load new presets
    m_bundle_paths = Biz::Preset::IO::BundlePaths::make_standard_runtime();
    m_bundle_paths.user_printer_configs = true;

    try {
        preset_interactor.load_preset_bundle(m_bundle_paths);
    } catch (const fs::filesystem_error& filesystem_error) {
        if (m_splash_screen) {
            m_splash_screen->Destroy();
        }

        const std::string message =
            // TRN Error dialog shown at startup. The path of the folder follows on the next line.
            Biz::_u8L("PrusaSlicer could not copy the system presets into its data folder:")
            + "\n"
            + m_bundle_paths.local_bundle_path
            + "\n\n"
            + Biz::_u8L(
                "Make sure the folder is writable, the disk is not full and the folder path is not too long."
            )
            + "\n\n"
            + Biz::_u8L("Details:")
            + "\n"
            + filesystem_error.what()
            + "\n\n"
            + Biz::_u8L("PrusaSlicer will close.");

        app_services.dialog_manager()
            .show_error_dialog(message, Biz::_u8L("PrusaSlicer - Loading presets failed"));
        m_main_frame->Close(true);

        return;
    }

    use_root_ids_for_material_favorites(preset_interactor);

    m_project_interactor->matdb_interactor().init_client();

    if (m_splash_screen)
        m_splash_screen->SetText(WX::_L("Initializing prepare mode") + dots);

    auto font_manager = std::make_unique<Biz::WX::FontManager>(data_dir());

    m_plater_module = std::make_unique<Plater::PlaterRenderModule>(
        m_workbench,
        *m_project_interactor,
        *m_undo_store,
        m_thumbnail_store,
        m_thumbnail_store_updater,
        m_thumbnail_image_generator,
        std::move(font_manager),
        m_project_saver
    );

    if (m_splash_screen)
        m_splash_screen->SetText(WX::_L("Initializing preview mode") + dots);

    m_preview_module = std::make_unique<Preview::PreviewRenderModule>(
        m_workbench,
        *m_project_interactor,
        *m_undo_store,
        m_thumbnail_store,
        m_thumbnail_store_updater,
        m_thumbnail_image_generator,
        m_plater_module.get(),
        &m_plater_module->plugin_system(),
        m_project_saver
    );

    m_project_interactor->removable_drive_service().add_status_listener(
        &app_services.pop_notification_center()
    );

    m_project_interactor->set_dialog_provider(&app_services.dialog_manager());

    preset_interactor.set_dialog_manager(&app_services.dialog_manager());

    // The first project gets the stored selection, otherwise the favorite printer.
    preset_interactor.keep_last_selection_for_new_projects(
        std::function<std::vector<Biz::Preset::FavoritePrinter>()>{&favorite_printers}
    );
    preset_interactor.read_preset_selection();
    m_project_interactor->new_project();

    const Biz::Preset::PresetStateRestoreReport preset_state_report =
        preset_interactor.restore_preset_selection();

    handle_previous_crash_recovery(app_services.app_config());
    report_settings_load(app_services.app_config());
    report_preset_state_restore(preset_state_report);
    report_preset_value_issues();

    Platform::WX::WXRenderCanvas& canvas = m_main_frame->get_render_canvas();

    Navigator& navigator{AppServices::instance().navigator()};
    navigator.on_init(*m_plater_module, *m_preview_module, canvas, m_project_interactor.get());
    m_project_interactor->file_opening_interactor().set_archive_dialog(
        [&navigator](
            std::vector<Biz::FileOpen::ArchiveFile> files,
            Biz::FileOpen::OpenFilesOptions options,
            Biz::FileOpen::ArchiveSelectionDone done
        ) { return navigator.confirm_open_files(std::move(files), options, std::move(done)); }
    );

    // Closed before the module goes, so the model stops counting it as an open dialog.
    m_loading_module->set_opened_preset_updater(false);

    // set_next_render_module, because the plater has to be initialized before it is handed a
    // screen size. The swap itself is done at the end of the frame rendered below, which is why
    // the module is kept alive: the canvas still points at it until then.
    // Rendered here and not just requested: render_module_switched below reads the current one.
    canvas.set_next_render_module(m_plater_module.get());
    canvas.render();
    canvas.request_render();

    // The main frame was shown while the preset updater module was the active one, so the
    // shortcuts of the plater have to be picked up now.
    if (navigator.callbacks().render_module_switched) {
        navigator.callbacks().render_module_switched();
    }

    m_project_interactor->user_account_interactor()
        .add_listener<Biz::UserAccount::IUserAccountListener>(m_main_frame);

    m_project_interactor->user_account_interactor().init(app_services.app_config().is_account_usable());

    m_prusalink_storage_listener =
        std::make_unique<PrintHost::PrusaLinkStorageListener>(*m_project_interactor.get());
    platform_services.job_manager()
        .add_listener<Biz::Platform::JobManager::IJobManagerStatusChangedListener>(
            m_prusalink_storage_listener.get()
        );

    app_services.pop_notification_center().set_switch_left_tab_fn(
        std::bind(
            &MainFrame::switch_left_tab,
            m_main_frame,
            std::placeholders::_1,
            std::placeholders::_2
        )
    );
    app_services.pop_notification_center().set_open_invalid_data_dialog_fn(
        [&navigator]() { navigator.set_modal_dialog(ModalDialog::InvalidData); }
    );
    app_services.pop_notification_center().set_open_plugin_marketplace_fn(
        [this]()
        {
            AppServices::instance().dialog_manager().show_webview_dialog(
                std::make_unique<Browser::BrowserLogicPluginMarketplace>(
                    *m_project_interactor,
                    m_plater_module->plugin_system()
                ),
                m_project_interactor.get()
            );
        }
    );

    m_plater_module->plugin_system().add_listener<Lua::IPluginInstallationListener>(
        &app_services.pop_notification_center()
    );

#ifdef WIN32
    m_main_frame->register_win32_callbacks();
#endif

    m_mouse_3d_backend = Mouse3DBackendFactory::create_mouse_3d_backend(
        app_services.mouse_3d_controller(),
        platform_services.main_thread_dispatcher()
    );

    if (m_splash_screen)
        m_splash_screen->Destroy();

#if !defined(__linux)
    // Initial repaint
    canvas.render();
#endif

#ifdef WIN32
    register_win32_device_notification_event();
#endif // WIN32

    m_project_interactor->backup_store().start_crash_detection();

    for (int i = 0; i < m_init_params.argc; ++i) {
        std::string arg(m_init_params.argv[i]);
        if (boost::starts_with(arg, "prusaslicer://open")) {
            m_project_interactor->on_download_models({std::move(arg)});
        }
    }

    // The command line first, then what the operating system or another instance sent meanwhile.
    m_open_requests.start(
        [this](std::vector<fs::path> paths, std::function<void()> done)
        { open_batch(std::move(paths), std::move(done)); }
    );

    // Last: the application is up, so the check can report what it finds without being in the way.
    app_services.preset_updater_controller().start_background_check();
}

DesktopApp::~DesktopApp()
{
    m_settings_save_timer.Stop();
    // First: a plan job of an import may still run, and its result or a confirmed write may be
    // queued; they must do nothing on the teardown below, nor when platform close drains the main
    // thread dispatcher.
    if (m_legacy_preset_import) {
        m_legacy_preset_import->shut_down();
    }
    // Here and not only when the settings are destroyed at exit, so that a failure in the
    // teardown below does not lose them. The final attempt: it waits longer for another instance
    // which saves the same files, as what it does not save is lost.
    AppServices::instance().save_before_exit();
    if (m_project_interactor
        && m_project_interactor->preset_interactor().save_user_preset_state(
               Biz::Utils::SaveAttempt::Final
           ) != Biz::Preset::PresetStateSaveResult::Saved)
    {
        SPDLOG_ERROR(
            "The printers and the selected presets changed since the last save are lost: they "
            "could not be stored before the application closed."
        );
    }

    m_test_mode.reset();
    m_mouse_3d_backend.reset();

    // Before m_project_interactor, which owns the interactor the model listens to and calls into.
    AppServices& app_services = AppServices::instance();
    if (app_services.has_preset_updater_controller()) {
        app_services.preset_updater_controller().shutdown();
        app_services.navigator().shutdown();
    }
    // Before Biz::Platform::close(). It only closes the main thread dispatcher: the job manager
    // and the timer queue stay until the static platform services are destroyed.
    if (m_plater_module) {
        m_plater_module->shutdown();
    }
    if (m_project_interactor) {
        m_project_interactor->file_opening_interactor().set_archive_dialog(nullptr);
    }

    Biz::Platform::close();
    // Again after the teardown above and the drain of the dispatcher, which may change settings:
    // when Windows ends the session, wx ends the process with exit() after it destroys the
    // application, without a return to main(). Before the jobs are joined, which can take a while,
    // so that a session end which does not wait for the join still has the settings and the logs.
    AppServices::instance().save_before_exit();
    flush_logs();
    // After platform close, so that the results of the stopped jobs are rejected and do not run.
    // Before the project interactor, the static services and the other statics are destroyed,
    // which the jobs can use on their threads: e.g. a download batch reads the download folder
    // from the platform services for each file.
    if (Biz::Platform::PlatformServices::instance().has_job_manager()) {
        Biz::Platform::PlatformServices::instance().job_manager().cancel_all_jobs();
    }
    // After platform close drained and closed the main thread dispatcher: no callback of the
    // import runs any more.
    AppServices::instance().set_legacy_preset_import(nullptr);
    // What the stopped jobs logged.
    flush_logs();
}

int DesktopApp::OnExit()
{
    // Also called when Windows ends the session and wx then ends the process itself.
    AppServices::instance().save_before_exit();
    return wxApp::OnExit();
}

#ifdef __APPLE__
void DesktopApp::OSXOnWillTerminate()
{
    // As wxWidgets does: the end of the session closes the main window.
    wxApp::OSXOnWillTerminate();
    // macOS ends the process after this notice when it terminates the application (also before
    // OnInit() created the window), without a return to main().
    AppServices::instance().save_before_exit();
}
#endif

void DesktopApp::init_translations()
{
    AppConfig& app_config = AppServices::instance().app_config();
    // Get the active language from PrusaSlicer.ini, or empty string if the key does not exist.
    std::string language             = app_config.get<std::string>("translation_language");
    std::string language_description = localization().language_description(language);
    if (!language.empty())
        SPDLOG_TRACE("translation_language provided by PrusaSlicer.ini: {}", language_description);

    if (!localization().set_language(language)) {
        // Loading the language dictionary failed.
        wxString message =
            WX::format_wxstr("Switching PrusaSlicer to language %1% failed.", language_description);
#if !defined(_WIN32) && !defined(__APPLE__)
        // likely some linux system
        message +=
            "\n"
            + WX::format_wxstr(
                (
                    "You may need to reconfigure the missing locales, likely by running the %1% and %2% commands.\n"
                ),
                "\"locale-gen\"",
                "\"dpkg-reconfigure locales\""
            );
#endif
        message += WX::from_u8("\n\nApplication will close.");
        wxMessageBox(
            message,
            WX::from_u8("PrusaSlicer - Switching language failed"),
            wxOK | wxICON_ERROR
        );

        // std::exit() destroys the static objects without returning to main(), see
        // AppServices::save_before_exit().
        AppServices::instance().save_before_exit();
        std::exit(EXIT_FAILURE);
    } else if (!language.empty() && language != localization().active_language()) {
        // Loading the language dictionary failed.
        wxString message =
            WX::format_wxstr("Switching PrusaSlicer to language %1% failed.", language_description);
        message += WX::from_u8("\n\n")
            + WX::format_wxstr(
                       localization().is_alternative_language() ?
                           "Application is started in alternative language %1%." :
                           "Application is started in system language %1%.",
                       localization().active_language()
            );
        wxMessageBox(
            message,
            WX::from_u8("PrusaSlicer - Switching language"),
            wxOK | wxICON_WARNING
        );
        app_config.set(
            "translation_language",
            localization().language_description(localization().active_language())
        );
        app_config.save();
    }
}

void DesktopApp::handle_previous_crash_recovery(AppConfig& app_config)
{
    if (const std::string crash_reason = app_config.get<std::string>("crash_reason");
        !crash_reason.empty())
    {
        const std::string opt_key =
            crash_reason == "splashscreen_pos" ? "show_splash_screen" : "restore_win_position";
        const std::string opt_name = app_config.get_config_box().find(opt_key).item->def().label;
        const std::string preferences_item = Biz::_u8(opt_name);

        const std::string msg = fmt::format(
            fmt::runtime(
                Biz::_u8L(
                    "PrusaSlicer crashed last time when attempting to set window position or size.\n"
                    "We are sorry for the inconvenience, it unfortunately happens with certain multiple-monitor setups.\n"
                    "More precise reason for the crash: \"{0}\".\n"
                    "For more information see our GitHub issue tracker: \"{1}\" and \"{2}\"\n\n"
                    "To avoid this problem, Preferences option \"{3}\" was disabled.\n"
                    "Otherwise, the application will most likely crash again next time."
                )
            ),
            "<b>" + crash_reason + "</b>",
            "<a href=http://github.com/prusa3d/PrusaSlicer/issues/2939>#2939</a>",
            "<a href=http://github.com/prusa3d/PrusaSlicer/issues/5573>#5573</a>",
            "<b>" + preferences_item + "</b>"
        );

        AppServices::instance().dialog_manager().show_info_dialog(
            msg,
            Biz::_u8L("PrusaSlicer started after a crash"),
            true
        );

        app_config.resolve_crash();
    }
}

void DesktopApp::report_preset_state_restore(const Biz::Preset::PresetStateRestoreReport& report)
{
    using Slot = Biz::Preset::PresetStateRestoreReport::Slot;
    if (report.empty()) {
        return;
    }

    std::vector<std::string> paragraphs;
    if (!report.printer_configs_error.empty()) {
        if (!report.printer_configs_copy.empty()) {
            paragraphs.push_back(
                fmt::format(
                    fmt::runtime(
                        Biz::_u8L(
                            // TRN {0} is a file name.
                            "The file of your printer configurations could not be read. It was "
                            "kept as {0} in the folder of the configurations, and the printers "
                            "start from the vendor profiles."
                        )
                    ),
                    report.printer_configs_copy
                )
            );
        } else {
            paragraphs.push_back(
                Biz::_u8L(
                    "The file of your printer configurations could not be read. It is kept "
                    "unchanged, so changes of the printers are not saved in this session."
                )
            );
        }
    }
    if (!report.not_loaded_printer_configs.empty()) {
        std::vector<std::string> names;
        for (const Biz::Preset::IO::NotLoadedPrinterConfig& config :
             report.not_loaded_printer_configs)
        {
            // TRN A printer configuration without a name, in a list of printers.
            names.push_back(config.name.empty() ? Biz::_u8L("unnamed") : config.name);
        }
        paragraphs.push_back(
            fmt::format(
                fmt::runtime(
                    Biz::_u8L(
                        // TRN {0} is a list of printer names.
                        "These printers are not available with the installed profiles and "
                        "stay stored: {0}."
                    )
                ),
                boost::algorithm::join(names, ", ")
            )
        );
    }
    if (!report.selection_error.empty()) {
        paragraphs.push_back(
            Biz::_u8L(
                "The last selected printer and presets could not be read, the default printer is "
                "selected."
            )
        );
    }
    if (!report.not_restored_presets.empty()) {
        std::vector<std::string> names;
        for (const auto& preset : report.not_restored_presets) {
            std::string label;
            switch (preset.slot) {
            case Slot::PrinterConfig:
                // TRN Label of a printer in a list of what could not be restored.
                label = Biz::_u8L("Printer");
                break;
            case Slot::Printer:
                // TRN Label of a printer preset in a list of what could not be restored.
                label = Biz::_u8L("Printer preset");
                break;
            case Slot::Print:
                // TRN Label of a print preset in a list of what could not be restored.
                label = Biz::_u8L("Print preset");
                break;
            case Slot::ToolPrint:
                label = fmt::format(
                    // TRN Label of a tool preset in a list of what could not be restored. {0} is
                    // the number of the tool.
                    fmt::runtime(Biz::_u8L("Tool {0} preset")),
                    preset.index + 1
                );
                break;
            case Slot::Material:
                label = fmt::format(
                    // TRN Label of a material preset in a list of what could not be restored. {0}
                    // is the number of the material slot.
                    fmt::runtime(Biz::_u8L("Material {0}")),
                    preset.index + 1
                );
                break;
            }
            names.push_back(label + ": " + preset.name);
        }
        paragraphs.push_back(
            fmt::format(
                fmt::runtime(
                    Biz::_u8L(
                        // TRN {0} is a list of presets, each one with its label.
                        "These last selected presets are not available any more, the defaults "
                        "of the printer are selected instead: {0}."
                    )
                ),
                boost::algorithm::join(names, "; ")
            )
        );
    }

    AppServices::instance().pop_notification_center().upsert_notification(
        PopNotification::PopNotificationData{
            PopNotification::PopNotificationType::Custom,
            PopNotification::PopNotificationLevel::Warning,
            std::chrono::seconds{0},
            PopNotification::PopNotificationLayoutText{boost::algorithm::join(paragraphs, "\n\n")}
        },
        PopNotification::never_equal_matcher
    );
}

void DesktopApp::report_preset_value_issues()
{
    // The notifications exist once the presets are loaded.
    if (!m_init_completed) {
        return;
    }
    const std::vector<Biz::Preset::PresetValueIssue> issues =
        Biz::Preset::take_new_preset_value_issues();
    if (issues.empty()) {
        return;
    }

    constexpr std::size_t max_lines = 10;
    const Biz::Preset::PresetValueIssueLines described =
        Biz::Preset::describe_preset_value_issues(issues, max_lines);
    std::string text =
        Biz::_u8L(
            "Some values of the presets cannot be used. These settings have their built-in "
            "default, not the value of the parent preset:"
        )
        + "\n"
        + boost::algorithm::join(described.lines, "\n");
    if (described.omitted > 0) {
        text +=
            "\n"
            + fmt::format(
                // TRN {0} is a number of further values that cannot be used.
                fmt::runtime(Biz::_u8L("and {0} more, see the log.")),
                described.omitted
            );
    }

    AppServices::instance().pop_notification_center().upsert_notification(
        PopNotification::PopNotificationData{
            PopNotification::PopNotificationType::Custom,
            PopNotification::PopNotificationLevel::Warning,
            std::chrono::seconds{0},
            PopNotification::PopNotificationLayoutText{text}
        },
        PopNotification::never_equal_matcher
    );
}

void DesktopApp::save_user_preset_state()
{
    if (!m_project_interactor) {
        return;
    }
    using Biz::Preset::PresetStateSaveResult;
    const PresetStateSaveResult result =
        m_project_interactor->preset_interactor().save_user_preset_state();
    // Tried again every second: told once per run.
    std::string message;
    if (result == PresetStateSaveResult::Failed && !m_preset_state_save_failure_reported) {
        m_preset_state_save_failure_reported = true;
        message                              = Biz::_u8L(
            "Your printers and the selected presets could not be saved. PrusaSlicer keeps "
                                         "trying; the log tells why."
        );
    } else if (result == PresetStateSaveResult::NewerVersion
               && !m_preset_state_newer_version_reported)
    {
        m_preset_state_newer_version_reported = true;
        message                               = Biz::_u8L(
            "Your printers and the selected presets were saved by a newer version of "
                                          "PrusaSlicer. This version does not overwrite them, so the changes you make to them "
                                          "now are not kept after a restart."
        );
    }
    if (message.empty()) {
        return;
    }
    AppServices::instance().pop_notification_center().upsert_notification(
        PopNotification::PopNotificationData{
            PopNotification::PopNotificationType::Custom,
            PopNotification::PopNotificationLevel::Warning,
            std::chrono::seconds{0},
            PopNotification::PopNotificationLayoutText{message}
        },
        PopNotification::never_equal_matcher
    );
}

void DesktopApp::report_settings_load(const AppConfig& app_config)
{
    using FileState                   = AppConfigLoadReport::FileState;
    const AppConfigLoadReport& report = app_config.load_report();
    if (report.empty()) {
        return;
    }

    std::string message;
    switch (report.file_state) {
    case FileState::Loaded:
        break;
    case FileState::RestoredFromBackup:
        message += Biz::_u8L(
            "The settings file was damaged or missing. PrusaSlicer restored the settings from the "
            "last backup copy it saved, so the latest changes may be missing."
        );
        break;
    case FileState::Unreadable:
        message += Biz::_u8L(
            "The settings file could not be read and there is no usable backup copy of it. "
            "PrusaSlicer starts with default settings."
        );
        break;
    }

    if (!report.unreadable_keys.empty()) {
        const std::map<std::string, std::string> advanced_names{
            // TRN Settings which could not be read at startup, in a list of setting names.
            {"app_settings_advanced",
             Biz::_u8L("favorite presets, recent projects and dialog positions")},
            // TRN Settings which could not be read at startup, in a list of setting names.
            {"app_settings_advanced.printer_favorite_presets", Biz::_u8L("favorite printers")},
            // TRN Settings which could not be read at startup, in a list of setting names.
            {"app_settings_advanced.printer_favorite_config_ids", Biz::_u8L("favorite printers")},
            // TRN Settings which could not be read at startup, in a list of setting names.
            {"app_settings_advanced.printer_favorite_configs", Biz::_u8L("favorite printers")},
            // TRN Settings which could not be read at startup, in a list of setting names.
            {"app_settings_advanced.material_favorite_presets", Biz::_u8L("favorite materials")},
            // TRN Settings which could not be read at startup, in a list of setting names.
            {"app_settings_advanced.recent_projects", Biz::_u8L("recent projects")},
            // TRN Settings which could not be read at startup, in a list of setting names.
            {"app_settings_advanced.pinned_dialogs", Biz::_u8L("some or all dialog positions")},
        };
        std::vector<std::string> names;
        // Several members share a name, e.g. those of the favorite printers: it is listed once.
        const auto add_name = [&names](std::string name)
        {
            if (std::ranges::find(names, name) == names.end()) {
                names.push_back(std::move(name));
            }
        };
        for (const std::string& key : report.unreadable_keys) {
            if (const auto it = advanced_names.find(key); it != advanced_names.end()) {
                add_name(it->second);
                continue;
            }
            const Domain::ConfigItem* item = app_config.get_config_box().find(key).item;
            if (item != nullptr && !item->def().label.empty()) {
                add_name(Biz::_u8(item->def().label));
            } else {
                add_name(key);
            }
        }
        if (!message.empty()) {
            message += "\n\n";
        }
        message += fmt::format(
            fmt::runtime(
                Biz::_u8L("These settings could not be read and have their default values: {0}.")
            ),
            boost::algorithm::join(names, ", ")
        );
    }

    if (!report.kept_copies.empty()) {
        if (!message.empty()) {
            message += "\n\n";
        }
        message += fmt::format(
            fmt::runtime(
                Biz::_u8L(
                    "What was not loaded was kept in the folder of the settings as: {0}. Nothing "
                    "was deleted."
                )
            ),
            boost::algorithm::join(report.kept_copies, ", ")
        );
    }

    if (report.saving_disabled) {
        if (!message.empty()) {
            message += "\n\n";
        }
        message += Biz::_u8L(
            "PrusaSlicer could not keep a copy of the settings file, or its path is not a file. "
            "To not overwrite it, changes to the settings will not be saved in this session."
        );
    }

    AppServices::instance().dialog_manager().show_error_dialog(
        message,
        Biz::_u8L("PrusaSlicer - Settings not fully loaded")
    );
}

void DesktopApp::set_init_params(const InitParams& init_params)
{
    m_init_params = init_params;
    open_files(Biz::FileOpen::paths_from_command_line(m_init_params.input.input_files));
}

void DesktopApp::open_files(std::vector<fs::path> paths)
{
    m_open_requests.push(std::move(paths));
}

void DesktopApp::open_batch(std::vector<fs::path> paths, std::function<void()> done)
{
    const std::vector<fs::path> opened =
        m_project_interactor->file_opening_interactor().open_external(
            std::move(paths),
            [done = std::move(done)](Biz::FileOpen::FileLoadResult) { done(); }
        );
    if (opened.empty()) {
        return;
    }

    m_main_frame->switch_left_tab(LeftBarTabs::Slicing, std::string());
    // Like a drop: a loaded project selects itself.
    if (opened.size() != 1 || !Biz::FileLoadingLogic::is_project_file(opened.front().string())) {
        AppServices::instance().navigator().navigate_to_module_type(
            App::Render::ModuleType::Plater
        );
    }
}

void DesktopApp::on_open_models(const std::vector<fs::path>& paths)
{
    // Raised also when nothing can be opened, so that the user sees the notification why.
    if (const std::function<void()>& raise_app = m_project_interactor->raise_app_fn()) {
        raise_app();
    }
    open_files(paths);
}

void DesktopApp::handle_app_instance_message(const std::string& message)
{
    Biz::Platform::PlatformServices::instance()
        .app_instance_message_handler()
        .handle_message(message);
}

void DesktopApp::handle_HID_device_detached_event(const std::string& message)
{
    if (m_mouse_3d_backend != nullptr) {
        m_mouse_3d_backend->handle_hid_device_detached(message);
    }
}

void DesktopApp::handle_HID_device_attached_event(const std::string& message)
{
    if (m_mouse_3d_backend != nullptr) {
        m_mouse_3d_backend->handle_hid_device_attached(message);
    }
}

#ifdef WIN32
int DesktopApp::FilterEvent(wxEvent& event)
{
    // The 3Dconnexion driver sends mouse wheel events to the applications not registered at it,
    // which would zoom the scene.
    if (event.GetEventType() == wxEVT_MOUSEWHEEL
        && dynamic_cast<Platform::WX::WXRenderCanvas*>(event.GetEventObject()) != nullptr
        && AppServices::instance().has_mouse_3d_controller()
        && AppServices::instance().mouse_3d_controller().consume_driver_mouse_wheel_event())
    {
        return Event_Ignore;
    }

    return wxApp::FilterEvent(event);
}
#endif

void DesktopApp::handle_volumes_changed_event()
{
    m_project_interactor->handle_volumes_changed_event();
}

#ifdef __APPLE__
void DesktopApp::MacOpenFiles(const wxArrayString& file_names)
{
    std::vector<fs::path> paths;
    paths.reserve(file_names.size());
    for (const wxString& file_name : file_names) {
        paths.push_back(WX::into_path(file_name));
    }
    open_files(std::move(paths));
}

void DesktopApp::OSXStoreOpenFiles(const wxArrayString& file_names)
{
    // Queued like the events which come later, the base class would overwrite the previous one.
    MacOpenFiles(file_names);
}

void DesktopApp::MacOpenURL(const wxString& url)
{
    std::string narrow_url = WX::into_u8(url);
    if (boost::starts_with(narrow_url, "prusaslicer://login")) {
        m_project_interactor->user_account_interactor().on_log_in_code_response(narrow_url);
    } else if (boost::starts_with(narrow_url, "prusaslicer://open")) {
        m_project_interactor->on_download_models({std::move(narrow_url)});
    } else {
        SPDLOG_ERROR("MacOpenURL recieved improper URL: {}", Biz::AppInstance::redact_app_urls(narrow_url));
    }
}
#endif /* __APPLE__ */

} // namespace Slic3r::App::Desktop
