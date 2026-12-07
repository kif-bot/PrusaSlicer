#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <tl/expected.hpp>

namespace Slic3r::Biz::Preset {
class PresetInteractor;
} // namespace Slic3r::Biz::Preset

namespace Slic3r::Domain {
class Project;
} // namespace Slic3r::Domain

namespace Slic3r::App {
struct InputParams;

struct ProfilePresetSelectionRequest
{
    std::string printer_profile_name;
    std::string print_profile_name;
    std::vector<std::string> material_profile_names;
    std::vector<std::string> tool_profile_names;
};

/**
 * @brief Resolves the profile names to bundle preset IDs and selects them through the
 * given PresetInteractor.
 *
 * @return The accumulated error message on failure, std::nullopt on success.
 */
std::optional<std::string> select_profile_presets_by_name(
    Biz::Preset::PresetInteractor& preset_interactor,
    const ProfilePresetSelectionRequest& request
);

/**
 * @brief A value of a profile option with the printer it is given for.
 */
struct PrinterProfileValue
{
    /** Index of the printer in the project, nothing when the value does not name a printer. */
    std::optional<std::size_t> printer_index;
    /** The value without the printer name. */
    std::string profile;
};

/**
 * @brief Reads the printer name a value of a profile option may start with,
 * "<printer name>:<profile>".
 *
 * The text before the first colon is a printer name when it names a printer of @p project as for
 * --bed (see Biz::ResultExport::find_printer(), spaces around the name are ignored). The profile
 * after it may contain colons. A printer whose printer preset name contains a colon is named by its
 * name in file names, which has none. A value whose text before the first colon names no printer
 * is a profile name as a whole, and a value starting with a colon is the profile name after it,
 * so that "::X" gives ":X".
 * @return The value, or the error when the printer name is ambiguous.
 */
tl::expected<PrinterProfileValue, std::string>
read_printer_prefix(const Domain::Project& project, std::string_view value);

/**
 * @brief Reads the printer name @p value may start with, see
 * read_printer_prefix(const Domain::Project&, std::string_view), among the printers of the given
 * printer preset names, in the order of a project. Without printers only a leading colon is read.
 */
tl::expected<PrinterProfileValue, std::string>
read_printer_prefix(const std::vector<std::string>& preset_names, std::string_view value);

/**
 * @brief A value of a profile or configuration option with the printer it is given for, see
 * unoccupied_printer_warnings().
 */
struct GivenPrinterValue
{
    /** The value as given, with the printer name. */
    std::string value;
    /** Index of the printer the value is for, nothing when the input has no printers. */
    std::optional<std::size_t> printer_index;
    /** The value named the printer. */
    bool named_printer{false};
};

/**
 * @brief Returns the warnings about the values of @p option naming a printer that holds no
 * objects while the only printer holding objects gets no value of the option.
 *
 * Whether the text before the first colon of a value names a printer depends on the printers of
 * the project: a value meant for the printer holding objects, e.g. --notes "MK4_2: prototype run",
 * names the printer MK4_2 of a project that has one. The warning recommends the leading colon,
 * which keeps the text as it is; it does not repeat the value as a command, which the shell or
 * the option (a flag takes its value after "=") could read differently. Nothing when not exactly
 * one printer holds objects.
 * @param values The values of @p option giving a value, in the order given: a list giving no
 * profiles (",,") gives its printer no value.
 * @param names The names of the printers in output file names, see
 * Biz::ResultExport::printer_names().
 * @param printers_holding_objects The indices of the printers holding objects.
 */
std::vector<std::string> unoccupied_printer_warnings(
    std::string_view option,
    const std::vector<GivenPrinterValue>& values,
    const std::vector<std::string>& names,
    const std::vector<std::size_t>& printers_holding_objects
);

/**
 * @brief Splits a list of profiles at commas, as the command line parser did: a value without a
 * comma is one profile, otherwise empty items are dropped.
 */
std::vector<std::string> split_profile_list(const std::string& value);

/**
 * @brief Returns the indices of the printers (config containers) of @p project holding objects on
 * their beds, see Biz::ResultExport::occupied_beds().
 */
std::vector<std::size_t> printers_holding_objects(const Domain::Project& project);

/**
 * @brief The profile presets given on the command line for one printer.
 */
struct PrinterProfilePresets
{
    /** Index of the printer in the project, nothing when the input has no printers. */
    std::optional<std::size_t> printer_index;
    /** Name of the printer for messages, empty when the input has no printers. */
    std::string printer_name;
    ProfilePresetSelectionRequest request;
};

/**
 * @brief Assigns the values of the profile options of @p input to the printers of @p project.
 *
 * A value naming a printer is for that printer, whether it holds objects or not. A value without
 * a printer name is for the only printer holding objects, or for the selected printer when no
 * printer holds objects; it is an error when the objects are on the beds of several printers.
 * --printer-profile and --print-profile may be given once per printer. Several values of
 * --material-profile (or --tool-print-profile) without a printer name are one list, a value
 * naming the printer may not be combined with another one.
 * @param project The project whose printers the values may name, nullptr when the input has no
 * printers (a model file or no input): the values are then used as they are.
 * @param printer_preset_names The printer preset names the printers of @p project are named by,
 * see Biz::ResultExport::printer_preset_names().
 * @param selected_printer The index of the selected printer of @p project.
 * @param warnings When given, gets the warnings about values naming a printer holding no objects,
 * see unoccupied_printer_warnings().
 * @return The presets of every printer given some, or the error.
 */
tl::expected<std::vector<PrinterProfilePresets>, std::string> assign_profile_presets(
    const InputParams& input,
    const Domain::Project* project,
    const std::vector<std::string>& printer_preset_names,
    std::size_t selected_printer,
    std::vector<std::string>* warnings = nullptr
);

} // namespace Slic3r::App
