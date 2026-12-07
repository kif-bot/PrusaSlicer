#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include <tl/expected.hpp>

namespace Slic3r::App {
struct ConfigOptionValue;

/**
 * @brief The value of a configuration option given for a printer, see assign_config_options().
 */
struct AssignedConfigOption
{
    /** The first occurrence of the option given for the printer, its option and conversion. */
    const ConfigOptionValue* option{nullptr};
    /** The arguments to convert, without the printer name, split (see ConfigOptionValue::split). */
    std::vector<std::string> arguments;
    /** The value named the printer. */
    bool named_printer{false};
};

/**
 * @brief The configuration options given on the command line for one printer.
 */
struct PrinterConfigOptions
{
    /** Index of the printer in the project, nothing when the input has no printers. */
    std::optional<std::size_t> printer_index;
    /** Name of the printer for messages, empty when the input has no printers. */
    std::string printer_name;
    /** The options in the order they are first given. */
    std::vector<AssignedConfigOption> options;
};

/**
 * @brief The configuration options given on the command line, assigned to the printers.
 */
struct AssignedConfigOptions
{
    /** The options of every printer given some. */
    std::vector<PrinterConfigOptions> printers;
    /** The job-wide options (--output-filename-format), given for every printer. */
    std::vector<AssignedConfigOption> job_wide;
    /** The warnings about values naming a printer holding no objects, see
     * unoccupied_printer_warnings(). */
    std::vector<std::string> warnings;
};

/**
 * @brief Assigns the values of the configuration options to the printers of a project as the
 * profile values are assigned (see assign_profile_presets()).
 *
 * A value "<printer name>:<value>" naming a printer (see read_printer_prefix()) is for that
 * printer, whether it holds objects or not. The printer name is read from the first argument of
 * the value, the arguments without it are then split as the command line splits a value; a list in
 * brackets names no printer (see ConfigOptionValue::starts_with_list). A value without a printer name is for the only
 * printer holding objects, or for the selected printer when no printer holds objects; it is an
 * error when the objects are on the beds of several printers. A value starting with a colon is
 * the value after the colon, without a printer name. An option may be given once per printer;
 * several values without a printer name of a list option or a flag make one value, as the command
 * line made them. A job-wide option takes no printer name. A value naming a printer that holds no
 * objects while the only printer holding objects gets no value of the option is assigned with a
 * warning (see unoccupied_printer_warnings()).
 * @param printer_preset_names The printer preset names the printers of the project are named by,
 * empty when the input has no printers: the values are then for the selected printer.
 * @param printers_holding_objects The indices of the printers holding objects.
 * @param selected_printer The index of the selected printer.
 * @return The options of every printer given some, or the error.
 */
tl::expected<AssignedConfigOptions, std::string> assign_config_options(
    const std::vector<ConfigOptionValue>& options,
    const std::vector<std::string>& printer_preset_names,
    const std::vector<std::size_t>& printers_holding_objects,
    std::size_t selected_printer
);

} // namespace Slic3r::App
