#include "Slic3r/App/Launcher/ReadCLI.hpp"

#include "Slic3r/Domain/Config.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/PostProcessorEntry.hpp"
#include "Slic3r/Domain/Types.hpp"
#include "Slic3r/Semver.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <charconv>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <thread>
#include <iostream>
#include <limits>
#include <vector>
#include <string>
#include <string_view>

#include <boost/nowide/iostream.hpp>
#include <boost/optional.hpp>

#include <CLI/CLI.hpp>

using namespace Slic3r;
using namespace Slic3r::Domain;

namespace {

using ConstConfigBoxRefs = std::vector<std::reference_wrapper<const ConfigBox>>;

/** How the profile and configuration options name the printer of a project they are given for. */
const char* const printer_name_note =
    "Note: In a project with several printers, a profile or configuration option\n"
    "is given for one printer as <printer name>:<value>, e.g. --layer-height\n"
    "\"MK4:0.2\", repeated for every printer. The printer name is given as for\n"
    "--bed and ends at the first colon; a printer preset name containing a colon\n"
    "is given by the name used in the output file names. A value without a\n"
    "printer name is for the only printer holding objects, or for the selected\n"
    "printer when no printer holds objects; it is an error when objects are on\n"
    "the beds of several printers. A value starting with a colon names no\n"
    "printer, the value is the text after the colon, e.g. --start-gcode\n"
    "\":M117 MK4: ready\". Whether the text before the first colon names a\n"
    "printer depends on the printers of the project, so scripts should give\n"
    "every value that may contain a colon as \":<value>\" or with the printer\n"
    "name; a value naming a printer holding no objects, while the only printer\n"
    "holding objects gets no value of the option, is used with a warning. A\n"
    "flag takes the printer as --<flag>=<printer name>:<true|false>.\n"
    "--output-filename-format is used for every printer and takes no printer name.\n";

class CustomFormatter : public CLI::Formatter
{
private:
    bool m_show_full_fdm_help = false;
    bool m_show_full_sla_help = false;
    /** The negations of the flags, e.g. "--no-gcode-comments" of "--gcode-comments". */
    std::map<const CLI::Option*, std::string> m_negations;

public:
    std::string make_group(
        std::string group,
        bool is_positional,
        std::vector<const CLI::Option*> opts
    ) const override
    {
        if ((!m_show_full_fdm_help && group == "FDM configuration")
            || (!m_show_full_sla_help && group == "SLA configuration"))
        {
            return "";
        }

        std::string result = CLI::Formatter::make_group(group, is_positional, opts);

        // Append note after the input group.
        if (group == "Input" && !result.empty()) {
            result +=
                "\nNote: To load configuration from profiles, you need to set whole bunch of presets\n";
        }
        if ((group == "FDM configuration" || group == "SLA configuration") && !result.empty()) {
            result += std::string{"\n"} + printer_name_note;
        }

        return result;
    }

    std::string make_option_name(const CLI::Option* option, const bool is_positional) const override
    {
        std::string result  = CLI::Formatter::make_option_name(option, is_positional);
        const auto negation = m_negations.find(option);
        if (!is_positional && negation != m_negations.end()) {
            // The help splits the names at the commas and joins them by ", ".
            result += "," + negation->second;
        }
        return result;
    }

    /**
     * @brief Shows the flag @p negation, which is not shown on its own, beside the flag @p option.
     */
    void add_negation(const CLI::Option* option, const std::string& negation)
    {
        m_negations.emplace(option, negation);
    }

    void set_show_full_fdm_help(const bool show_full_fdm_help = true)
    {
        m_show_full_fdm_help = show_full_fdm_help;
    }

