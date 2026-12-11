#include "Slic3r/App/AppConfig.hpp"

#include "Slic3r/Semver.hpp"
#include "Slic3r/Domain/ConfigDefUtils.hpp"

#include "Slic3r/Biz/I18N/I18N.hpp"
#include "Slic3r/Biz/Config/ConfigLoad.hpp"
#include "Slic3r/Biz/Config/ConfigSerialize.hpp"
#include "Slic3r/Biz/Network/ServiceConfig.hpp"

#include "Slic3r/App/Scene/Camera.hpp"
#include "Slic3r/App/Theme.hpp"
#include "Slic3r/App/AppServices.hpp"
#include "Slic3r/Biz/Network/ServerTrustStore.hpp"
#include "Slic3r/Biz/Utils/AtomicFile.hpp"
#include "Slic3r/Biz/Utils/FileLock.hpp"

#include "Slic3r/Directories.hpp"
#include "Slic3r/Log.hpp"
#include "Slic3r/Version.hpp"

#include "nlohmann/json.hpp"
#include "boost/filesystem.hpp"
#include "boost/system/error_code.hpp"
#include "boost/nowide/fstream.hpp"

#include <algorithm>
#include <array>
#include <ctime>
#include <optional>

using namespace Slic3r::Biz;

namespace Slic3r::App {

