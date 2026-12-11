#pragma once

#include "Slic3r/Domain/Config.hpp"
#include "Slic3r/Domain/PrinterTechnology.hpp"
#include "Slic3r/Domain/Percentage.hpp"
#include "Slic3r/Domain/Types.hpp"
#include "Slic3r/Log.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <tl/expected.hpp>

namespace Slic3r::App {

struct PluginKeygenActionParams
{
    int key_size{2048};
    std::string pub_key_file;
    std::string priv_key_file;
};

struct PluginInitActionParams
{
    /** The type of the plugins of the new bundle, see PLUGIN_INIT_TYPES. */
    std::string type{"project.plugin"};
    std::string dest_path{"."};
    std::optional<std::string> id;
    std::optional<std::string> name;
    std::optional<std::string> author;
    std::optional<std::string> description;
    std::optional<std::string> license;
    bool force{false};
};

/** The plugin types `plugin init --type` creates a bundle for. */
inline constexpr std::array<std::string_view, 2>
    PLUGIN_INIT_TYPES{"project.plugin", "gcode.post_processor"};

/**
 * @brief `plugin post-process`: runs one G-code post-processor on an existing G-code file, for
 * debugging (spec E06, 12).
 */
struct PluginPostProcessActionParams
{
    /** The full id of the post-processor: <bundle id>.<plugin id>. */
    std::string plugin;
    /** The parameters as given, name and value, in their order. */
    std::vector<std::pair<std::string, std::string>> params;
    std::string input_path;
    std::string output_path;
};

struct PluginSignActionParams
{
    std::string bundle_path;
    std::string private_key_path;
    bool force{false};
};

struct ActionParams
{
    bool help_fff                           = false;
    bool help_sla                           = false;
    bool model_info                         = false;
    bool configuration_save                 = false;
    bool query_printer_models               = false;
    bool query_print_tool_filament_profiles = false;
    bool slice                              = false;
    bool export_stl                         = false;
    bool export_obj                         = false;
    bool export_3mf                         = false;
    bool export_gcode                       = false;
    bool export_sla                         = false;
    bool gcode_viewer                       = false;
    bool preset_updater_sync                = false;
    bool preset_updater_perform             = false;
    bool preset_updater_add_local           = false;
    bool preset_updater_remove_local        = false;
    bool preset_updater_list_repos          = false;
    bool preset_updater_switch_repo         = false;
    bool preset_updater_cleanup             = false;
    bool dump_json_model                    = false;
    bool generate_preset_cache              = false;
    std::variant<
        PluginInitActionParams,
        PluginKeygenActionParams,
        PluginSignActionParams,
        PluginPostProcessActionParams,
        std::monostate>
        subcommand_action = std::monostate{};

    bool has_any_action() const
    {
        return help_fff
            || help_sla
            || model_info
            || configuration_save
            || query_printer_models
            || query_print_tool_filament_profiles
            || slice
            || export_stl
            || export_obj
            || export_3mf
            || export_gcode
            || export_sla
            || gcode_viewer
            || preset_updater_sync
            || preset_updater_perform
            || preset_updater_add_local
            || preset_updater_remove_local
            || preset_updater_list_repos
            || preset_updater_switch_repo
            || preset_updater_cleanup
            || dump_json_model
            || generate_preset_cache
            || !std::holds_alternative<std::monostate>(subcommand_action);
    }

    /**
     * @brief Whether these actions start the desktop app (no action, or the G-code viewer)
     * rather than the command line.
     */
    bool runs_desktop_app() const
    {
        return !has_any_action() || gcode_viewer;
    }

    bool has_preset_updater_action() const
    {
        return preset_updater_sync
            || preset_updater_perform
            || preset_updater_add_local
            || preset_updater_remove_local
            || preset_updater_list_repos
            || preset_updater_switch_repo
            || preset_updater_cleanup;
    }

    bool has_subcommand_action() const
    {
        return !std::holds_alternative<std::monostate>(subcommand_action);
    }
};

struct InputParams
{
    std::vector<std::string> input_files; // Input files or URLs
    // --load, in the order given: one JSON configuration, or PrusaSlicer 2.x configurations.
    std::vector<std::string> config_files;

    // The profile options, one value per occurrence on the command line, as given:
    // "[<printer name>:]<profile>", for materials and tool prints a comma-separated list of
    // profiles. Only the CLI, which knows the printers of a project, reads the printer name.
    std::vector<std::string> material_profile_presets;
    std::vector<std::string> tool_profile_presets;
    std::vector<std::string> print_profile_presets;
    std::vector<std::string> printer_profile_presets;
};

struct TransformParams
{
    std::optional<Domain::Vec2d> align_xy;
    /** Lets the arrange rotate the objects, like the "Rotations" toggle of the arrange dialog. */
    std::optional<bool> arrange_rotations;
    std::optional<Domain::Vec2d> center;
    std::optional<double> cut_z;
    std::optional<bool> dont_arrange;

    std::optional<uint32_t> duplicate;
    std::optional<std::array<uint32_t, 2>> duplicate_grid;

    std::optional<bool> ensure_on_bed;
    std::optional<bool> merge;

    std::optional<Domain::Vec3d> rotation;

    std::optional<Domain::FloatOrPercentage> scale;
    std::optional<Domain::Vec3d> scale_to_fit;