    void set_show_full_sla_help(const bool show_full_sla_help = true)
    {
        m_show_full_sla_help = show_full_sla_help;
    }
};

CLI::Option* add_vec2d_option(
    CLI::App& app,
    const std::string& option_name,
    std::optional<Vec2d>& variable,
    const std::string& option_description = ""
)
{
    return app
        .add_option_function<std::array<double, 2>>(
            option_name,
            [&variable](const std::array<double, 2>& arr) { variable = Vec2d(arr[0], arr[1]); },
            option_description
        )
        ->delimiter(',');
}

CLI::Option* add_vec3d_option(
    CLI::App& app,
    const std::string& option_name,
    std::optional<Vec3d>& variable,
    const std::string& option_description = ""
)
{
    return app
        .add_option_function<std::array<double, 3>>(
            option_name,
            [&variable](const std::array<double, 3>& arr)
            { variable = Vec3d(arr[0], arr[1], arr[2]); },
            option_description
        )
        ->delimiter(',');
}

/**
 * @brief Parses @p number, which has to be a number as a whole.
 * @throw CLI::ValidationError naming @p option_name and its @p argument if @p number is not
 * a number.
 */
double
parse_number(const std::string& option_name, const std::string& number, const std::string& argument)
{
    std::size_t parsed_length = 0;
    double value              = 0.;
    try {
        value = std::stod(number, &parsed_length);
    } catch (const std::logic_error&) {
        // std::invalid_argument or std::out_of_range
        parsed_length = 0;
    }
    if (parsed_length == 0 || parsed_length != number.length()) {
        throw CLI::ValidationError(option_name, "Expected a number, got '" + argument + "'");
    }
    return value;
}

Percentage parse_percentage(const std::string& option_name, const std::string& str)
{
    if (str.ends_with("%")) {
        const double value = parse_number(option_name, str.substr(0, str.length() - 1), str);
        return {Percentage{value}};
    } else {
        const double value = parse_number(option_name, str, str);
        return Percentage{value};
    }
}

FloatOrPercentage parse_float_or_percentage(const std::string& option_name, const std::string& str)
{
    if (str.ends_with("%")) {
        const double value = parse_number(option_name, str.substr(0, str.length() - 1), str);
        return {Percentage{value}};
    } else {
        const double value = parse_number(option_name, str, str);
        return {value};
    }
}

/**
 * @brief Sets @p value given to the command line option @p option_name into @p item.
 * @throw CLI::ValidationError naming @p option_name if @p item does not accept @p value.
 */
template <typename T>
void set_option_value(ConfigItem& item, const std::string& option_name, const T& value)
{
    try {
        item.set(value);
    } catch (const InvalidConfigValue& error) {
        throw CLI::ValidationError(option_name, error.what());
    }
}

/**
 * @brief Appends the items of a list in brackets as CLI11 expands it: recursively, split at the
 * commas outside quotes and inner brackets, without empty items. Other values are one item.
 */
void append_list_items(const std::string& value, std::vector<std::string>& items)
{
    if (value.size() >= 2 && value.front() == '[' && value.back() == ']') {
        for (const std::string& item :
             CLI::detail::split_up(value.substr(1, value.size() - 2), ','))
        {
            if (!item.empty()) {
                append_list_items(item, items);
            }
        }
    } else {
        items.push_back(value);
    }
}

/**
 * @brief Adds a profile option keeping one value per occurrence, the argument as given.
 *
 * The option takes one argument per occurrence, the following arguments are input files. CLI11
 * takes the argument as it is: its conversion to a vector would read a sole "{}" as an empty list
 * and "%%" as the end of an occurrence, both are valid preset names, and its expansion of a list
 * in brackets would take the next argument for an empty list "[]".
 * @param list The option takes a list of profiles, separated by commas: the CLI splits the list
 * after reading the printer name the value may start with. A list in brackets, "[A, [B, C]]", is
 * read as "A,B,C" here, as CLI11 expanded it before. Otherwise the argument is kept as given.
 */
CLI::Option* add_profile_option(
    CLI::App& app,
    const std::string& name,
    std::vector<std::string>& values,
    const bool list,
    const std::string& description
)
{
    const auto added_option = std::make_shared<const CLI::Option*>(nullptr);
    CLI::Option* option =
        app.add_option(
               name,
               [&values, added_option, list](const CLI::results_t&)
               {
                   // The one argument of the occurrence, also a trailing comma of a name.
                   const CLI::results_t& arguments = (*added_option)->results();
                   std::string value = arguments.empty() ? std::string{} : arguments.front();
                   if (list && value.size() >= 2 && value.front() == '[' && value.back() == ']') {
                       std::vector<std::string> items;
                       append_list_items(value, items);
                       value.clear();
                       for (std::size_t index = 0; index < items.size(); ++index) {
                           value += (index == 0 ? "" : ",") + items[index];
                       }
                   }
                   values.push_back(std::move(value));
                   return true;
               },
               description
        )
            // The callback gets the argument of every occurrence on its own.
            ->trigger_on_parse()
            ->multi_option_policy(CLI::MultiOptionPolicy::TakeAll);
    *added_option = option;
    // One argument, taken as it is: no bracket expansion without a vector of arguments.
    option->expected(1)->allow_extra_args(false);
    return option;
}

void add_input_options(CLI::App& app, App::InitParams& params)
{
    app.option_defaults()->group("Input");

    // The printer name a profile option may start with.
    const std::string printer_prefix_help =
        " When the objects of a project are on the beds of several printers, give the printer as "
        "<printer name>:<profile> and repeat the option for every printer. The printer name is "
        "given as for --bed and ends at the first colon, a printer preset name containing a colon "
        "is given by the name used in the output file names. A value starting with a colon names "
        "no printer, the profile follows the colon; scripts should give a profile name that may "
        "contain a colon as \":<profile>\", since whether the text before it names a printer "
        "depends on the project.";

    // A list profile option takes one argument, as --bed.
    const std::string list_argument_help =
        " The option takes one argument, several profiles are separated by commas; the following "
        "arguments are input files.";

    // One file per occurrence: the arguments that follow are input files.
    add_profile_option(
        app,
        "--load",
        params.input.config_files,
        false,
        "Load configuration from the specified JSON file in the format produced by --save "
        "(identical to the configuration stored inside 3MF files). A configuration of "
        "PrusaSlicer 2.x (an INI file from Export Config, or a G-code file) is imported: the "
        "values PrusaSlicer 3.0 cannot import as they are, are listed on the standard error "
        "output. Repeat the option to combine several 2.x configurations (for example a printer, "
        "a print and a filament INI), a value of a later file replaces an earlier one."
    )
        ->option_text("FILE");

    add_profile_option(
        app,
        "--material-profile",
        params.input.material_profile_presets,
        true,
        "Name(s) of the material preset(s) used for slicing (comma-separated). Could be "
        "filaments or sla_material preset name(s) depending on printer technology."
            + list_argument_help
            + printer_prefix_help
    )
        ->option_text("[PRINTER:]ABCD[,...]");

    add_profile_option(
        app,
        "--tool-print-profile",
        params.input.tool_profile_presets,
        true,
        "Name(s) of the tool print preset(s) used for slicing (comma-separated)."
            + list_argument_help
            + printer_prefix_help
    )
        ->option_text("[PRINTER:]ABCD[,...]");

    add_profile_option(
        app,
        "--print-profile",
        params.input.print_profile_presets,
        false,
        "Name of the print preset used for slicing." + printer_prefix_help
    )
        ->option_text("[PRINTER:]ABCD");

    add_profile_option(
        app,
        "--printer-profile",
        params.input.printer_profile_presets,
        false,
        "Name of the printer preset used for slicing." + printer_prefix_help
    )
        ->option_text("[PRINTER:]ABCD");

    app.add_option("Input-files", params.input.input_files, "Input files to process.")
        ->type_name("FILES");
}

void add_transform_options(CLI::App& app, App::InitParams& params)
{
    app.option_defaults()->group("Transform");

    add_vec2d_option(
        app,
        "--align-xy",
        params.transform.align_xy,
        "Align the model to the given point."
    )
        ->type_name("X,Y");

    app.add_flag(
        "--arrange-rotations",
        params.transform.arrange_rotations,
        "Let the arrange rotate the models to fit more of them on a bed (slower)."
    );

    add_vec2d_option(
        app,
        "--center",
        params.transform.center,
        "Center the print around the given center. With several beds, the objects of every bed are "
        "centered on their bed."
    )
        ->type_name("X,Y");

    app.add_option("--cut", params.transform.cut_z, "Cut model at the given Z.")->type_name("N");

    app.add_flag(
        "--dont-arrange",
        params.transform.dont_arrange,
        "Do not rearrange the given models before merging and keep their original XY coordinates. "
        "With sequential printing (complete_objects), the arrange places and orders the models so "
        "that the extruder does not hit an already printed one. It runs after all other "
        "transformations, before anything is written; when it fails, e.g. for a model too large "
        "for the bed, nothing is written and the exit code is 4. With --center, --align-xy or "
        "--duplicate-grid, the exported models keep their placement and only the G-code is "
        "arranged. With --dont-arrange, nothing is arranged for sequential printing and "
        "--duplicate uses the ordinary arrange."
    );

    app.add_option("--duplicate", params.transform.duplicate, "Multiply copies by this factor.")
        ->type_name("N");

    app.add_option(
           "--duplicate-grid",
           params.transform.duplicate_grid,
           "Multiply copies by creating a grid."
    )
        ->type_name("X,Y")
        ->delimiter(',');

    app.add_flag(
           "--ensure-on-bed,!--no-ensure-on-bed",
           params.transform.ensure_on_bed,
           "Lift the object above the bed when it is partially below. Enabled by default, use --no-ensure-on-bed to disable."
    )
        ->default_val(true);

    app.add_flag(
        "--merge,-m",
        params.transform.merge,
        "Arrange the supplied models in a plate and merge them in a single model in order to perform actions once. "
        "Models that do not fit on one bed are arranged onto further beds."
    );

    auto update_rotation = [&params](size_t index, double value)
    {
        assert(index < 3);

        if (!params.transform.rotation.has_value()) {
            params.transform.rotation = Vec3d::Zero();
        }

        params.transform.rotation.value()(static_cast<int>(index)) = value;
    };

    app.add_option_function<double>(
           "--rotate-x",
           [update_rotation](double value) { update_rotation(0, value); },
           "Rotation angle around the X axis in degrees."
    )
        ->type_name("N");

    app.add_option_function<double>(
           "--rotate-y",
           [update_rotation](double value) { update_rotation(1, value); },
           "Rotation angle around the Y axis in degrees."
    )
        ->type_name("N");

    app.add_option_function<double>(
           "--rotate-z,--rotate",
           [update_rotation](double value) { update_rotation(2, value); },
           "Rotation angle around the Z axis in degrees."
    )
        ->type_name("N");

    app.add_option_function<std::string>(
           "--scale",
           [&params](const std::string& str)
           { params.transform.scale = parse_float_or_percentage("--scale", str); },
           "Scaling factor or percentage."
    )
        ->type_name("N");

    add_vec3d_option(
        app,
        "--scale-to-fit",
        params.transform.scale_to_fit,
        "Scale to fit the given volume."
    )
        ->type_name("X,Y,Z")
        ->check(CLI::PositiveNumber);

    app.add_flag(
        "--split",
        params.transform.split,
        "Detect unconnected parts in the given model(s) and split them into separate objects."
    );
}

/**
 * @brief Returns @p text without the spaces at its ends.
 */
std::string trim_spaces(const std::string_view text)
{
    const std::size_t begin = text.find_first_not_of(' ');
    if (begin == std::string_view::npos) {
        return {};
    }
    return std::string{text.substr(begin, text.find_last_not_of(' ') + 1 - begin)};
}

/**
 * @brief Parses one bed of --bed, "N" or "<printer name>:N".
 * @return Nothing when @p text is not a bed.
 */
std::optional<App::BedSelection> parse_bed_selection(const std::string_view text)
{
    // A printer name may contain a colon, the bed number cannot.
    const std::size_t separator = text.rfind(':');
    const std::string number_text =
        trim_spaces(separator == std::string_view::npos ? text : text.substr(separator + 1));

    // A leading zero is refused: CLI11 read "010" as the octal number 8, a decimal reading would
    // silently select another bed.
    if (number_text.size() > 1 && number_text.front() == '0') {
        return std::nullopt;
    }

    App::BedSelection result;
    const char* const number_end = number_text.data() + number_text.size();
    const auto [parsed_end, parse_error] =
        std::from_chars(number_text.data(), number_end, result.bed_number);
    if (number_text.empty()
        || parse_error != std::errc{}
        || parsed_end != number_end
        || result.bed_number == 0)
    {
        return std::nullopt;
    }

    if (separator != std::string_view::npos) {
        result.printer_name = trim_spaces(text.substr(0, separator));
        if (result.printer_name->empty()) {
            return std::nullopt;
        }
    }
    return result;
}

/**
 * @brief Parses the comma-separated beds of one --bed argument.
 *
 * Every comma separates two beds. A printer name in output file names has no comma, a printer
 * whose printer preset name has one is given by its name in output file names.
 * @throws CLI::ValidationError When the text is not a list of beds.
 */
std::vector<App::BedSelection> parse_bed_selections(const std::string& text)
{
    std::vector<App::BedSelection> result;
    std::size_t begin = 0;
    while (begin <= text.size()) {
        std::size_t end = text.find(',', begin);
        if (end == std::string::npos) {
            end = text.size();
        }
        const std::string_view item = std::string_view{text}.substr(begin, end - begin);
        std::optional<App::BedSelection> bed_selection = parse_bed_selection(item);
        if (!bed_selection.has_value()) {
            throw CLI::ValidationError(
                "--bed",
                "Expected N or <printer name>:N with a 1-based bed number N, got '"
                    + std::string{item}
                    + "'"
            );
        }
        result.push_back(std::move(bed_selection.value()));
        begin = end + 1;
    }
    return result;
}

/**
 * @brief Adds --plugin-dir, the plugin bundles loaded for this run only.
 */
void add_plugin_dir_option(CLI::App& app, App::MiscParams& misc)
{
    app.add_option_function<std::string>(
           "--plugin-dir",
           [&misc](const std::string& value) { misc.plugin_dirs.push_back(value); },
           "Load the plugin bundles of the directory for this run only, without installing or "
           "verifying them: a directory of bundles, or a bundle itself. Repeat the option for "
           "several directories. A bundle given here is used instead of an installed copy of it."
    )
        ->type_name("DIR")
        ->check(CLI::ExistingDirectory)
        // One directory per occurrence, the following arguments are input files.
        ->trigger_on_parse()
        ->multi_option_policy(CLI::MultiOptionPolicy::TakeAll)
        ->expected(1)
        ->allow_extra_args(false);
}

/**
 * @brief Adds the options of the limits of the G-code post-processors (spec E06, 8.2), as the
 * preferences store them.
 * @param export_timeout Also the limit of the on_export entry point, which runs only for an
 * export of a sliced bed.
 */
void add_post_process_limit_options(CLI::App& app, App::MiscParams& misc, const bool export_timeout)
{
    const auto add_limit =
        [&app](
            const std::string& name,
            std::optional<int>& value,
            const std::string& description,
            const std::string& unit
        )
    {
        app.add_option(
               name,
               value,
               description
                   + " -1 is the default, 0 means unlimited. By default, the value of the "
                     "preferences of the desktop app is used."
        )
            ->type_name(unit)
            ->check(CLI::Range(-1, std::numeric_limits<int>::max()));
    };
    add_limit(
        "--post-process-timeout",
        misc.post_process_timeout,
        "The longest time a G-code post-processor may run on a bed, in seconds (default 600).",
        "SECONDS"
    );
    if (export_timeout) {
        add_limit(
            "--post-process-export-timeout",
            misc.post_process_export_timeout,
            "The longest time the on_export entry point of a G-code post-processor may run on "
            "an exported file, in seconds (default 10).",
            "SECONDS"
        );
    }
    add_limit(
        "--post-process-memory-limit",
        misc.post_process_memory_limit,
        "The memory a G-code post-processor may use, in MiB (default: 1024 or 4 times the size "
        "of the G-code, whichever is larger).",
        "MIB"
    );
    add_limit(
        "--post-process-output-limit",
        misc.post_process_output_limit,
        "The size of the G-code a post-processor may write, in MiB (default: 8 times the size of "
        "the G-code plus 64).",
        "MIB"
    );
}

void add_misc_options(CLI::App& app, App::InitParams& params)
{
    app.option_defaults()->group("Other options");

    app.add_option_function<std::vector<std::string>>(
           "--bed",
           [&params](const std::vector<std::string>& values)
           {
               for (const std::string& value : values) {
                   std::vector<App::BedSelection> bed_selections = parse_bed_selections(value);
                   params.misc.beds.insert(
                       params.misc.beds.end(),
                       bed_selections.begin(),
                       bed_selections.end()
                   );
               }
           },
           "Slice only the given beds (comma-separated). A bed is given by its 1-based number N "
           "(decimal, without leading zeros), "
           "or as <printer name>:N when the objects are on the beds of several printers. The "
           "printer name is the one used in the output file names, which takes precedence, or "
           "the printer preset name when no other printer has it. A printer preset name "
           "containing a comma cannot be "
           "used, give the name used in the output file names instead. The names are those of "
           "the printers as loaded, before --printer-profile changes their printer presets and "
           "so the names in the output file names. By default, every bed "
           "holding an object is sliced. With a single bed given, --output is used as it is."
    )
        ->type_name("[PRINTER:]N[,...]")
        // One comma-separated argument, the following arguments are input files.
        ->allow_extra_args(false);

    // TODO: --config-compatibility is not implemented yet.

    app.add_option(
           "--datadir",
           params.misc.datadir,
           "Load and store settings at the given directory. This is useful for maintaining "
           "different profiles or including configurations from a network storage."
    )
        ->type_name("ABCD");

    app.add_flag(
        "--delete-after-load",
        params.misc.delete_after_load,
        "Delete files after loading."
    );

    app.add_flag(
        "--fail-on-sequential-collision",
        params.misc.fail_on_sequential_collision,
        "With sequential printing (complete_objects), export nothing and exit with code 3 when "
        "the extruder would hit an already printed object, or when this cannot be checked. By "
        "default, it is only reported as a warning. A failed arrange for sequential printing "
        "always exits with code 4, see --dont-arrange. Cannot be combined with --save, "
        "--export-stl, --export-obj, --export-3mf or --export-config-schema."
    );

    app.add_flag(
        "--ignore-nonexistent-config",
        params.misc.ignore_nonexistent_config,
        "Do not fail if a file supplied to --load does not exist."
    );

    app.add_option(
           "--loglevel",
           params.misc.loglevel,
           "Sets logging sensitivity. 0:critical, 1:error, 2:warning, 3:info, 4:debug, "
           "5:trace. For example, --loglevel=2 logs critical, error and warning messages. "
           "Default at startup: 1 on the command line, 3 in the desktop app (5 in debug "
           "builds). Overrides the SLIC3R_LOGLEVEL environment variable."
    )
        ->type_name("N")
        ->check(
            CLI::Range(
                static_cast<int>(Slic3r::LogLevel::Critical),
                static_cast<int>(Slic3r::LogLevel::Trace)
            )
        );

    app.add_flag(
        "--opengl-aa",
        params.misc.opengl_aa,
        "Automatically select the highest number of samples for OpenGL antialiasing."
    );

    app.add_flag(
        "--opengl-compatibility",
        params.misc.opengl_compatibility,
        "Enable OpenGL compatibility profile"
    );

    app.add_flag(
        "--opengl-debug",
        params.misc.opengl_debug,
        "Activate OpenGL debug output on graphic cards which support it (OpenGL 4.3 or higher)"
    );

    app.add_option_function<std::string>(
           "--opengl-version",
           [&params](const std::string& opengl_version_str)
           {
               const Semver opengl_minimum    = Semver(3, 2, 0);
               boost::optional<Semver> semver = Semver::parse(opengl_version_str);
               if (semver.has_value() && (*semver) >= opengl_minimum) {
                   params.misc.opengl_version = std::make_pair(semver->maj(), semver->min());
                   // TODO: Add validation of supported OpenGL versions.
                   /*
                   if (std::find(GUI::OpenGLVersions::core.begin(), GUI::OpenGLVersions::core.end(), std::make_pair(version.first, version.second)) == GUI::OpenGLVersions::core.end()) {
                       params.misc.opengl_version = { 0, 0 };
                       boost::nowide::cerr << "Required OpenGL version " << opengl_version_str << " not recognized.\n Option 'opengl-version' ignored." << std::endl;
                   }
                   */
               } else {
                   boost::nowide::cerr
                       << "Required OpenGL version "
                       << opengl_version_str
                       << " is invalid. Must be greater than or equal to "
                       << opengl_minimum.to_string()
                       << "\n Option 'opengl-version' ignored."
                       << std::endl;
               }
           },
           "Select a specific version of OpenGL"
    )
        ->type_name("ABCD");

    app.add_option(
           "--output,-o",
           params.misc.output,
           "The file where the output will be written (if not specified, it will be based on the input file). "
           "When several beds are sliced, one file per bed is written and the bed number is appended "
           "to the file name, e.g. out_bed2.gcode. When the objects are on the beds of several "
           "printers, the printer name is appended too, e.g. out_MK4_bed2.gcode. A file name made "
           "from the output filename format (when --output is a directory or not given) gets no "
           "bed number when the format uses [bed_number] and no printer name when it uses "
           "[printer_name]."
    )
        ->type_name("ABCD");

    add_plugin_dir_option(app, params.misc);
    add_post_process_limit_options(app, params.misc, true);

    app.add_flag(
        "--single-instance,!--no-single-instance,--single-instance-on-url",
        params.misc.single_instance,
        "If enabled, the command line arguments are sent to an existing instance of GUI PrusaSlicer, "
        "or an existing PrusaSlicer window is activated. Overrides the \"single_instance\" configuration "
        "value from application preferences."
    );

    app.add_flag(
        "--sw-renderer",
        params.misc.sw_renderer,
        "Render with a software renderer. The bundled MESA software renderer is loaded "
        "instead of the default OpenGL driver."
    );

    app.add_flag(
        "--webdev",
        params.misc.webdev,
        "Enable webdev tools in webview components."
    );

    app.add_option(
           "--threads",
           params.misc.threads,
           "Sets the maximum number of threads the slicing process will use. "
           "If not defined, it will be decided automatically."
    )
        ->type_name("N")
        ->check(CLI::Range(1, static_cast<int>(std::thread::hardware_concurrency())));
}

void add_action_options(CLI::App& app, App::InitParams& params)
{
    app.option_defaults()->group("Actions");

    // Export options
    app.add_flag("--export-3mf", params.action.export_3mf, "Export the model(s) as 3MF.");

    app.add_flag(
        "--export-gcode,--gcode,-g",
        params.action.export_gcode,
        "Slice the model and export toolpaths as G-code, one file per bed holding an object."
    );

    app.add_flag("--export-obj", params.action.export_obj, "Export the model(s) as OBJ.");

    app.add_flag(
        "--export-sla,--sla",
        params.action.export_sla,
        "Slice the model and export SLA printing layers as PNG, one archive per bed holding an object."
    );

    app.add_flag("--export-stl", params.action.export_stl, "Export the model(s) as STL.");

    app.add_flag(
        "--gcodeviewer",
        params.action.gcode_viewer,
        "Visualize an already sliced and saved G-code."
    );

    // Help options
    app.add_flag(
        "--help-fff",
        params.action.help_fff,
        "Show the full list of print/G-code configuration options."
    );

    app.add_flag(
        "--help-sla",
        params.action.help_sla,
        "Show the full list of SLA print configuration options."
    );

    // Other actions
    app.add_flag(
        "--info",
        params.action.model_info,
        "Write information about the model to the console."
    );

    app.add_flag(
        "--query-print-tool-filament-profiles",
        params.action.query_print_tool_filament_profiles,
        "Get list of print profiles, tool print profiles and filament profiles for the selected 'printer-profile' into JSON. "
        "Note: To print out JSON into file use 'output' option. To specify configuration folder use 'datadir' option."
    );

    app.add_flag(
        "--query-printer-models",
        params.action.query_printer_models,
        "Get list of installed printer models (both FFF and SLA) into JSON. "
        "To print out JSON into file use 'output' option. To specify configuration folder use 'datadir' option."
    );

    app.add_option_function<std::string>(
           "--save",
           [&params](const std::string& file)
           {
               params.action.configuration_save = true;
               if (!params.misc.output.has_value()) {
                   params.misc.output = file;
               }
           },
           "Save the configuration of the printer to FILE (for example config.json) as a "
           "configuration file of PrusaSlicer 3.0 in JSON: the selected presets and printer "
           "(\"preset\"), the configuration values (\"configuration\") and the virtual "
           "extruders (\"virtual_extruders\"), as a 3MF project stores them with its printer. "
           "--output, when given, is written instead of FILE. "
           "File > Export > Export Config of the desktop application writes the same file. "
           "PrusaSlicer 3.0 loads it with --load; PrusaSlicer 2.x cannot load it."
    )
        ->option_text("FILE");

    app.add_flag(
        "--slice,-s",
        params.action.slice,
        "Slice the model and export the result. The printer technology (FFF or SLA) is determined by the selected printer profile."
    );

    // Allow using at most one action simultaneously from this group.
    auto& preset_updater_action_group = *app.add_option_group("Preset Updater");
    preset_updater_action_group.required(false);
    preset_updater_action_group.require_option(0, 1);

    preset_updater_action_group.add_flag(
        "--preset-update",
        params.action.preset_updater_perform,
        "Preset Updater performs all available reconfigurations. This action includes downloading possible update files from servers for all currently selected sources. After this action all profiles should be up-to-date."
    );

    preset_updater_action_group.add_flag(
        "--preset-update-list",
        params.action.preset_updater_sync,
        "Preset Updater performs check of reconfigurations and prints result in json format. This includes downloading possible update files from servers for all currently selected sources."
    );

    preset_updater_action_group
        .add_option_function<std::string>(
            "--preset-update-add-local",
            [&params](const std::string& file)
            {
                params.action.preset_updater_add_local = true;
                if (!params.misc.output.has_value()) {
                    params.misc.output = file;
                }
            },
            "Adds local source to Preset Updater sources. The source is specified by a path to a zip file."
        )
        ->option_text("ABCD");

    preset_updater_action_group
        .add_option_function<std::string>(
            "--preset-update-remove-local",
            [&params](const std::string& file)
            {
                params.action.preset_updater_remove_local = true;
                if (!params.misc.output.has_value()) {
                    params.misc.output = file;
                }
            },
            "Removes local source from Preset Updater by UUID."
        )
        ->option_text("ABCD");

    preset_updater_action_group.add_flag(
        "--preset-update-sources",
        params.action.preset_updater_list_repos,
        "Lists all sources of Preset Updater in json format."
    );

    preset_updater_action_group
        .add_option_function<std::string>(
            "--preset-update-select-source",
            [&params](const std::string& file)
            {
                params.action.preset_updater_switch_repo = true;
                if (!params.misc.output.has_value()) {
                    params.misc.output = file;
                }
            },
            "Selects or unselects Preset Updater Source by given UUID. If source is selected, automatically unselects other sources with same id."
        )
        ->option_text("ABCD");

    preset_updater_action_group.add_flag(
        "--preset-update-cleanup",
        params.action.preset_updater_cleanup,
        "Deletes all files previously staged for update by preset-update-list."
    );

    app.add_option_function<std::string>(
           "--export-config-schema",
           [&params](const std::string& file)
           {
               params.action.dump_json_model = true;
               if (!params.misc.config_model_json_file.has_value()) {
                   params.misc.config_model_json_file = file;
               }
           },
           "Save preset/config data model description into a JSON file."
    )
        ->option_text("FILE");

    app.add_flag(
           "--generate-preset-cache",
           params.action.generate_preset_cache,
           "Generate preset bundle cache for faster debug build startup."
    )
        ->group("");

    app.add_option_function<std::string>(
           "--test",
           [&params](const std::string& value)
           {
               const size_t separator = value.find(':');
               if (separator == std::string::npos) {
                   throw CLI::ValidationError("--test", "Expected <port>:<password>, got '" + value + "'");
               }
               const std::string port_str = value.substr(0, separator);
               std::string password = value.substr(separator + 1);
               unsigned port = 0;
               const auto [end, ec] = std::from_chars(port_str.data(), port_str.data() + port_str.size(), port);
               if (ec != std::errc{} || end != port_str.data() + port_str.size() || port < 1 || port > 65535) {
                   throw CLI::ValidationError("--test", "Port must be an integer in 1..65535, got '" + port_str + "'");
               }
               if (password.empty()) {
                   throw CLI::ValidationError("--test", "Password must not be empty");
               }
               params.misc.test_mode = App::TestModeParams{static_cast<uint16_t>(port), std::move(password)};
           }
    )
        ->group("");
}

/**
 * @brief The definitions of a configuration option for the printer technologies having it.
 */
struct ConfigOptionDefs
{
    struct Def
    {
        const ConfigItemDef* def;
        ConfigLocation location;
    };