    void appconfig_config_init_fn(Domain::ConfigDefinitions& defs);

// The default favorites of SLA printers. Configs saved before they were added get them once, see
// AppConfig::handle_legacy_config().
static const std::vector<std::string> sla_favorite_params{
    "supports_enable",
    "support_tree_type",
    "support_points_density_relative",
    "pad_enable",
    "hollowing_enable"
};

AppSettings::AppSettings(const Domain::ConfigDefinitions& defs_appconfig) : ConfigBox(defs_appconfig, Domain::AppConfigLocation{}) {}

void appconfig_config_init_fn(Domain::ConfigDefinitions& defs)
{
    Domain::ConfigItemDef* def = nullptr;

    using Category = Domain::ConfigItemDef::Category;
    using GUIType = Domain::ConfigItemDef::GUIType;

    def = defs.add("show_splash_screen", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->gui_type = GUIType::checkbox;
    def->label = L("Show splashscreen");
    def->tooltip = L("Show splashscreen during application start.");
    def->category = Domain::ConfigItemDef::Category::AppConfig_General;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_General_Application;
    def->init_fn = []() { return Domain::ConfigValue(true); };

    def = defs.add("restore_win_position", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->gui_type = GUIType::checkbox;
    def->label = L("Restore window position on start");
    def->tooltip = L("Restore window position on start.");
    def->category = Domain::ConfigItemDef::Category::AppConfig_General;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_General_Application;
    def->init_fn = []() { return Domain::ConfigValue(true); };

    def = defs.add("crash_reason", typeid(std::string));
    def->location = Domain::AppConfigLocation{};
    def->category = Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(std::string()); };

    def = defs.add("mainframe_window_metrics", typeid(std::string));
    def->location = Domain::AppConfigLocation{};
    def->category = Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(std::string()); };

    def               = defs.add("theme", typeid(Domain::EnumWrapper));
    def->location     = Domain::AppConfigLocation{};
    def->label        = L("Theme");
    def->category     = Domain::ConfigItemDef::Category::AppConfig_General;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_General_Application;
    def->gui_type     = GUIType::combobox;
    def->tooltip      = L("Application theme");
    def->init_fn      = Domain::init_with(
        Theme::Style::Dark,
        {
            {int(Theme::Style::Dark), "dark", def->L_CONTEXT("Dark", "Theme")},
            {int(Theme::Style::Light), "light", def->L_CONTEXT("Light", "Theme")},
        }
    );

    def               = defs.add("mouse_navigation_scheme", typeid(Domain::EnumWrapper));
    def->location     = Domain::AppConfigLocation{};
    def->label        = L("Mouse navigation");
    def->category     = Domain::ConfigItemDef::Category::AppConfig_General;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_General_Application;
    def->gui_type     = GUIType::combobox;
    def->tooltip      = L("Controls how mouse buttons orbit, pan and select in the 3D scene");
    def->init_fn      = Domain::init_with(
        MouseNavigationScheme::PrusaSlicer,
        {
            {int(MouseNavigationScheme::PrusaSlicer),
             "prusaslicer",
             def->L_CONTEXT("PrusaSlicer", "Mouse navigation scheme")},
            {int(MouseNavigationScheme::Tinkercad),
             "tinkercad",
             def->L_CONTEXT("Tinkercad", "Mouse navigation scheme")},
            {int(MouseNavigationScheme::Blender),
             "blender",
             def->L_CONTEXT("Blender", "Mouse navigation scheme")},
            {int(MouseNavigationScheme::SolidWorks),
             "solidworks",
             def->L_CONTEXT("SolidWorks", "Mouse navigation scheme")},
            {int(MouseNavigationScheme::Fusion),
             "fusion",
             def->L_CONTEXT("Fusion", "Mouse navigation scheme")},
        }
    );

    def               = defs.add("transparent_window_alpha", typeid(double));
    def->location     = Domain::AppConfigLocation{};
    def->label        = L("Sidebars transparency");
    def->category     = Domain::ConfigItemDef::Category::AppConfig_General;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_General_Application;
    def->gui_type     = Domain::ConfigItemDef::GUIType::f_enum_open;
    def->tooltip      = L(
        "Sidebar windows transparency. Select from the predefined values or input the needed value.\n"
             "Allowed alpha range is [0.5; 1.0]."
    );
    def->min = 0.5;
    def->max = 1.;
    def->choices =
        {{1., L("Solid")}, {0.85, L("Subtle")}, {0.7, L("Balanced")}, {0.55, L("Glass")}};
    def->init_fn = Domain::init_with(1.);

    def               = defs.add("camera_projection_type", typeid(Domain::EnumWrapper));
    def->location     = Domain::AppConfigLocation{};
    def->label        = L("Camera projection");
    def->category     = Domain::ConfigItemDef::Category::AppConfig_General;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_General_Application;
    def->gui_type     = GUIType::combobox;
    def->tooltip      = L("Default camera projection type");
    def->init_fn      = Domain::init_with(
        Scene::CameraProjectionType::Perspective,
        {
            {int(Scene::CameraProjectionType::Perspective), "perspective", def->L_CONTEXT("Perspective", "Camera projection")},
            {int(Scene::CameraProjectionType::Orthographic), "orthographic", def->L_CONTEXT("Orthographic", "Camera projection")},
        }
    );

    def = defs.add("reverse_mouse_wheel_zoom", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->gui_type = GUIType::checkbox;
    def->label = L("Reverse direction of zoom with mouse wheel");
    def->tooltip = L("If enabled, reverses the direction of zoom with mouse wheel");
    def->category = Domain::ConfigItemDef::Category::AppConfig_General;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_General_Application;
    def->init_fn = []() { return Domain::ConfigValue(false); };

    def           = defs.add("scroll_wheel_changes_value", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->gui_type = GUIType::checkbox;
    def->label    = L("Scroll wheel changes value");
    def->tooltip  = L(
        "If enabled, the mouse scroll wheel changes the value of the input field or combo box "
        "under the cursor."
    );
    def->category     = Domain::ConfigItemDef::Category::AppConfig_General;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_General_Application;
    def->init_fn      = []() { return Domain::ConfigValue(true); };

    def           = defs.add("use_free_camera", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->gui_type = GUIType::checkbox;
    def->label    = L("Use free camera");
    def->tooltip  = L(
        "If enabled, the mouse rotates the camera freely in all directions (trackball). "
         "If not enabled, the camera keeps the Z axis pointing up (turntable)."
    );
    def->category     = Domain::ConfigItemDef::Category::AppConfig_General;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_General_Application;
    def->init_fn      = []() { return Domain::ConfigValue(false); };

    def               = defs.add("mouse_3d_translation_speed", typeid(double));
    def->location     = Domain::AppConfigLocation{};
    def->gui_type     = GUIType::textfield;
    def->label        = L("Translation");
    def->tooltip      = L("Speed of moving the view with the 3D mouse.");
    def->category     = Domain::ConfigItemDef::Category::AppConfig_Mouse3D;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_Mouse3D_Speed;
    def->order        = 0;
    def->min          = 0.1;
    def->max          = 30.;
    def->init_fn      = []() { return Domain::ConfigValue(1.); };

    def               = defs.add("mouse_3d_rotation_speed", typeid(double));
    def->location     = Domain::AppConfigLocation{};
    def->gui_type     = GUIType::textfield;
    def->label        = L("Rotation");
    def->tooltip      = L("Speed of rotating the view with the 3D mouse.");
    def->category     = Domain::ConfigItemDef::Category::AppConfig_Mouse3D;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_Mouse3D_Speed;
    def->order        = 1;
    def->min          = 0.1;
    def->max          = 30.;
    def->init_fn      = []() { return Domain::ConfigValue(1.); };

    def               = defs.add("mouse_3d_zoom_speed", typeid(double));
    def->location     = Domain::AppConfigLocation{};
    def->gui_type     = GUIType::textfield;
    def->label        = L("Zoom");
    def->tooltip      = L("Speed of zooming the view with the 3D mouse.");
    def->category     = Domain::ConfigItemDef::Category::AppConfig_Mouse3D;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_Mouse3D_Speed;
    def->order        = 2;
    def->min          = 0.1;
    def->max          = 30.;
    def->init_fn      = []() { return Domain::ConfigValue(1.); };

    def           = defs.add("mouse_3d_translation_deadzone", typeid(double));
    def->location = Domain::AppConfigLocation{};
    def->gui_type = GUIType::textfield;
    def->label    = L("Translation/Zoom");
    def->tooltip =
        L("Motions of the 3D mouse moving or zooming the view below this value are ignored.");
    def->category     = Domain::ConfigItemDef::Category::AppConfig_Mouse3D;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_Mouse3D_Deadzone;
    def->order        = 0;
    def->min          = 0.;
    def->max          = 0.2;
    def->init_fn      = []() { return Domain::ConfigValue(0.); };

    def           = defs.add("mouse_3d_rotation_deadzone", typeid(double));
    def->location = Domain::AppConfigLocation{};
    def->gui_type = GUIType::textfield;
    def->label    = L("Rotation");
    def->tooltip  = L("Motions of the 3D mouse rotating the view below this value are ignored.");
    def->category = Domain::ConfigItemDef::Category::AppConfig_Mouse3D;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_Mouse3D_Deadzone;
    def->order        = 1;
    def->min          = 0.;
    def->max          = 0.2;
    def->init_fn      = []() { return Domain::ConfigValue(0.); };

    def           = defs.add("mouse_3d_swap_yz", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->gui_type = GUIType::checkbox;
    def->label    = L("Swap Y/Z axes");
    def->tooltip =
        L("Swaps the Y and Z axes of the 3D mouse for both moving and rotating the view.");
    def->category     = Domain::ConfigItemDef::Category::AppConfig_Mouse3D;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_Mouse3D_Options;
    def->order        = 0;
    def->init_fn      = []() { return Domain::ConfigValue(false); };

    def               = defs.add("mouse_3d_invert_x", typeid(bool));
    def->location     = Domain::AppConfigLocation{};
    def->gui_type     = GUIType::checkbox;
    def->label        = L("Invert X axis");
    def->tooltip      = L("Inverts pushing the cap of the 3D mouse left and right.");
    def->category     = Domain::ConfigItemDef::Category::AppConfig_Mouse3D;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_Mouse3D_Options;
    def->order        = 1;
    def->init_fn      = []() { return Domain::ConfigValue(false); };

    def               = defs.add("mouse_3d_invert_y", typeid(bool));
    def->location     = Domain::AppConfigLocation{};
    def->gui_type     = GUIType::checkbox;
    def->label        = L("Invert Y axis");
    def->tooltip      = L("Inverts pushing the cap of the 3D mouse forward and backward.");
    def->category     = Domain::ConfigItemDef::Category::AppConfig_Mouse3D;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_Mouse3D_Options;
    def->order        = 2;
    def->init_fn      = []() { return Domain::ConfigValue(false); };

    def               = defs.add("mouse_3d_invert_z", typeid(bool));
    def->location     = Domain::AppConfigLocation{};
    def->gui_type     = GUIType::checkbox;
    def->label        = L("Invert Z axis");
    def->tooltip      = L("Inverts pulling the cap of the 3D mouse up and pushing it down.");
    def->category     = Domain::ConfigItemDef::Category::AppConfig_Mouse3D;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_Mouse3D_Options;
    def->order        = 3;
    def->init_fn      = []() { return Domain::ConfigValue(false); };

    def               = defs.add("mouse_3d_invert_yaw", typeid(bool));
    def->location     = Domain::AppConfigLocation{};
    def->gui_type     = GUIType::checkbox;
    def->label        = L("Invert yaw axis");
    def->tooltip      = L("Inverts twisting the cap of the 3D mouse.");
    def->category     = Domain::ConfigItemDef::Category::AppConfig_Mouse3D;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_Mouse3D_Options;
    def->order        = 4;
    def->init_fn      = []() { return Domain::ConfigValue(false); };

    def               = defs.add("mouse_3d_invert_pitch", typeid(bool));
    def->location     = Domain::AppConfigLocation{};
    def->gui_type     = GUIType::checkbox;
    def->label        = L("Invert pitch axis");
    def->tooltip      = L("Inverts tilting the cap of the 3D mouse forward and backward.");
    def->category     = Domain::ConfigItemDef::Category::AppConfig_Mouse3D;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_Mouse3D_Options;
    def->order        = 5;
    def->init_fn      = []() { return Domain::ConfigValue(false); };

    def               = defs.add("mouse_3d_invert_roll", typeid(bool));
    def->location     = Domain::AppConfigLocation{};
    def->gui_type     = GUIType::checkbox;
    def->label        = L("Invert roll axis");
    def->tooltip      = L("Inverts tilting the cap of the 3D mouse left and right.");
    def->category     = Domain::ConfigItemDef::Category::AppConfig_Mouse3D;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_Mouse3D_Options;
    def->order        = 6;
    def->init_fn      = []() { return Domain::ConfigValue(false); };

    def               = defs.add("graphics_quality", typeid(Domain::EnumWrapper));
    def->location     = Domain::AppConfigLocation{};
    def->label        = L("Graphics quality");
    def->category     = Domain::ConfigItemDef::Category::AppConfig_General;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_General_Application;
    def->gui_type     = GUIType::combobox;
    def->tooltip      = L("Controls rendering quality and performance of the 3D scene");
    def->init_fn      = Domain::init_with(
        App::GraphicsQuality::High,
        {
            {int(App::GraphicsQuality::Legacy),
             "legacy",
             def->L_CONTEXT("Legacy", "Graphics quality")},
            {int(App::GraphicsQuality::Low), "low", def->L_CONTEXT("Low", "Graphics quality")},
            {int(App::GraphicsQuality::Medium),
             "medium",
             def->L_CONTEXT("Medium", "Graphics quality")},
            {int(App::GraphicsQuality::High), "high", def->L_CONTEXT("High", "Graphics quality")},
        }
    );

    def               = defs.add("translation_language", typeid(std::string));
    def->location     = Domain::AppConfigLocation{};
    def->label        = L("Language");
    def->category     = Domain::ConfigItemDef::Category::AppConfig_General;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_General_Application;
    def->gui_type     = GUIType::language_selection;
    def->tooltip =
        L("Selection of the application language.\n"
          "Note: Language selection will be applied on the next application start.");
    def->init_fn = Domain::init_with("en");

    def = defs.add("font_size", typeid(int));
    def->location = Domain::AppConfigLocation{};
    def->gui_type = GUIType::spinbox;
    def->label = L("Application font size");
    def->tooltip = L("Base font size of text in points.");
    def->units = {"pt"};
    def->category = Domain::ConfigItemDef::Category::AppConfig_General;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_General_Application;
    def->min = 8;
    def->max = 18;
    def->init_fn = []() { return Domain::ConfigValue{11}; };

#ifdef SLIC3R_HAS_WEBKIT
    def           = defs.add("enable_prusa_account", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->gui_type = GUIType::checkbox;
    def->label    = L("Prusa Account and Prusa Connect");
    def->tooltip  = L(
        "Enables signing in to Prusa Account, the Connect tab with Prusa Connect and uploading files to it."
    );
    def->category     = Domain::ConfigItemDef::Category::AppConfig_Services;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_Services_ServicesSetup;
    def->init_fn      = []() { return Domain::ConfigValue(false); };

    def           = defs.add("enable_connect_local", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->gui_type = GUIType::checkbox;
    def->label    = L("Prusa Connect (local)");
    def->tooltip  = L(
        "Enables signing into your own local Prusa Connect server, the Connect tab with its printers and uploading files to it. The server is set up in the Connect tab."
    );
    def->category     = Domain::ConfigItemDef::Category::AppConfig_Services;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_Services_ServicesSetup;
    def->init_fn      = []() { return Domain::ConfigValue(true); };

    def           = defs.add("account_service", typeid(Domain::EnumWrapper));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn  = Domain::init_with(
        AccountService::PrusaAccount,
        {
            {int(AccountService::None), "none", "none"},
            {int(AccountService::PrusaAccount), "prusa_account", "prusa_account"},
            {int(AccountService::ConnectLocal), "connect_local", "connect_local"},
        }
    );

    def           = defs.add("account_services_split", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn  = []() { return Domain::ConfigValue(false); };

    def           = defs.add("account_service_migrated", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn  = []() { return Domain::ConfigValue(false); };

    def           = defs.add("confirm_account_service_switch", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn  = []() { return Domain::ConfigValue(true); };

    def           = defs.add("connect_mode", typeid(Domain::EnumWrapper));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn  = Domain::init_with(
        Network::ServiceMode::Cloud,
        {
            {int(Network::ServiceMode::Cloud), "online", "online"},
            {int(Network::ServiceMode::ConnectLocal), "offline", "offline"},
        }
    );

    def           = defs.add("connect_local_url", typeid(std::string));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn  = []() { return Domain::ConfigValue(std::string()); };

    def           = defs.add("connect_local_trust", typeid(Domain::EnumWrapper));
    def->location = Domain::AppConfigLocation{};
    def->category = Category::Hidden;
    def->init_fn  = Domain::init_with(
        Network::ServerTrustKind::System,
        {
            {int(Network::ServerTrustKind::System),
             "system",
             def->L_CONTEXT("System trust store", "Connect Local certificate")},
            {int(Network::ServerTrustKind::PinnedKey),
             "pinned",
             def->L_CONTEXT(
                 "Trusted server certificate (pinned key)",
                 "Connect Local certificate"
             )},
            {int(Network::ServerTrustKind::Certificate),
             "certificate",
             def->L_CONTEXT("Loaded certificate", "Connect Local certificate")},
        }
    );

    def           = defs.add("connect_local_trust_url", typeid(std::string));
    def->location = Domain::AppConfigLocation{};
    def->category = Category::Hidden;
    def->init_fn  = []() { return Domain::ConfigValue(std::string()); };

    def           = defs.add("connect_local_trust_pin", typeid(std::string));
    def->location = Domain::AppConfigLocation{};
    def->category = Category::Hidden;
    def->init_fn  = []() { return Domain::ConfigValue(std::string()); };

    def = defs.add("enable_printables", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->gui_type = GUIType::checkbox;
    def->label = L("Printables");
    def->tooltip = L("Enable Printables tab.");
    def->category = Domain::ConfigItemDef::Category::AppConfig_Services;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_Services_ServicesSetup;
    def->init_fn = []() { return Domain::ConfigValue(false); };
#endif

    def = defs.add("enable_preset_update", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->gui_type = GUIType::checkbox;
    def->label = L("Update presets over the internet");
    def->tooltip = L("Let the preset updater contact online sources. When off, presets are still installed from the files that come with the application and from local sources.");
    def->category = Domain::ConfigItemDef::Category::AppConfig_Services;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_Services_General;
    def->init_fn = []() { return Domain::ConfigValue(false); }; // off by default, so it does not fire before wizard on the first run!

    def = defs.add("layout_main_left_column_width", typeid(double));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(300.); };

    def = defs.add("layout_main_right_column_width", typeid(double));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(280.); };

    def = defs.add("last_used_directory", typeid(std::string));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(std::string()); };

    def = defs.add("last_used_extension", typeid(std::string));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(std::string()); };

    def = defs.add("last_used_physical_printer", typeid(std::string));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(std::string()); };

    def = defs.add("last_used_export_destination", typeid(std::string));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(std::string()); };

    // TODO: This option needs check after changed field in Preferences.
    def = defs.add("downloads_directory", typeid(std::string));
    def->location = Domain::AppConfigLocation{};
    def->gui_type = GUIType::textfield;
    def->label = L("Downloads directory");
    def->tooltip = L("Sets directory for downloads such as objects from Printables service or app updates. Must be valid path.");
    def->category = Domain::ConfigItemDef::Category::AppConfig_Services;
    def->full_width = true;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_Services_ServicesSetup;
    def->init_fn = []() { return Domain::ConfigValue(system_downloads_dir().string()); };

    // Settings for LayersDoubleSlider
    def = defs.add("show_estimated_times_in_dbl_slider", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(true); };

    def = defs.add("show_ruler_in_dbl_slider", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(false); };

    def = defs.add("show_ruler_bg_in_dbl_slider", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(false); };

    def = defs.add("seq_top_layer_only", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(false); };

    // Preview options visibility (Slic3r::App::libvgcode::Settings::options_visibility)
    def = defs.add("show_travels_in_preview", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(false); };

    def = defs.add("show_wipes_in_preview", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(false); };

    def = defs.add("show_retractions_in_preview", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(false); };

    def = defs.add("show_unretractions_in_preview", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(false); };

    def = defs.add("show_seams_in_preview", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(false); };

    def = defs.add("show_tool_changes_in_preview", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(false); };

    def = defs.add("show_color_changes_in_preview", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(false); };

    def = defs.add("show_pause_prints_in_preview", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(false); };

    def = defs.add("show_custom_gcodes_in_preview", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(false); };

    def = defs.add("show_center_of_gravity_in_preview", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(false); };

    def = defs.add("show_tool_marker_in_preview", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(true); };

    def = defs.add("use_default_colors_in_dbl_slider", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(false); };

    def = defs.add("show_step_import_parameters", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_General_General;
    def->category = Category::AppConfig_General;
    def->gui_type = GUIType::checkbox;
    def->label = L("Show STEP import parameters dialog");
    def->init_fn = []() { return Domain::ConfigValue(true); };

    def = defs.add("step_linear_precision", typeid(double));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(0.005); };

    def = defs.add("step_angle_precision", typeid(double));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn = []() { return Domain::ConfigValue(1.); };

    def               = defs.add("open_hyperlink_policy", typeid(Domain::EnumWrapper));
    def->location     = Domain::AppConfigLocation{};
    def->category     = Domain::ConfigItemDef::Category::AppConfig_Services;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_Services_General;
    def->gui_type     = GUIType::combobox;
    // TRN Label of a Preferences combobox choosing what happens when a hyperlink is clicked.
    def->label        = L("Open hyperlinks in web browser");
    // TRN Tooltip of the "Open hyperlinks in web browser" Preferences combobox.
    def->tooltip      = L("Choose what happens when you click a link in PrusaSlicer: "
                          "ask for confirmation, open it in your default web browser right away, or do nothing.");
    def->init_fn      = Domain::init_with(
        HyperlinkPolicy::Ask,
        {
            // TRN Value of the "Open hyperlinks in web browser" Preferences combobox.
            {int(HyperlinkPolicy::Ask), "ask", L("Ask before opening")},
            // TRN Value of the "Open hyperlinks in web browser" Preferences combobox.
            {int(HyperlinkPolicy::AlwaysOpen), "always", L("Always open")},
            // TRN Value of the "Open hyperlinks in web browser" Preferences combobox.
            {int(HyperlinkPolicy::NeverOpen), "never", L("Never open")},
        }
    );

    def           = defs.add("favorite_params", typeid(std::vector<std::string>));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn  = []()
    {
        // One list for both technologies, the sidebar shows the ones of the selected printer.
        std::vector<std::string> favorites{
            "perimeters",
            "fill_pattern",
            "fill_density",
            "brim_type",
            "support_material",
            "support_material_style"
        };
        favorites.insert(favorites.end(), sla_favorite_params.begin(), sla_favorite_params.end());
        return Domain::ConfigValue(std::move(favorites));
    };

    // Whether the SLA defaults were added to favorite_params. A config without it was saved
    // before they existed.
    // TEMPORARY: only migrates app configs from 3.0.0-alpha11, so they get the SLA favorites
    // added in 3.0.0-alpha13. Once configs older than 3.0.0-alpha13 are phased out, remove this
    // option together with its handling in AppConfig::handle_legacy_config().
    def           = defs.add("favorite_params_sla_added", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn  = []() { return Domain::ConfigValue(false); };

    def           = defs.add("printers_only_favorites", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn  = []() { return Domain::ConfigValue(false); };

    def           = defs.add("materials_only_favorites", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn  = []() { return Domain::ConfigValue(false); };

    def           = defs.add("matdb_materials_only_favorites", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn  = []() { return Domain::ConfigValue(false); };

    def           = defs.add("auto_reslice", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn  = []() { return Domain::ConfigValue(true); };

    def           = defs.add("version", typeid(std::string));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn  = []() { return Domain::ConfigValue(Slic3r::VERSION); };

#ifdef SLIC3R_SENTRY
    def           = defs.add("sentry", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->gui_type = GUIType::checkbox;
    def->label = L("Enable crash reporting");
    def->tooltip = L("Automatically send crash reports to Prusa3D when the application crashes");
    def->category = Domain::ConfigItemDef::Category::AppConfig_Services;
    def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_Services_ServicesSetup;
    def->init_fn  = []() { return Domain::ConfigValue(false); };
#endif

    def           = defs.add("initialized", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn  = []() { return Domain::ConfigValue{false}; };

    // "Don't show again" of the offer of the welcome dialog to import the presets of PrusaSlicer 2.x
    // (LegacyImport::OFFER_DISMISSED_KEY).
    def           = defs.add("legacy_preset_import_offer_dismissed", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn  = []() { return Domain::ConfigValue{false}; };

    def           = defs.add("hide_sidebars", typeid(bool));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn  = []() { return Domain::ConfigValue{false}; };

    def = defs.add("last_material_selection_dialog_tab", typeid(int));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn  = []() { return Domain::ConfigValue{0}; };

    def = defs.add("last_printer_settings_dialog_filter", typeid(int));
    def->location = Domain::AppConfigLocation{};
    def->category = Domain::ConfigItemDef::Category::Hidden;
    def->init_fn  = []() { return Domain::ConfigValue{0}; };

    // Limits of a G-code post-processor run (seconds, MiB, spec E06 8.2). -1 is the default
    // (10 minutes, max(1 GiB, 4x the input), 8x the input + 64 MiB, 10 seconds for on_export),
    // 0 means unlimited.
    struct PostProcessLimit
    {
        const char* key;
        std::string label;
        std::string tooltip;
        const char* units;
        int max;
    };

    const std::array<PostProcessLimit, 4> post_process_limits{{
        {"post_process_timeout",
         L("Time limit"),
         L("How long a G-code post-processor may process the G-code of a plate.\n"
           "-1: default (10 minutes), 0: unlimited."),
         "s",
         7 * 24 * 3600},
        {"post_process_export_timeout",
         L("Time limit on export"),
         L("How long a G-code post-processor may prepare an export (rename the file, check the "
           "target).\n-1: default (10 seconds), 0: unlimited."),
         "s",
         7 * 24 * 3600},
        {"post_process_memory_limit",
         L("Memory limit"),
         L("How much memory a G-code post-processor may use.\n"
           "-1: default (1 GiB, or 4 times the size of the G-code if more), 0: unlimited."),
         "MiB",
         1024 * 1024},
        {"post_process_output_limit",
         L("Output size limit"),
         L("How much G-code a G-code post-processor may write.\n"
           "-1: default (8 times the size of the G-code plus 64 MiB), 0: unlimited."),
         "MiB",
         1024 * 1024},
    }};
    for (std::size_t order = 0; order < post_process_limits.size(); ++order) {
        const PostProcessLimit& limit{post_process_limits[order]};
        def               = defs.add(limit.key, typeid(int));
        def->location     = Domain::AppConfigLocation{};
        def->gui_type     = GUIType::spinbox;
        def->label        = limit.label;
        def->tooltip      = limit.tooltip;
        def->units        = {limit.units};
        def->category     = Domain::ConfigItemDef::Category::AppConfig_Plugins;
        def->option_group = Domain::ConfigItemDef::OptionGroup::AppConfig_Plugins_PostProcessing;
        def->order        = static_cast<int>(order);
        def->min          = -1;
        def->max          = limit.max;
        // 0 is unlimited, a mistyped limit must not turn the limit off.
        def->keep_value_on_invalid_text = true;
        def->init_fn                    = []() { return Domain::ConfigValue{-1}; };
    }
}

namespace {

const std::string app_settings_advanced_name{"app_settings_advanced"};

/**
 * @brief Whether @p json is a settings file. It always has the settings object: without it, loading
 * nothing from it would replace all settings with their defaults.
 */
bool is_settings_document(const nlohmann::ordered_json& json)
{
    const std::string location{
        Domain::get_location_name(Domain::ConfigLocation(Domain::AppConfigLocation()))
    };
    return json.is_object() && json.contains(location) && json.at(location).is_object();
}

/** @brief How long save_if_changed() waits after a failed save before it tries again. */
constexpr std::chrono::seconds retry_delay_after_failed_save{10};

boost::filesystem::path backup_path(const boost::filesystem::path& path)
{
    return path.string() + ".bak";
}

/**
 * @brief The file which the instances lock while one of them saves the settings @p path, the file
 * which a link to the settings points to.
 */
boost::filesystem::path lock_path(const boost::filesystem::path& path)
{
    return path.string() + ".lock";
}

/**
 * @brief The content of the file @p path, nullopt when it is not a regular file or cannot be read.
 */
std::optional<std::string> read_file(const boost::filesystem::path& path)
{
    try {
        boost::system::error_code error;
        if (!boost::filesystem::is_regular_file(path, error)) {
            return std::nullopt;
        }
        boost::nowide::ifstream file_stream(path.string(), std::ios::binary);
        if (!file_stream) {
            SPDLOG_ERROR("Unable to open the settings file {}", path.string());
            return std::nullopt;
        }
        std::string
            content{std::istreambuf_iterator<char>(file_stream), std::istreambuf_iterator<char>()};
        if (file_stream.bad()) {
            SPDLOG_ERROR("Unable to read the settings file {}", path.string());
            return std::nullopt;
        }
        return content;
    } catch (const std::exception& error) {
        SPDLOG_ERROR("Unable to read the settings file {}: {}", path.string(), error.what());
        return std::nullopt;
    }
}

/**
 * @brief The parsed content of a settings file, nullopt when it is missing, empty or not JSON.
 */
std::optional<nlohmann::ordered_json> read_json(const boost::filesystem::path& path)
{
    const std::optional<std::string> content = read_file(path);
    if (!content) {
        return std::nullopt;
    }
    nlohmann::ordered_json json = nlohmann::ordered_json::parse(*content, nullptr, false);
    if (json.is_discarded()) {
        SPDLOG_ERROR("The settings file {} is not valid JSON", path.string());
        return std::nullopt;
    }
    return json;
}

/**
 * @brief Whether @p path may be written. Opens it for writing without truncating it.
 */
bool may_be_written(const boost::filesystem::path& path)
{
    boost::nowide::fstream file(path.string(), std::ios::in | std::ios::out | std::ios::binary);
    return file.is_open();
}

/**
 * @brief Copies (or moves) a settings file which was not fully loaded to a new file beside it, so
 * that saving the settings cannot destroy what it holds. A link (to a settings file shared by
 * several profiles, say) is never moved: the content of the file it points to is copied, and the
 * link stays, so that the next save repairs the shared file. A file which may not be written (a
 * read-only settings file) is not moved either: it stays where it is, unchanged, and is copied.
 * @param move Moves the file. Only while the caller holds the lock of the settings, see
 * lock_settings_for_startup(): otherwise another instance may have saved a good file at @p path
 * since it was read, and the move would take that file away.
 * @return The file name of the copy, empty when it could not be made.
 */
std::string keep_copy(const boost::filesystem::path& path, bool move)
{
    namespace fs = boost::filesystem;
    const std::time_t now = std::time(nullptr);
    char timestamp[32];
    std::strftime(timestamp, sizeof(timestamp), "%Y%m%d-%H%M%S", std::gmtime(&now));
    const std::string base_name = path.filename().string() + ".damaged-" + timestamp;
    for (int attempt = 0; attempt < 100; ++attempt) {
        const std::string name =
            attempt == 0 ? base_name : base_name + "-" + std::to_string(attempt + 1);
        const fs::path copy = path.parent_path() / name;
        boost::system::error_code error;
        if (fs::exists(fs::symlink_status(copy, error))) {
            continue;
        }
        if (move && !fs::is_symlink(path, error) && may_be_written(path)) {
            fs::rename(path, copy, error);
        } else {
            // Copies the file a link points to. Fails when the copy exists, so that nothing is
            // overwritten.
            error.clear();
            fs::copy_file(path, copy, error);
        }
        if (error) {
            SPDLOG_ERROR(
                "Unable to keep a copy of the settings file {}: {}",
                path.string(),
                error.message()
            );
            return {};
        }
        return name;
    }
    return {};
}

/**
 * @brief Locks the settings @p path as write() does, so that the startup reads them, and moves a
 * file which could not be loaded aside, while no other instance saves them. Waits as long as a
 * periodic save: another instance saves in milliseconds.
 * @param failure Set to why there is no lock, for the log.
 * @return The lock, nullopt when it could not be had.
 */
std::optional<Biz::Utils::FileLock>
lock_settings_for_startup(const boost::filesystem::path& path, std::string& failure)
{
    boost::filesystem::path target;
    if (const std::error_code error = Biz::Utils::resolve_link(path, target)) {
        failure = "unable to follow the link: " + error.message();
        return std::nullopt;
    }
    const boost::filesystem::path lock_file = lock_path(target);
    Biz::Utils::FileLock::Step failed_step{};
    tl::expected<Biz::Utils::FileLock, std::error_code> lock = Biz::Utils::FileLock::acquire(
        lock_file,
        Biz::Utils::lock_budget(Biz::Utils::SaveAttempt::Periodic),
        &failed_step
    );
    if (!lock) {
        failure = Biz::Utils::FileLock::describe_failure(lock_file, lock.error(), failed_step);
        return std::nullopt;
    }
    return std::move(*lock);
}

} // namespace

bool AppConfig::load(const nlohmann::ordered_json& json)
{
    const std::string location{
        Domain::get_location_name(Domain::ConfigLocation(Domain::AppConfigLocation()))
    };
    if (!is_settings_document(json)) {
        return false;
    }

    try {
        m_loaded = json;
        for (const auto& [key, issue] : Biz::Config::load_box(json.at(location), m_app_settings)) {
            switch (issue.type) {
            case Biz::Config::ItemParsingIssueType::NotFound:
                // Settings added after the file was saved get their default.
                break;
            case Biz::Config::ItemParsingIssueType::ExtraKey:
                // Saved back from m_loaded.
                break;
            case Biz::Config::ItemParsingIssueType::InvalidFormat:
                SPDLOG_ERROR("Unable to read the setting {}: {}", key, issue.message);
                m_load_report.unreadable_keys.push_back(key);
                break;
            }
        }

        if (const auto it = json.find(app_settings_advanced_name); it != json.end()) {
            if (it->is_object()) {
                for (const std::string& member :
                     load_app_settings_advanced(*it, m_app_settings_advanced))
                {
                    m_load_report.unreadable_keys.push_back(
                        app_settings_advanced_name + "." + member
                    );
                }
            } else {
                SPDLOG_ERROR("Unable to read {}: not an object", app_settings_advanced_name);
                m_load_report.unreadable_keys.push_back(app_settings_advanced_name);
            }
        }
    } catch (const std::exception& error) {
        // Not expected; the caller treats the file as unreadable and keeps it.
        SPDLOG_ERROR("Unable to load the settings: {}", error.what());
        return false;
    }
    return true;
}

void AppConfig::handle_legacy_config(AppConfig& app_config)
{
    // A stored favorite_params replaces the default, so configs saved before the SLA favorites
    // existed would never show them. Add them once; when the user unstars them later, they stay
    // removed. A new config has them already, so nothing is added there.
    if (!app_config.get<bool>("favorite_params_sla_added")) {
        auto favorites{app_config.get<std::vector<std::string>>("favorite_params")};
        for (const std::string& key : sla_favorite_params) {
            if (std::ranges::find(favorites, key) == favorites.end()) {
                favorites.push_back(key);
            }
        }
        app_config.set("favorite_params", favorites);
        app_config.set("favorite_params_sla_added", true);
    }

#ifdef SLIC3R_HAS_WEBKIT
    if (!app_config.get<bool>("account_services_split")) {
        if (app_config.get<bool>("account_service_migrated")) {
            const AccountService chosen = app_config.get<AccountService>("account_service");
            app_config.set("enable_prusa_account", chosen == AccountService::PrusaAccount);
        } else if (app_config.get<bool>("enable_prusa_account")
            && app_config.get<Network::ServiceMode>("connect_mode") == Network::ServiceMode::ConnectLocal)
        {
            app_config.set("account_service", AccountService::ConnectLocal);
        }
        app_config.set("enable_connect_local", true);
        if (app_config.get<AccountService>("account_service") == AccountService::None) {
            app_config.set("account_service", AccountService::PrusaAccount);
        }
        app_config.set("account_services_split", true);
    }
#endif

    const boost::optional<Semver> semver{Semver::parse(app_config.get<std::string>("version"))};
    if (semver.has_value() && *semver < Semver("3.0.0-alpha13")) {
        app_config.set("initialized", false);
    }
    app_config.set("version", std::string(Slic3r::VERSION));
}

AppConfig::AppConfig() :
    m_defs_appconfig({Domain::AppConfigLocation{}}, appconfig_config_init_fn),
    m_app_settings(m_defs_appconfig)
{}

std::unique_ptr<AppConfig> AppConfig::create_app_config()
{
    return create_app_config(
        (boost::filesystem::path(Slic3r::data_dir()) / "shared_runtime" / "PrusaSlicer.json")
            .string()
    );
}

std::unique_ptr<AppConfig> AppConfig::create_app_config(const std::string& filename)
{
    namespace fs    = boost::filesystem;
    using FileState = AppConfigLoadReport::FileState;

    const fs::path path{filename};
    const fs::path backup{backup_path(path)};
    // Another instance may save the settings meanwhile. The files are read, and a file which
    // could not be loaded is moved aside, under the lock of its saves: so the file which is moved
    // is the one which was read, and not a good one which the other instance has just written.
    // The lock is released as soon as the files are read and kept, before anything else runs.
    std::string lock_failure;
    std::optional<Biz::Utils::FileLock> lock = lock_settings_for_startup(path, lock_failure);
    boost::system::error_code error;
    const fs::file_status status = fs::status(path, error);
    const bool file_exists       = fs::exists(status);
    const bool backup_exists     = fs::exists(backup, error);

    auto app_config = std::make_unique<AppConfig>();
    if (file_exists && !fs::is_regular_file(status)) {
        // Not a file (a folder, say): it is neither read, moved nor replaced.
        SPDLOG_ERROR("The settings path {} is not a file, the settings are not saved.", filename);
        app_config->m_load_report.file_state      = FileState::Unreadable;
        app_config->m_load_report.saving_disabled = true;
        lock.reset();
        AppConfig::handle_legacy_config(*app_config);
        return app_config;
    }

    // Copies of the files that saving would overwrite and whose content was not fully loaded.
    bool all_kept   = true;
    const auto keep = [&](const fs::path& file, bool move)
    {
        const std::string copy = keep_copy(file, move);
        if (copy.empty()) {
            all_kept = false;
        } else {
            app_config->m_load_report.kept_copies.push_back(copy);
        }
    };

    const std::optional<std::string> content = read_file(path);
    std::optional<nlohmann::ordered_json> json;
    if (content) {
        json = nlohmann::ordered_json::parse(*content, nullptr, false);
        if (json->is_discarded()) {
            SPDLOG_ERROR("The settings file {} is not valid JSON", filename);
            json.reset();
        }
    }

    if (json && app_config->load(*json)) {
        // The settings as they are in the file, so that only a change is saved.
        app_config->m_saved_content = app_config->serialize();
        app_config->m_file_json     = std::move(*json);
        // Written once also without a change, so that the next start finds no unreadable value.
        app_config->m_rewrite_pending = !app_config->m_load_report.unreadable_keys.empty();
        if (!app_config->m_load_report.unreadable_keys.empty()) {
            keep(path, false);
            // The backup may still hold the values which could not be read.
            if (backup_exists && read_file(backup) != content) {
                keep(backup, false);
            }
        }
    } else if (file_exists || backup_exists) {
        // A fresh instance: nothing of the unreadable file may stay in it.
        app_config = std::make_unique<AppConfig>();
        AppConfigLoadReport& report                             = app_config->m_load_report;
        const std::optional<nlohmann::ordered_json> backup_json = read_json(backup);
        report.file_state = backup_json && app_config->load(*backup_json) ?
            FileState::RestoredFromBackup :
            FileState::Unreadable;
        if (report.file_state == FileState::Unreadable) {
            app_config                           = std::make_unique<AppConfig>();
            app_config->m_load_report.file_state = FileState::Unreadable;
        }
        // The settings this instance starts with: when another instance saves the file before this
        // one does, only what this one changes later is written over it. Written once also without
        // a change, so that the settings file exists again.
        app_config->m_saved_content   = app_config->serialize();
        app_config->m_rewrite_pending = true;
        if (file_exists) {
            // Moved aside, so that the settings written next cannot destroy it. Without the lock,
            // it is copied: it stays until this instance saves the settings over it.
            if (!lock) {
                SPDLOG_WARN(
                    "The settings file {} is copied, not moved aside: {}",
                    filename,
                    lock_failure
                );
            }
            keep(path, lock.has_value());
        }
        if (backup_exists
            && (app_config->m_load_report.file_state == FileState::Unreadable
                || !app_config->m_load_report.unreadable_keys.empty()))
        {
            keep(backup, false);
        }
        SPDLOG_ERROR(
            "The settings file {} could not be read, {}.",
            filename,
            app_config->m_load_report.file_state == FileState::RestoredFromBackup ?
                "the settings were restored from its backup copy" :
                "default settings are used"
        );
    } else {
        // No settings yet: the defaults are what another instance which starts now has too, so
        // that only a change is written over the file it may save meanwhile.
        app_config->m_saved_content = app_config->serialize();
    }
    // The files are read and kept: nothing after this runs under the lock.
    lock.reset();

    AppConfig::handle_legacy_config(*app_config);
    if (!all_kept) {
        // Saving would overwrite what could not be loaded, and there is no copy of it.
        SPDLOG_ERROR("The settings are not saved, so that {} is not overwritten.", filename);
        app_config->m_load_report.saving_disabled = true;
        return app_config;
    }
    app_config->set_filename(filename);
    return app_config;
}

std::string AppConfig::serialize() const
{
    // Starts from the file as loaded, so that what this version does not know is saved back.
    nlohmann::ordered_json json =
        m_loaded.is_object() ? m_loaded : nlohmann::ordered_json::object();
    const auto merge_into =
        [&json](const std::string& section, const nlohmann::ordered_json& values)
    {
        nlohmann::ordered_json& target = json[section];
        if (!target.is_object()) {
            target = nlohmann::ordered_json::object();
        }
        for (const auto& [key, value] : values.items()) {
            nlohmann::ordered_json saved = value;
            // Fields of an entry which this version does not know (a field another version added
            // to the position of a dialog, say) are saved back too.
            if (const auto loaded = target.find(key);
                loaded != target.end() && loaded->is_object() && saved.is_object())
            {
                for (auto& [entry, entry_value] : saved.items()) {
                    const auto loaded_entry = loaded->find(entry);
                    if (!entry_value.is_object()
                        || loaded_entry == loaded->end()
                        || !loaded_entry->is_object())
                    {
                        continue;
                    }
                    for (const auto& [field, field_value] : loaded_entry->items()) {
                        if (!entry_value.contains(field)) {
                            entry_value[field] = field_value;
                        }
                    }
                }
            }
            target[key] = std::move(saved);
        }
    };
    merge_into(
        Domain::get_location_name(m_app_settings.location),
        nlohmann::ordered_json(m_app_settings)
    );
    merge_into(app_settings_advanced_name, nlohmann::ordered_json(m_app_settings_advanced));
    // A string which is not valid UTF-8 (a path from a broken file system, say) must not make all
    // settings unsaveable, so it is saved with the invalid bytes replaced.
    return json.dump(2, ' ', false, nlohmann::ordered_json::error_handler_t::replace);
}

std::string AppConfig::merge_with_file(
    const boost::filesystem::path& path,
    const std::string& content,
    bool& all_written
) const
{
    all_written                                      = true;
    const std::optional<nlohmann::ordered_json> file = read_json(path);
    if (!file || !is_settings_document(*file) || (*file == m_file_json && m_file_matches_memory)) {
        // Nobody else saved since this instance read or wrote all its settings, or the file is gone
        // or no settings file (a damaged file kept as a copy at startup): all settings are written,
        // which also writes those the file is missing or holds in another form.
        return content;
    }
    all_written                       = false;
    const nlohmann::ordered_json base = m_saved_content.empty() ?
        nlohmann::ordered_json::object() :
        nlohmann::ordered_json::parse(m_saved_content);

    const nlohmann::ordered_json ours = nlohmann::ordered_json::parse(content);
    nlohmann::ordered_json merged     = *file;
    for (const auto& [key, value] : ours.items()) {
        const auto base_it = base.find(key);
        if (value.is_object()
            && base_it != base.end()
            && base_it->is_object()
            && merged.contains(key)
            && merged[key].is_object())
        {
            for (const auto& [member, member_value] : value.items()) {
                const auto base_member = base_it->find(member);
                if (base_member == base_it->end() || *base_member != member_value) {
                    merged[key][member] = member_value;
                }
            }
        } else if (base_it == base.end()
                   || *base_it != value
                   || (value.is_object() && (!merged.contains(key) || !merged[key].is_object())))
        {
            // Changed by this instance, or a section the file holds in a form which cannot be
            // read.
            merged[key] = value;
        }
    }
    SPDLOG_INFO(
        "The settings file {} was saved by another instance, its changes are kept.",
        m_filename
    );
    return merged.dump(2, ' ', false, nlohmann::ordered_json::error_handler_t::replace);
}

bool AppConfig::write(const std::string& content, const std::chrono::milliseconds lock_budget) const
{
    if (m_load_report.saving_disabled) {
        return false;
    }
    if (m_filename.empty()) {
        return true;
    }
    const boost::filesystem::path path{m_filename};
    // A link to a settings file which several profiles share: the file it points to is locked, read
    // and replaced, so that the instances of all those profiles lock the same file.
    boost::filesystem::path target;
    if (const std::error_code error = Biz::Utils::resolve_link(path, target)) {
        SPDLOG_ERROR("Unable to follow the link {}: {}", m_filename, error.message());
        m_retry_after = std::chrono::steady_clock::now() + retry_delay_after_failed_save;
        return false;
    }
    boost::system::error_code ignored;
    if (boost::filesystem::exists(target, ignored) && !may_be_written(target)) {
        // A read-only settings file is not replaced, see write_file_atomically(). Its backup stays
        // too: after a damaged read-only file, the backup may be the only good copy of the settings.
        SPDLOG_ERROR("The settings file {} may not be written.", m_filename);
        m_retry_after = std::chrono::steady_clock::now() + retry_delay_after_failed_save;
        return false;
    }
    // Another instance may save the same file. Reading it, merging and writing the backup and the
    // file are one step for all instances: otherwise both could read the old file, and the second
    // replacement would lose the change of the first one.
    const boost::filesystem::path lock_file = lock_path(target);
    Biz::Utils::FileLock::Step failed_step{};
    const tl::expected<Biz::Utils::FileLock, std::error_code> lock = Biz::Utils::FileLock::acquire(
        lock_file,
        lock_budget,
        &failed_step
    );
    const bool unsupported =
        !lock && Biz::Utils::FileLock::is_unsupported(lock.error(), failed_step);
    // Names the lock file: a lock file which this user may not open (created by another user of
    // a shared profile, say) keeps every change unsaved until its access is corrected.
    const std::string lock_error = lock ?
        std::string{} :
        Biz::Utils::FileLock::describe_failure(lock_file, lock.error(), failed_step);
    if (lock_error != m_lock_error && unsupported) {
        // Nobody can lock it there: saved as before the lock rather than not at all.
        SPDLOG_WARN("The settings file {} is saved without a lock: {}", m_filename, lock_error);
    } else if (lock_error != m_lock_error && !lock) {
        SPDLOG_WARN("The settings file {} is not saved now: {}", m_filename, lock_error);
    }
    m_lock_error = lock_error;
    if (!lock && !unsupported) {
        // Not written without the lock: when another instance writes meanwhile, one of the two
        // replacements could lose the change of the other. The change stays unsaved, and the next
        // save tries again.
        return false;
    }
    bool all_written         = true;
    const std::string merged = merge_with_file(target, content, all_written);
    // The backup first: when the settings file is replaced, the backup already holds the same
    // content, so one of them is complete also where the rename is not atomic. When the backup
    // cannot be written, the settings file is still written: its replacement is atomic on POSIX
    // systems and on local Windows file systems. A backup which cannot be written is not tried
    // again at every change, so that it does not slow down the application.
    if (const auto now = std::chrono::steady_clock::now(); now >= m_backup_retry_after) {
        if (const std::error_code error =
                Biz::Utils::write_file_atomically(backup_path(path), merged))
        {
            SPDLOG_WARN(
                "Unable to write the backup of the settings file {}: {}",
                m_filename,
                error.message()
            );
            m_backup_retry_after = now + retry_delay_after_failed_save;
        }
    }
    if (const std::error_code error = Biz::Utils::write_file_atomically(target, merged)) {
        SPDLOG_ERROR("Unable to write the settings file {}: {}", m_filename, error.message());
        // Not again at every change: a file which cannot be written (read-only, say) must not
        // slow down the application.
        m_retry_after = std::chrono::steady_clock::now() + retry_delay_after_failed_save;
        return false;
    }
    // This instance's settings, not the merged ones: what another instance changed stays its change
    // in the next merge.
    m_saved_content = content;
    m_file_json     = nlohmann::ordered_json::parse(merged);
    // After a merge, this instance still has the other instance's settings in their old values, so
    // all following saves merge too.
    m_file_matches_memory = m_file_matches_memory && all_written;
    m_rewrite_pending     = false;
    return true;
}

bool AppConfig::save(const Biz::Utils::SaveAttempt attempt) const
{
    try {
        return write(serialize(), Biz::Utils::lock_budget(attempt));
    } catch (const std::exception& error) {
        SPDLOG_ERROR("Unable to save the settings: {}", error.what());
        return false;
    }
}

bool AppConfig::save_if_changed(const Biz::Utils::SaveAttempt attempt) const
{
    return save_if_changed(Biz::Utils::lock_budget(attempt));
}

bool AppConfig::save_if_changed(const std::chrono::milliseconds lock_budget) const
{
    try {
        std::string content = serialize();
        if (content == m_saved_content && !m_rewrite_pending) {
            return true;
        }
        if (std::chrono::steady_clock::now() < m_retry_after) {
            return false;
        }
        return write(content, lock_budget);
    } catch (const std::exception& error) {
        SPDLOG_ERROR("Unable to save the settings: {}", error.what());
        return false;
    }
}

const AppSettingsAdvanced& AppConfig::app_settings_advanced() const
{
    return m_app_settings_advanced;
}

AppSettingsAdvanced& AppConfig::app_settings_advanced()
{
    return m_app_settings_advanced;
}

bool AppConfig::is_webkit_available() const {
#ifdef SLIC3R_HAS_WEBKIT
    return true;
#else
    return false;
#endif
}

bool AppConfig::is_printables_enabled() const
{
    if (!is_webkit_available()) {
        return false;
    }
    return get<bool>("enable_printables");
}

bool AppConfig::is_account_service_enabled() const
{
    return is_webkit_available() && account_service() != AccountService::None;
}

AccountService AppConfig::account_service() const
{
#ifdef SLIC3R_HAS_WEBKIT
    const bool prusa_account = get<bool>("enable_prusa_account");
    const bool connect_local    = get<bool>("enable_connect_local");
    if (!prusa_account && !connect_local) {
        return AccountService::None;
    }
    if (!prusa_account) {
        return AccountService::ConnectLocal;
    }
    if (!connect_local) {
        return AccountService::PrusaAccount;
    }
    return get<AccountService>("account_service") == AccountService::ConnectLocal ?
        AccountService::ConnectLocal :
        AccountService::PrusaAccount;
#else
    return AccountService::None;
#endif
}

bool AppConfig::are_both_account_services_enabled() const
{
#ifdef SLIC3R_HAS_WEBKIT
    return get<bool>("enable_prusa_account") && get<bool>("enable_connect_local");
#else
    return false;
#endif
}

bool AppConfig::is_account_usable() const
{
    if (!is_account_service_enabled()) {
        return false;
    }
    return service_mode() == Network::ServiceMode::Cloud || connect_local_server().has_value();
}

std::optional<std::string> AppConfig::connect_local_server() const
{
    return Network::ServiceConfig::normalize_connect_local_server_url(connect_local_url());
}

Network::ServiceMode AppConfig::service_mode() const
{
    return account_service() == AccountService::ConnectLocal ? Network::ServiceMode::ConnectLocal :
                                                            Network::ServiceMode::Cloud;
}

std::string AppConfig::connect_local_url() const
{
#ifdef SLIC3R_HAS_WEBKIT
    return get<std::string>("connect_local_url");
#else
    return {};
#endif
}

void AppConfig::apply_service_mode() const
{
    Network::ServiceConfig::instance().set_mode(service_mode(), connect_local_url());
    AppServices::instance().server_trust_store().apply(connect_local_trust());
}

Network::ServerTrust AppConfig::connect_local_trust() const
{
    Network::ServerTrust trust;
#ifdef SLIC3R_HAS_WEBKIT
    trust.kind       = get<Network::ServerTrustKind>("connect_local_trust");
    trust.server_url = get<std::string>("connect_local_trust_url");
    trust.pin        = get<std::string>("connect_local_trust_pin");
    if (trust.kind == Network::ServerTrustKind::Certificate) {
        trust.pem_path = connect_local_trust_pem_path();
    }
    const bool complete = !trust.server_url.empty()
        && (trust.kind != Network::ServerTrustKind::PinnedKey || trust.pin.starts_with("sha256//"));
    if (!complete) {
        trust = Network::ServerTrust{};
    }
#endif
    return trust;
}

std::string AppConfig::connect_local_trust_pem_path()
{
    return (boost::filesystem::path(data_dir()) / "connect_local_certificate.pem").string();
}

bool AppConfig::is_sentry_enabled() const
{
    if (!is_sentry_available()) {
        return false;
    }
    return get<bool>("sentry");
}

bool AppConfig::is_sentry_available() const
{
#ifdef SLIC3R_SENTRY
    return true;
#else
    return false;
#endif
}

void
AppConfig::record_crash(const std::string& crash_reason, const std::string& disabled_option_key)
{
    set("crash_reason", crash_reason);
    set(disabled_option_key, false);
    save();
}

void AppConfig::resolve_crash(const std::string& resolved_crash_reason, const std::string& restored_option_key)
{
    set("crash_reason", resolved_crash_reason);
    if (!restored_option_key.empty()) {
        set(restored_option_key, true);
    }
    save();
}

} // namespace Slic3r::App