    std::optional<bool> split;
};

struct TestModeParams
{
    uint16_t port;
    std::string password;
};

/**
 * @brief A bed selected by --bed.
 */
struct BedSelection
{
    /**
     * Name of the printer of the bed (its name in output file names or its printer preset name),
     * nothing to select a bed of the only printer holding objects.
     */
    std::optional<std::string> printer_name;
    /** 1-based number of the bed of the printer. */
    uint32_t bed_number{0};

    bool operator==(const BedSelection&) const = default;
};

struct MiscParams
{
    std::optional<std::string> datadir;
    std::optional<LogLevel> loglevel;
    std::optional<std::string> output;
    /** The beds to slice. Every bed holding an object is sliced when empty. */
    std::vector<BedSelection> beds;
    std::optional<std::string> config_model_json_file;

    std::optional<bool> delete_after_load;
    /** Export nothing and fail when a sequentially printed bed has a collision (CLI). */
    std::optional<bool> fail_on_sequential_collision;
    std::optional<bool> ignore_nonexistent_config;
    std::optional<bool> single_instance;
    std::optional<bool> webdev;
    std::optional<uint16_t> threads;

    std::optional<bool> opengl_aa;
    std::optional<bool> opengl_compatibility;
    std::optional<bool> opengl_debug;
    std::optional<std::pair<int, int>> opengl_version;
    std::optional<bool> sw_renderer;
    std::optional<TestModeParams> test_mode;

    /** Directories of plugin bundles loaded for this run only (--plugin-dir), in their order. */
    std::vector<std::string> plugin_dirs;
    /**
     * The limits of the G-code post-processors (spec E06, 8.2): the times in seconds, the sizes
     * in MiB, -1 for the default, 0 for unlimited. Without a value, the preference applies.
     */
    std::optional<int> post_process_timeout;
    std::optional<int> post_process_export_timeout;
    std::optional<int> post_process_memory_limit;
    std::optional<int> post_process_output_limit;
};

/**
 * @brief Splits the arguments of one occurrence of a configuration option (see
 * ConfigOptionValue::arguments) as the command line splits a value: at the delimiter of the
 * option, a list in brackets into its items.
 * @param first_argument_read The printer name or the leading colon was removed from the first
 * argument, which is then split as an argument given on the command line.
 */
using ConfigOptionSplit = std::function<
    std::vector<std::string>(const std::vector<std::string>& arguments, bool first_argument_read)>;

/**
 * @brief Converts the arguments of a configuration option given on the command line into the
 * configuration item of a printer of @p technology, as the command line converts them.
 * @param arguments The arguments split by ConfigOptionValue::split.
 * @param named_printer The arguments followed a printer name.
 * @return The item, nothing when the printers of @p technology have no such option, or the error.
 */
using ConfigOptionConversion = std::function<tl::expected<
    std::optional<Domain::ConfigItem>,
    std::string>(
    Domain::PrinterTechnology technology,
    const std::vector<std::string>& arguments,
    bool named_printer
)>;

/**
 * @brief One occurrence of a configuration option on the command line, e.g. --layer-height.
 *
 * The value may start with the name of the printer it is given for, "<printer name>:<value>".
 * Only the CLI, which knows the printers of a project, reads the printer name and converts the
 * value for the technology of the printer.
 */
struct ConfigOptionValue
{
    /** The option, e.g. "--layer-height". */
    std::string option;
    /** The name of the configuration item, e.g. "layer_height". */
    std::string key;
    /**
     * The arguments as given on the command line, with the printer name if one is given. Only a
     * list given in brackets is split into its items.
     */
    std::vector<std::string> arguments;
    /**
     * The first argument on the command line starts with "[", a list in brackets, which names no
     * printer: its items are in arguments.
     */
    bool starts_with_list{false};
    /**
     * Several values given without a printer name for one printer make one value, as the
     * command line made them: the items of a list option are joined, a flag takes the value of
     * its last occurrence. Other options take one value per printer.
     */
    bool joins_values{false};
    /** The option applies to every printer and takes no printer name. */
    bool job_wide{false};
    /** Splits the arguments, nullptr to take them as they are. */
    std::shared_ptr<const ConfigOptionSplit> split;
    std::shared_ptr<const ConfigOptionConversion> convert;

    /** @return The arguments joined by commas, the value as an error message shows it. */
    std::string text() const;
};

class InitParams final
{
public:
    InitParams() = default;
    InitParams(int argc, char** argv);

    ActionParams action;
    InputParams input;
    TransformParams transform;
    MiscParams misc;

    /** The configuration options in the order they are given. */
    std::vector<ConfigOptionValue> config_options;

    int argc    = 0;
    char** argv = nullptr;

    std::optional<int> exit_code;
};

std::optional<LogLevel> log_level_from_env();

/**
 * @brief The log level the application starts with.
 *
 * The --loglevel option, else SLIC3R_LOGLEVEL, else the default of the application: errors only
 * for the command line (as in PrusaSlicer 2.9), info for the desktop app (trace in debug builds).
 */
LogLevel startup_log_level(const InitParams& init_params);

void init_paths(const InitParams& init_params);

/**
 * @brief Sets up logging, the platform detection and the resource directories.
 *
 * Log lines go to stderr. The log level requested on the command line (or by SLIC3R_LOGLEVEL)
 * applies from the first log line.
 */
void init_common(const InitParams& init_params);

} // namespace Slic3r::App