    std::optional<Def> fff;
    std::optional<Def> sla;
};

/**
 * @brief Tells whether an empty value of the option of @p def is an empty list, as in
 * PrusaSlicer 2.x: for a list of strings whose default is the empty list, e.g.
 * --gcode-substitutions "".
 */
bool empty_value_is_empty_list(const ConfigOptionDefs::Def& def)
{
    bool result = false;
    ConfigItem{*def.def, def.location}.visit(
        [&result](const auto& default_value)
        {
            if constexpr (std::is_same_v<
                              std::remove_cvref_t<decltype(default_value)>,
                              std::vector<std::string>>)
            {
                result = default_value.empty();
            }
        }
    );
    return result;
}

/**
 * @brief Tells whether @p arguments of one occurrence of an option are its empty value.
 */
bool is_empty_value(const std::vector<std::string>& arguments)
{
    return arguments.size() == 1 && arguments.front().empty();
}

template <typename T>
struct IsVector : std::false_type
{};

template <typename T, typename Allocator>
struct IsVector<std::vector<T, Allocator>> : std::true_type
{};

/**
 * @brief Parses @p argument, the value of one occurrence of the flag @p option_name: "true" or
 * "1" sets the option, "false" or "0" clears it.
 * @throw CLI::ValidationError naming @p option_name for any other value.
 */
bool parse_flag_value(const std::string& option_name, const std::string& argument)
{
    if (argument == "true" || argument == "1") {
        return true;
    }
    if (argument == "false" || argument == "0") {
        return false;
    }
    throw CLI::ValidationError(option_name, "Expected true, false, 1 or 0, got '" + argument + "'");
}

/**
 * @brief Converts @p arguments of the configuration option @p option_name into an item of
 * @p def, as the command line converted them.
 * @param named_printer The arguments followed a printer name. A flag then takes the one value
 * of its occurrence, without a printer name the value of its last occurrence.
 * @throw CLI::Error as the command line threw for a value it cannot convert.
 */
ConfigItem convert_config_option(
    const std::string& option_name,
    const ConfigOptionDefs::Def& def,
    const std::vector<std::string>& arguments,
    const bool named_printer
)
{
    ConfigItem result{*def.def, def.location};
    const ConfigItem visited{*def.def, def.location};
    visited.visit(
        [&option_name, &arguments, named_printer, &result](const auto& item_value)
        {
            using ValueType = std::remove_cvref_t<decltype(item_value)>;
            // Converts the arguments as an option of the type T does.
            const auto convert = [&option_name, &arguments]<typename T>()
            {
                T value{};
                if (!CLI::detail::lexical_conversion<T, T>(arguments, value)) {
                    throw CLI::ConversionError(option_name, arguments);
                }
                return value;
            };

            if constexpr (std::is_same_v<ValueType, EnumWrapper>) {
                set_option_value(result, option_name, convert.template operator()<std::string>());
            } else if constexpr (std::is_same_v<ValueType, Domain::EnumVectorWrapper>) {
                set_option_value(
                    result,
                    option_name,
                    convert.template operator()<std::vector<std::string>>()
                );
            } else if constexpr (std::is_same_v<ValueType, Domain::Percentage>) {
                result.set(
                    parse_percentage(option_name, convert.template operator()<std::string>())
                );
            } else if constexpr (std::is_same_v<ValueType, Domain::FloatOrPercentage>) {
                result.set(parse_float_or_percentage(
                    option_name,
                    convert.template operator()<std::string>()
                ));
            } else if constexpr (std::is_same_v<ValueType, bool>) {
                // Every occurrence of the flag gives one value, the last one counts. A value
                // after a printer name is the value of one occurrence.
                if (arguments.empty() || (named_printer && arguments.size() != 1)) {
                    throw CLI::ValidationError(
                        option_name,
                        "Expected true, false, 1 or 0, got '"
                            + CLI::detail::join(arguments, ",")
                            + "'"
                    );
                }
                bool value = false;
                for (const std::string& argument : arguments) {
                    value = parse_flag_value(option_name, argument);
                }
                result.set(value);
            } else if constexpr (std::is_same_v<ValueType, std::vector<std::string>>) {
                // As in PrusaSlicer 2.x, an empty value is an empty list for an option whose
                // default is an empty list, e.g. --gcode-substitutions "".
                if (item_value.empty() && (arguments.empty() || is_empty_value(arguments))) {
                    result.set(ValueType{});
                } else {
                    result.set(convert.template operator()<ValueType>());
                }
            } else {
                result.set(convert.template operator()<ValueType>());
            }
        }
    );
    return result;
}

/**
 * @brief How the command line reads the arguments of a configuration option taking values, as
 * CLI::App::add_option_function<ArgType>() sets the option up.
 */
struct ConfigOptionArguments
{
    std::string type_name;
    int type_size_min{1};
    int type_size_max{1};
    int expected{1};
    /** The delimiter splitting a value, '\0' for none. */
    char delimiter{'\0'};

    template <typename ArgType>
    static ConfigOptionArguments of(const char delimiter)
    {
        return ConfigOptionArguments{
            .type_name     = CLI::detail::type_name<ArgType>(),
            .type_size_min = CLI::detail::type_count_min<ArgType>::value,
            .type_size_max = CLI::detail::type_count<ArgType>::value,
            .expected      = CLI::detail::expected_count<ArgType>::value,
            .delimiter     = delimiter
        };
    }

    /**
     * @brief Sets up @p option to read the arguments, splitting a value at @p delimiter.
     */
    void set_up(CLI::Option& option, const char delimiter) const
    {
        option.type_name(type_name);
        option.type_size(type_size_min, type_size_max);
        option.expected(expected);
        option.delimiter(delimiter);
    }

    /**
     * @return An item takes several arguments, the command line completes a partial item with an
     * empty argument.
     */
    bool completes_items() const
    {
        return type_size_max != type_size_min;
    }
};

/**
 * @brief Returns @p argument escaped for CLI::Option::add_result() to add it as it is, when it
 * would be split as a list in brackets otherwise.
 */
std::string escape_argument(const std::string& argument)
{
    if (argument.size() < 2 || argument.front() != '[' || argument.back() != ']') {
        return argument;
    }
    // "[[" and "]]" around the doubled characters, which the command line reads as the
    // characters in single brackets.
    std::string result{"[["};
    for (std::size_t index = 1; index + 1 < argument.size(); ++index) {
        result += argument[index];
        result += argument[index];
    }
    return result + "]]";
}

/**
 * @brief Splits @p arguments as the command line splits the arguments of one occurrence of an
 * option read as @p option_arguments, see App::ConfigOptionSplit.
 *
 * The arguments were read without a delimiter: they are the arguments of the command line, only a
 * list in brackets is already split into its items, which are split at the delimiter only.
 */
std::vector<std::string> split_config_arguments(
    const ConfigOptionArguments& option_arguments,
    const std::vector<std::string>& arguments,
    const bool first_argument_read
)
{
    CLI::App app;
    CLI::Option* option =
        app.add_option("--option", [](const CLI::results_t&) { return true; }, "", false);
    option_arguments.set_up(*option, option_arguments.delimiter);
    for (std::size_t index = 0; index < arguments.size(); ++index) {
        option->add_result(
            index == 0 && first_argument_read ? arguments[index] : escape_argument(arguments[index])
        );
    }
    const int collected = static_cast<int>(option->results().size());
    if (option_arguments.completes_items() && collected % option_arguments.type_size_max != 0) {
        option->add_result(std::string{});
    }
    return option->results();
}

/**
 * @brief Returns @p arguments split by split_config_arguments() as the command line passes them
 * to the conversion of the option @p option_name.
 * @throw CLI::Error as the command line threw, e.g. for too many values.
 */
std::vector<std::string> reduce_config_arguments(
    const std::string& option_name,
    const ConfigOptionArguments& option_arguments,
    const std::vector<std::string>& arguments
)
{
    CLI::App app;
    CLI::Option* option =
        app.add_option(option_name, [](const CLI::results_t&) { return true; }, "", false);
    option_arguments.set_up(*option, option_arguments.delimiter);
    for (const std::string& argument : arguments) {
        option->add_result(escape_argument(argument));
    }
    return option->reduced_results();
}

/**
 * @brief The definitions of a configuration option and how the command line reads its arguments.
 */
struct ConfigOption
{
    ConfigOptionDefs defs;
    /** Nothing for a flag. */
    std::optional<ConfigOptionArguments> arguments;
    /**
     * Checks a converted value beyond its type, nullptr for none.
     * @throw CLI::Error for a value the option does not take.
     */
    std::function<void(const std::string& option_name, const ConfigItem& item)> check;
};

/** The configuration options by the option, e.g. "--layer-height". */
using ConfigOptionsByName = std::map<std::string, std::shared_ptr<ConfigOption>>;

/**
 * @brief Converts @p arguments split by split_config_arguments() into an item of @p def, as the
 * command line converted them.
 * @throw CLI::Error as the command line threw for a value it cannot convert.
 */
ConfigItem convert_config_arguments(
    const std::string& option_name,
    const ConfigOption& option,
    const ConfigOptionDefs::Def& def,
    const std::vector<std::string>& arguments,
    const bool named_printer
)
{
    ConfigItem item = convert_config_option(
        option_name,
        def,
        option.arguments.has_value() ?
            reduce_config_arguments(option_name, option.arguments.value(), arguments) :
            arguments,
        named_printer
    );
    if (option.check) {
        option.check(option_name, item);
    }
    return item;
}

/**
 * @brief Checks the entries of a list of G-code post-processors given on the command line (D21):
 * a JSON entry is taken as it is, an invalid one fails the bed at slicing (D20); other text must
 * be the short form <bundle id>.<plugin id>[@<version>].
 * @throw CLI::ValidationError for text that is neither.
 */
void check_post_processor_entries(const std::string& option_name, const ConfigItem& item)
{
    for (const std::string& entry : item.get<std::vector<std::string>>()) {
        if (Domain::is_post_processor_json_text(entry)) {
            continue;
        }
        const tl::expected<Domain::PostProcessorShorthand, std::string> shorthand =
            Domain::PostProcessorShorthand::parse(entry);
        if (!shorthand.has_value()) {
            throw CLI::ValidationError(option_name, shorthand.error());
        }
    }
}

/**
 * @return The help of the option of a list of G-code post-processors (D21).
 */
std::string post_processor_list_description(const ConfigItemDef& def)
{
    const bool print_list = def.name == "print_post_processors";
    return std::string{"A G-code post-processor (Lua plugin) of the "}
        + (print_list ? "print" : "printer")
        + " settings, which run "
        + (print_list ? "before" : "after")
        + " those of the "
        + (print_list ? "printer" : "print")
        + " settings. Repeat the option for several post-processors, they run in the order of "
          "the options. The value is a JSON entry, e.g. "
          "{\"plugin\":\"<bundle id>.<plugin id>\",\"version\":\"1.0.0\",\"enabled\":true,"
          "\"params\":{}}, or the short form <bundle id>.<plugin id>[@<version>] of an enabled "
          "entry without parameters (the installed version when none is given). Given on the "
          "command line, the option replaces the whole list of the presets and of a 3MF project; "
          "an empty value gives an empty list. See also --plugin-dir.";
}

/**
 * @brief Splits @p value, see App::ConfigOptionSplit.
 */
std::vector<std::string> split_config_option_value(
    const ConfigOption& option,
    const std::vector<std::string>& arguments,
    const bool first_argument_read
)
{
    // An empty value of a list whose empty value is the empty list has no items, so that it adds
    // none when the occurrences of the option are joined, as in PrusaSlicer 2.x.
    if (is_empty_value(arguments)
        && std::ranges::any_of(
            std::array{&option.defs.fff, &option.defs.sla},
            [](const std::optional<ConfigOptionDefs::Def>* def)
            { return def->has_value() && empty_value_is_empty_list(def->value()); }
        ))
    {
        return {};
    }
    return option.arguments.has_value() ?
        split_config_arguments(option.arguments.value(), arguments, first_argument_read) :
        arguments;
}

/**
 * @brief Checks that a value of a configuration option can be converted for a printer: the value
 * as a whole, or the value after the printer name it may start with (the text of its first
 * argument up to the first colon). Only the CLI knows the printers and tells which it is.
 * @param may_name_printer The value may start with a printer name, otherwise only the value as a
 * whole is checked.
 * @throw CLI::Error of converting the value as a whole when neither can be converted.
 */
void check_config_option_value(
    const App::ConfigOptionValue& value,
    const ConfigOption& option,
    const bool may_name_printer
)
{
    const auto converts =
        [&value, &option](
            const std::vector<std::string>& arguments,
            const bool first_argument_read,
            std::exception_ptr* error
        )
    {
        for (const std::optional<ConfigOptionDefs::Def>* def : {&option.defs.fff, &option.defs.sla})
        {
            if (!def->has_value()) {
                continue;
            }
            try {
                convert_config_arguments(
                    value.option,
                    option,
                    def->value(),
                    split_config_option_value(option, arguments, first_argument_read),
                    first_argument_read
                );
                return true;
            } catch (const CLI::Error&) {
                if (error != nullptr && *error == nullptr) {
                    *error = std::current_exception();
                }
            }
        }
        return false;
    };

    std::exception_ptr error;
    if (converts(value.arguments, false, &error)) {
        return;
    }
    if (may_name_printer && !value.starts_with_list && !value.arguments.empty()) {
        const std::size_t separator = value.arguments.front().find(':');
        if (separator != std::string::npos) {
            std::vector<std::string> arguments = value.arguments;
            arguments.front()                  = arguments.front().substr(separator + 1);
            if (converts(arguments, true, nullptr)) {
                return;
            }
        }
    }
    if (error != nullptr) {
        std::rethrow_exception(error);
    }
}

/**
 * @return The command line loads the print data (App::CLI::load_print_data()), whose printers the
 * values of the configuration options may name. The other actions exit before, without printers.
 */
bool loads_print_data(const App::InitParams& params)
{
    const App::ActionParams& action = params.action;
    if (action.help_fff
        || action.help_sla
        || action.query_printer_models
        || action.query_print_tool_filament_profiles
        || action.has_subcommand_action())
    {
        return false;
    }
    // --cut exports when no action is given.
    return !action.runs_desktop_app()
        || (params.transform.cut_z.has_value() && !action.has_any_action());
}

/**
 * @brief Checks the values of the configuration options given on the command line @p params, see
 * check_config_option_value(). Checked after the command line is read, so that --help shows the
 * help whatever the values are. A value may start with a printer name only for an action loading
 * the print data. Otherwise the occurrences of an option make one value, as the command line read
 * them before: e.g. a number given twice is an error.
 * @throw CLI::Error for the first value that cannot be converted.
 */
void check_config_option_values(const App::InitParams& params, const ConfigOptionsByName& options)
{
    if (loads_print_data(params)) {
        for (const App::ConfigOptionValue& value : params.config_options) {
            const auto option = options.find(value.option);
            if (option != options.end()) {
                check_config_option_value(value, *option->second, true);
            }
        }
        return;
    }

    // The arguments of every occurrence of an option, split, in the order the options are given.
    std::vector<App::ConfigOptionValue> values;
    for (const App::ConfigOptionValue& value : params.config_options) {
        const auto option = options.find(value.option);
        if (option == options.end()) {
            continue;
        }
        auto joined = std::ranges::find(values, value.option, &App::ConfigOptionValue::option);
        if (joined == values.end()) {
            joined = values.insert(values.end(), value);
            joined->arguments.clear();
        }
        const std::vector<std::string> split =
            split_config_option_value(*option->second, value.arguments, false);
        joined->arguments.insert(joined->arguments.end(), split.begin(), split.end());
    }
    for (const App::ConfigOptionValue& value : values) {
        check_config_option_value(value, *options.at(value.option), false);
    }
}

/**
 * @brief Tells whether the next occurrence of the option @p option_name on the command line of
 * @p params starts with "[", a list in brackets, before the command line splits it into its items.
 * @param next_argument The index of the command line argument to look from, moved after the
 * occurrence.
 */
bool starts_with_list(
    const App::InitParams& params,
    const std::string& option_name,
    std::size_t& next_argument
)
{
    const std::string option_with_value = option_name + "=";
    for (std::size_t index = std::max<std::size_t>(next_argument, 1);
         index < static_cast<std::size_t>(params.argc);
         ++index)
    {
        const std::string_view argument{params.argv[index]};
        if (argument == "--") {
            break;
        }
        std::string_view value;
        if (argument == option_name) {
            if (index + 1 < static_cast<std::size_t>(params.argc)) {
                value = params.argv[index + 1];
            }
        } else if (argument.starts_with(option_with_value)) {
            value = argument.substr(option_with_value.size());
        } else {
            continue;
        }
        next_argument = index + 1;
        return value.starts_with('[');
    }
    return false;
}

/**
 * @brief Adds the configuration option @p option_name taking its arguments as an option read as
 * @p option_arguments does, keeping the arguments of every occurrence (see App::ConfigOptionValue).
 *
 * The arguments are read without the delimiter: the printer name a value may start with is
 * removed before the value is split, see split_config_arguments().
 */
CLI::Option* add_config_option(
    CLI::App& app,
    App::InitParams& params,
    const std::string& option_name,
    const std::string& description,
    const ConfigOptionArguments& option_arguments,
    const std::shared_ptr<const App::ConfigOptionValue>& prototype
)
{
    const auto added_option  = std::make_shared<const CLI::Option*>(nullptr);
    const auto next_argument = std::make_shared<std::size_t>(0);
    CLI::Option* option      = app.add_option(
        option_name,
        [&params, added_option, next_argument, prototype, option_name, option_arguments](
            const CLI::results_t&
        )
        {
            App::ConfigOptionValue value = *prototype;
            value.arguments              = (*added_option)->results();
            value.starts_with_list       = starts_with_list(params, option_name, *next_argument);
            // The empty argument completing a partial item is added again when the value is
            // split.
            if (option_arguments.completes_items()
                && value.arguments.size() > 1
                && value.arguments.back().empty()
                && (value.arguments.size() - 1) % option_arguments.type_size_max != 0)
            {
                value.arguments.pop_back();
            }
            params.config_options.push_back(std::move(value));
            return true;
        },
        description,
        false
    );
    option_arguments.set_up(*option, '\0');
    // The callback gets the arguments of every occurrence on its own.
    option->trigger_on_parse();
    *added_option = option;
    return option;
}

/**
 * @brief The arguments of the command line as CLI11 reads them, and the errors of the values of
 * the flags found while reading them.
 *
 * CLI11 reads "--<flag>=" and "--<flag>={}" as the flag without a value and gives a flag the value
 * it is given; only the argument tells them apart. CLI11 reads the arguments in reverse order
 * from the back of remaining, which it parses in place, and removes each argument before it runs
 * the callback of a flag: the argument read last is the flag as given.
 */
struct CommandLine
{
    /** The arguments without the program name, in their order. */
    std::vector<std::string> arguments;
    /** The arguments not read yet, in reverse order, see App::Launcher::read_cli(). */
    std::vector<std::string> remaining;
    /** The errors of the values of the flags, reported once the command line is read. */
    std::vector<CLI::ValidationError> flag_errors;

    /**
     * @return The value given to the long option @p option_name (e.g. "--gcode-comments") by the
     * argument read last, as "--gcode-comments=<value>" or, as CLI11 reads Windows style options
     * on Windows, "/gcode-comments:<value>". Nothing when that argument gives no value.
     */
    std::optional<std::string> last_value(const std::string& option_name) const
    {
        if (remaining.size() >= arguments.size()) {
            return std::nullopt;
        }
        const std::string& argument = arguments[arguments.size() - remaining.size() - 1];
        for (const std::string& start : {option_name + "=", "/" + option_name.substr(2) + ":"}) {
            if (argument.starts_with(start)) {
                return argument.substr(start.size());
            }
        }
        return std::nullopt;
    }
};

/**
 * @brief Adds the flag @p option_name of a boolean configuration option and its negation
 * @p negation_name, keeping the value of every occurrence (see App::ConfigOptionValue).
 *
 * The flag takes "true" without a value, else the value as given, which may start with a printer
 * name. The negation is a flag of its own, so that it is known which of them is given: it gives
 * "false" and takes no value. An empty value or "{}" of the flag and any value of the negation
 * are errors in @p command_line. The help shows the negation beside the flag.
 */
CLI::Option* add_config_flag(
    CLI::App& app,
    App::InitParams& params,
    const std::shared_ptr<CommandLine>& command_line,
    const std::string& option_name,
    const std::string& negation_name,
    const std::string& description,
    const std::shared_ptr<const App::ConfigOptionValue>& prototype
)
{
    const auto added_option = std::make_shared<const CLI::Option*>(nullptr);
    CLI::Option* option     = app.add_flag_function(
        option_name,
        [&params, command_line, option_name, added_option, prototype](std::int64_t)
        {
            const std::optional<std::string> given = command_line->last_value(option_name);
            if (given.has_value() && (given->empty() || *given == "{}")) {
                command_line->flag_errors.emplace_back(
                    option_name,
                    "Expected true, false, 1 or 0, got '" + *given + "'"
                );
            }
            App::ConfigOptionValue value = *prototype;
            value.arguments              = (*added_option)->results();
            params.config_options.push_back(std::move(value));
        },
        description
    );
    // The callback gets the arguments of every occurrence on its own.
    option->trigger_on_parse();
    *added_option = option;

    CLI::Option* negation = app.add_flag_function(
        negation_name,
        [&params, command_line, negation_name, prototype](std::int64_t)
        {
            const std::optional<std::string> given = command_line->last_value(negation_name);
            if (given.has_value()) {
                command_line->flag_errors
                    .emplace_back(negation_name, "The option takes no value, got '" + *given + "'");
            }
            App::ConfigOptionValue value = *prototype;
            value.arguments              = {"false"};
            params.config_options.push_back(std::move(value));
        },
        description
    );
    // The callback gets every occurrence on its own.
    negation->trigger_on_parse()->group("");
    if (const auto formatter = std::dynamic_pointer_cast<CustomFormatter>(app.get_formatter())) {
        formatter->add_negation(option, negation_name);
    }
    return option;
}

void add_config_item_override(
    CLI::App& app,
    App::InitParams& params,
    const std::shared_ptr<CommandLine>& command_line,
    ConfigOptionsByName& config_options,
    const ConfigBox& config_box,
    const ConfigItem& config_item
)
{
    const ConfigItemDef& config_item_def = config_item.def();
    const std::string& config_item_key   = config_item_def.name;
    const std::string option_name        = [&config_item_key]() -> std::string
    {
        std::string name = config_item_key;
        std::replace(name.begin(), name.end(), '_', '-');
        return name;
    }();
    const std::string option_name_with_prefix = "--" + option_name;
    const std::string option_description      = [&config_item_def]() -> std::string
    {
        const ConfigValue option_default_value = config_item_def.init_fn();

        std::string option_default_value_str;
        option_default_value.visit(
            [&option_default_value_str](const auto& value)
            {
                using ValueType = std::remove_cvref_t<decltype(value)>;

                if constexpr (std::is_same_v<ValueType, EnumWrapper>) {
                    option_default_value_str = value.get_string();
                } else if constexpr (std::is_same_v<ValueType, std::string>) {
                    option_default_value_str = value;
                } else if constexpr (std::is_same_v<ValueType, int>
                                     || std::is_same_v<ValueType, double>)
                {
                    option_default_value_str = std::to_string(value);
                } else if constexpr (std::is_same_v<ValueType, bool>) {
                    option_default_value_str = value ? "true" : "false";
                }
            }
        );

        return config_item_def.tooltip + " (default: " + option_default_value_str + ")";
    }();

    const ConfigOptionDefs::Def def{&config_item_def, config_box.location};
    const bool fff_option = std::holds_alternative<FDMConfigLocation>(config_box.location);
    if (app.get_option_no_throw(option_name_with_prefix) != nullptr) {
        // This option was already defined (for the example same option name is used for FDM and SLA).
        const auto found = config_options.find(option_name_with_prefix);
        if (found != config_options.end()) {
            std::optional<ConfigOptionDefs::Def>& technology_def =
                fff_option ? found->second->defs.fff : found->second->defs.sla;
            if (!technology_def.has_value()) {
                technology_def = def;
            }
        }
        return;
    };

    const auto config_option = std::make_shared<ConfigOption>();
    (fff_option ? config_option->defs.fff : config_option->defs.sla) = def;
    config_options.emplace(option_name_with_prefix, config_option);

    const auto prototype = std::make_shared<App::ConfigOptionValue>();
    prototype->option    = option_name_with_prefix;
    prototype->key       = config_item_key;
    // Output file names are job-wide, one format names the outputs of every printer.
    prototype->job_wide = config_item_key == "output_filename_format";
    prototype->split    = std::make_shared<const App::ConfigOptionSplit>(
        [config_option](const std::vector<std::string>& arguments, const bool first_argument_read)
        { return split_config_option_value(*config_option, arguments, first_argument_read); }
    );
    prototype->convert = std::make_shared<const App::ConfigOptionConversion>(
        [option_name_with_prefix, config_option](
            const PrinterTechnology technology,
            const std::vector<std::string>& arguments,
            const bool named_printer
        ) -> tl::expected<std::optional<ConfigItem>, std::string>
        {
            const std::optional<ConfigOptionDefs::Def>& technology_def =
                technology == PrinterTechnology::FFF ?
                config_option->defs.fff :
                config_option->defs.sla;
            if (!technology_def.has_value()) {
                return std::nullopt;
            }
            try {
                return convert_config_arguments(
                    option_name_with_prefix,
                    *config_option,
                    technology_def.value(),
                    arguments,
                    named_printer
                );
            } catch (const CLI::Error& error) {
                return tl::make_unexpected(std::string{error.what()});
            }
        }
    );

    if (config_item_def.gui_type == ConfigItemDef::GUIType::post_processors) {
        // One entry per occurrence: a JSON entry has commas, it is not split (D21).
        config_option->arguments = ConfigOptionArguments::of<std::vector<std::string>>('\0');
        config_option->check     = check_post_processor_entries;
        prototype->joins_values  = true;
        add_config_option(
            app,
            params,
            option_name_with_prefix,
            post_processor_list_description(config_item_def),
            config_option->arguments.value(),
            prototype
        )
            ->option_text("ENTRY")
            // One entry per occurrence, the following arguments are input files.
            ->expected(1)
            ->allow_extra_args(false);
        return;
    }

    config_item.visit(
        [&app,
         &params,
         &command_line,
         &option_name_with_prefix,
         &option_name,
         &option_description,
         &prototype,
         &config_option](auto&& item_value)
        {
            using ValueType = std::remove_cvref_t<decltype(item_value)>;
            // Adds the option taking its arguments as an option of the type ArgType does.
            const auto add = [&]<typename ArgType>(const char delimiter)
            {
                config_option->arguments = ConfigOptionArguments::of<ArgType>(delimiter);
                return add_config_option(
                    app,
                    params,
                    option_name_with_prefix,
                    option_description,
                    config_option->arguments.value(),
                    prototype
                );
            };
            if constexpr (std::is_same_v<ValueType, EnumWrapper>) {
                add.template operator()<std::string>('\0')->option_text("ABCD");
            } else if constexpr (std::is_same_v<ValueType, Domain::EnumVectorWrapper>) {
                prototype->joins_values = true;
                add.template operator()<std::vector<std::string>>(',')->option_text("ABCD");
            } else if constexpr (std::is_same_v<ValueType, Domain::Percentage>
                                 || std::is_same_v<ValueType, Domain::FloatOrPercentage>)
            {
                add.template operator()<std::string>('\0')->type_name("N");
            } else if constexpr (std::is_same_v<ValueType, bool>) {
                prototype->joins_values = true;
                add_config_flag(
                    app,
                    params,
                    command_line,
                    option_name_with_prefix,
                    "--no-" + option_name,
                    option_description,
                    prototype
                );
            } else {
                prototype->joins_values = IsVector<ValueType>::value;
                if constexpr (std::is_same_v<ValueType, std::string>) {
                    add.template operator()<ValueType>('\0')->option_text("ABCD");
                } else if constexpr (std::is_same_v<ValueType, std::vector<std::string>>) {
                    add.template operator()<ValueType>(',')->option_text("ABCD");
                } else if constexpr (std::is_same_v<ValueType, Vec2d>
                                     || std::is_same_v<ValueType, std::vector<Vec2d>>)
                {
                    add.template operator()<ValueType>(',')->type_name("X,Y");
                } else {
                    add.template operator()<ValueType>(',');
                }
            }
        }
    );
}

void add_config_boxes_overrides(
    CLI::App& app,
    App::InitParams& params,
    const std::shared_ptr<CommandLine>& command_line,
    ConfigOptionsByName& config_options,
    const ConstConfigBoxRefs& config_boxes
)
{
    for (const ConfigBox& config_box : config_boxes) {
        for (const ConfigItem& config_item : config_box.items.all_items()) {
            // The lists of post-processors are command line options of their own (D21).
            if (const ConfigItemDef& config_item_def = config_item.def();
                config_item_def.gui_type != ConfigItemDef::GUIType::post_processors
                && (config_item_def.cli == ConfigItemDef::nocli
                    || config_item_def.category == ConfigItemDef::Category::Hidden))
            {
                continue;
            }

            add_config_item_override(
                app,
                params,
                command_line,
                config_options,
                config_box,
                config_item
            );
        }
    }
}

void add_fdm_config_boxes_overrides(
    CLI::App& app,
    App::InitParams& params,
    const std::shared_ptr<CommandLine>& command_line,
    ConfigOptionsByName& config_options
)
{
    app.option_defaults()->group("FDM configuration");

    const ConfigPackFDM fdm_config_pack;
    const ConstConfigBoxRefs config_boxes = {
        fdm_config_pack.print,
        fdm_config_pack.printer,
        fdm_config_pack.tool.front(),
        fdm_config_pack.filament.front(),
        fdm_config_pack.project
    };

    add_config_boxes_overrides(app, params, command_line, config_options, config_boxes);
}

void add_sla_config_boxes_overrides(
    CLI::App& app,
    App::InitParams& params,
    const std::shared_ptr<CommandLine>& command_line,
    ConfigOptionsByName& config_options
)
{
    app.option_defaults()->group("SLA configuration");

    const ConfigPackSLA sla_config_pack;
    const ConstConfigBoxRefs config_boxes = {
        sla_config_pack.sla_print_settings,
        sla_config_pack.sla_printer_settings,
        sla_config_pack.sla_material_settings,
        sla_config_pack.sla_project_settings
    };

    add_config_boxes_overrides(app, params, command_line, config_options, config_boxes);
}

template <typename ActionParamsType>
auto make_string_opt_parser(
    App::InitParams& params,
    const std::function<std::string&(ActionParamsType&)>& field_getter
)
{
    return [field_getter,&params](const std::vector<std::string>& opts) -> bool
    {
        if (opts.size() != 1) {
            return false;
        }
        auto& action_params = std::get<ActionParamsType>(params.action.subcommand_action);
        auto& field = field_getter(action_params);
        field = opts.at(0);
        return true;
    };
}

void add_plugin_subcommand(CLI::App& app, App::InitParams& params)
{
    using namespace Slic3r::App;
    auto* plugin_app = app.add_subcommand("plugin", "Plugin tools");
    // reset app options, which are otherwise inherited from parent app
    plugin_app->option_defaults()->group("OPTIONS");

    // Command: plugin init
    {
        auto* plugin_init_app = plugin_app->add_subcommand("init", "Bootstrap plugin bundle");
        plugin_init_app->preparse_callback([&params](size_t)
        {
            params.action.subcommand_action = PluginInitActionParams{};
        });
        plugin_init_app->add_flag_callback(
            "-f,--force",
            [&params]
            {
                auto& action_params =
                    std::get<PluginInitActionParams>(params.action.subcommand_action);
                action_params.force = true;
            },
            "Remove old artifacts if encountered, or suppress warnings being treated as errors"
        );
        std::vector<std::string>
            plugin_types{App::PLUGIN_INIT_TYPES.begin(), App::PLUGIN_INIT_TYPES.end()};
        plugin_init_app
            ->add_option(
                "-t,--type",
                make_string_opt_parser<PluginInitActionParams>(
                    params,
                    [](auto& action_params) -> auto& { return action_params.type; }
                ),
                "The type of the plugins of the bundle: project.plugin (a command of the menu), "
                "or gcode.post_processor (a G-code post-processor)"
            )
            ->default_str("project.plugin")
            ->check(CLI::IsMember(plugin_types));
        plugin_init_app->add_option(
            "-d",
            make_string_opt_parser<PluginInitActionParams>(
                params,
                [](auto& action_params) -> auto& { return action_params.dest_path; }
            ),
            "Path to the directory where plugin directory will be created and populated"
        )->default_str(".");
        plugin_init_app->add_option(
            "bundle_id",
            make_string_opt_parser<PluginInitActionParams>(
                params,
                [](auto& action_params) -> auto&
                {
                    if (!action_params.id.has_value()) {
                        action_params.id = "";
                    }
                    return action_params.id.value();
                }
            ),
            "An ID of newly created plugin bundle"
        );
    }

    // Command: plugin post-process (spec E06, 12)
    {
        auto* post_process_app = plugin_app->add_subcommand(
            "post-process",
            "Run one G-code post-processor on an existing G-code file, for debugging. A degraded "
            "mode: the line contexts are derived from the tags of the G-code, the statistics "
            "from a new analysis, the configuration from the configuration block of the file, "
            "and a binary G-code is converted to ASCII first. The output is ASCII G-code."
        );
        post_process_app->preparse_callback(
            [&params](size_t) { params.action.subcommand_action = PluginPostProcessActionParams{}; }
        );
        post_process_app
            ->add_option(
                "--plugin",
                make_string_opt_parser<PluginPostProcessActionParams>(
                    params,
                    [](auto& action_params) -> auto& { return action_params.plugin; }
                ),
                "The full id of the post-processor: <bundle id>.<plugin id>"
            )
            ->type_name("ID")
            ->required();
        post_process_app
            ->add_option_function<std::string>(
                "--param",
                [&params](const std::string& value)
                {
                    const std::size_t separator = value.find('=');
                    if (separator == 0 || separator == std::string::npos) {
                        throw CLI::ValidationError(
                            "--param",
                            "Expected <name>=<value>, got '" + value + "'"
                        );
                    }
                    std::get<PluginPostProcessActionParams>(params.action.subcommand_action)
                        .params
                        .emplace_back(value.substr(0, separator), value.substr(separator + 1));
                },
                "A parameter of the post-processor, converted to the type the post-processor "
                "declares; repeat the option for several parameters. The other parameters have "
                "their defaults."
            )
            ->type_name("NAME=VALUE")
            // One parameter per occurrence.
            ->trigger_on_parse()
            ->multi_option_policy(CLI::MultiOptionPolicy::TakeAll)
            ->expected(1)
            ->allow_extra_args(false);
        add_plugin_dir_option(*post_process_app, params.misc);
        add_post_process_limit_options(*post_process_app, params.misc, false);
        post_process_app
            ->add_option(
                "-o,--output",
                make_string_opt_parser<PluginPostProcessActionParams>(
                    params,
                    [](auto& action_params) -> auto& { return action_params.output_path; }
                ),
                "The output G-code file (ASCII)"
            )
            ->type_name("FILE")
            ->required();
        post_process_app
            ->add_option(
                "input",
                make_string_opt_parser<PluginPostProcessActionParams>(
                    params,
                    [](auto& action_params) -> auto& { return action_params.input_path; }
                ),
                "The input G-code file (.gcode or .bgcode)"
            )
            ->check(CLI::ExistingFile)
            ->required();
    }

    // Command: plugin keygen
    {
        auto* plugin_keygen_app =
            plugin_app->add_subcommand("keygen", "Generate new public and private key pair");
        plugin_keygen_app->preparse_callback([&params](size_t)
        {
            params.action.subcommand_action = PluginKeygenActionParams{};
        });
        plugin_keygen_app->add_option(
            "-k,--keysize",
            [&](const auto& opts) -> bool
            {
                if (opts.size() != 1) {
                    return false;
                }
                size_t processed_chars = 0;

                auto& action_params =
                    std::get<PluginKeygenActionParams>(params.action.subcommand_action);
                try {
                    action_params.key_size = std::stoi(opts.at(0), &processed_chars);
                } catch (const std::logic_error&) {
                    // std::invalid_argument or std::out_of_range
                    return false;
                }
                if (processed_chars == 0 || processed_chars != opts.at(0).size()) {
                    return false;
                }

                if (action_params.key_size < 1024
                    || (action_params.key_size & (action_params.key_size - 1)) != 0
                    || action_params.key_size > 8192)
                {
                    return false;
                }

                return true;
            },
            "Set key size, must be power-of-two and in range [1024, 8192]"
        )->default_str("2048");
        plugin_keygen_app->add_option(
            "-p,--public",
            make_string_opt_parser<PluginKeygenActionParams>(
                params,
                [](auto& action_params) -> auto&
                { return action_params.pub_key_file; }
            ),
            "Path to generated private key including file name"
        )->required();
        plugin_keygen_app
            ->add_option(
                "-P,--private",
                make_string_opt_parser<PluginKeygenActionParams>(
                    params,
                    [](auto& action_params) -> auto& { return action_params.priv_key_file; }
                ),
                "Path to generated public key including file name"
            )
            ->required();
    }

    // Command: plugin sign
    {
        auto* plugin_sign_app = plugin_app->add_subcommand("sign", "Sign existing plugin bundle");
        plugin_sign_app->preparse_callback([&params](size_t)
        {
            params.action.subcommand_action = PluginSignActionParams{};
        });
        plugin_sign_app->add_flag_callback(
            "-f,--force",
            [&params]
            {
                auto& action_params =
                    std::get<PluginSignActionParams>(params.action.subcommand_action);
                action_params.force = true;
            },
            "Remove old artifacts if encountered, or suppress warnings being treated as errors"
        );
        plugin_sign_app->add_option(
            "-P,--private",
            make_string_opt_parser<PluginSignActionParams>(
                params,
                [](auto& action_params) -> auto& { return action_params.private_key_path; }
            ),
            "Path to private key to sign the plugin bundle with"
        )->required();
        plugin_sign_app->add_option(
            "bundle_path",
            make_string_opt_parser<PluginSignActionParams>(
                params,
                [](auto& action_params) -> auto& { return action_params.bundle_path; }
            ),
            "Path to the bundle"
        )->required();
    }

}

} // namespace

namespace Slic3r::App::Launcher {

InitParams read_cli(::CLI::App& app, const std::string& app_version, const int argc, char** argv)
{
    InitParams init_params{argc, argv};

    std::shared_ptr<CustomFormatter> custom_formatter = std::make_shared<CustomFormatter>();
    app.formatter(custom_formatter);

    app.set_version_flag(
        "-v,--version",
        app_version,
        "Display PrusaSlicer version information and exit."
    );
    app.set_help_flag("--help,-h", "Show this help message and exit.");

    ::add_input_options(app, init_params);
    ::add_action_options(app, init_params);
    ::add_transform_options(app, init_params);
    ::add_misc_options(app, init_params);
    ConfigOptionsByName config_options;
    const auto command_line = std::make_shared<CommandLine>();
    ::add_fdm_config_boxes_overrides(app, init_params, command_line, config_options);
    ::add_sla_config_boxes_overrides(app, init_params, command_line, config_options);
    ::add_plugin_subcommand(app, init_params);

    app.footer(
        "\nPrint options are processed in the following order:\n"
        "\t1) Config keys from the command line, for example --fill-pattern=stars\n"
        "\t           (highest priority, overwrites everything below)\n"
        "\t2) Config files loaded with --load\n"
        "\t3) Config values loaded from 3mf files\n\n"
        "Run --help-fff / --help-sla to see the full listing of print options.\n\n"
        + std::string{printer_name_note}
    );

    try {
        // As CLI::App::parse(argc, argv), but parsing the arguments of command_line in place.
        if (app.get_name().empty() && argc > 0) {
            app.name(argv[0]);
        }
        for (int index = 1; index < argc; ++index) {
            command_line->arguments.emplace_back(argv[index]);
        }
        command_line->remaining
            .assign(command_line->arguments.rbegin(), command_line->arguments.rend());
        // CLI11 parses the vector it is given in place, it takes it by reference down to
        // App::_parse_arg(). A copy would leave remaining as it was: the values of the flags
        // would not be found, and the launcher tests of a flag followed by arguments fail.
        app.parse(std::move(command_line->remaining));
        // Checked once the command line is read, --help shows the help whatever the values are.
        if (!command_line->flag_errors.empty()) {
            throw command_line->flag_errors.front();
        }
        ::check_config_option_values(init_params, config_options);
    } catch (const CLI::ParseError& e) {
        init_params.exit_code = app.exit(e, std::cerr, std::cerr);
        // The values of a refused command line are not used.
        init_params.config_options.clear();
        return init_params;
    }

#ifdef __linux__
    if (init_params.misc.webdev.has_value()) {
        std::cerr << "Error: --webdev is not supported on this system (Linux)." << std::endl;
        init_params.exit_code = 1;
        return init_params;
    }
#endif

    if (init_params.action.help_fff || init_params.action.help_sla) {
        custom_formatter->set_show_full_fdm_help(init_params.action.help_fff);
        custom_formatter->set_show_full_sla_help(init_params.action.help_sla);
        std::cerr << app.help() << std::endl;
        init_params.exit_code = 0;
    }

    if (init_params.transform.cut_z.has_value() && !init_params.action.has_any_action()) {
        // Cutting transformations are setting an "export" action.
        init_params.action.export_stl = true;
    }

    return init_params;
}

} // namespace Slic3r::App::Launcher
