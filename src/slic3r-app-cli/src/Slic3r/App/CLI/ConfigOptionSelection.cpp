#include "Slic3r/App/CLI/ConfigOptionSelection.hpp"

#include "Slic3r/App/CLI/ProfilePresetSelection.hpp"
#include "Slic3r/App/Init.hpp"
#include "Slic3r/Biz/ResultExport/BedExport.hpp"

#include <algorithm>
#include <map>
#include <ranges>
#include <utility>

#include <boost/algorithm/string/join.hpp>

namespace Slic3r::App {

namespace {

/**
 * @brief The options given for one printer, see assign_config_options().
 */
struct PrinterOptions
{
    PrinterConfigOptions printer;
    /** The arguments of every option given without a printer name, split, by the index of the
     * option in PrinterConfigOptions::options. */
    std::map<std::size_t, std::vector<std::string>> split_arguments;
};

/**
 * @brief Returns @p arguments joined by commas, see ConfigOptionValue::text().
 */
std::string join_arguments(const std::vector<std::string>& arguments)
{
    return boost::algorithm::join(arguments, ",");
}

} // namespace

tl::expected<AssignedConfigOptions, std::string> assign_config_options(
    const std::vector<ConfigOptionValue>& options,
    const std::vector<std::string>& printer_preset_names,
    const std::vector<std::size_t>& printers_holding_objects,
    const std::size_t selected_printer
)
{
    const std::vector<std::string> names = Biz::ResultExport::printer_names(printer_preset_names);
    // Without printers the values are for the selected printer.
    const std::vector<std::size_t> occupied_printers =
        names.empty() ? std::vector<std::size_t>{} : printers_holding_objects;
    std::vector<std::string> occupied_names;
    for (const std::size_t index : occupied_printers) {
        occupied_names.push_back(names.at(index));
    }

    // The printer of the values without a printer name: the only printer holding objects, or the
    // selected printer when no printer does. Nothing for an input without printers.
    std::optional<std::size_t> unnamed_printer;
    if (occupied_printers.size() == 1) {
        unnamed_printer = occupied_printers.front();
    } else if (occupied_printers.empty() && selected_printer < names.size()) {
        unnamed_printer = selected_printer;
    }

    AssignedConfigOptions result;
    std::map<std::optional<std::size_t>, PrinterOptions> printers;
    // The values of every option given for a printer, in the order the options are first given.
    std::vector<std::pair<std::string, std::vector<GivenPrinterValue>>> given_values;
    for (const ConfigOptionValue& option : options) {
        const std::string text = option.text();
        const auto error       = [&option, &text](const std::string& message)
        { return tl::make_unexpected(option.option + " \"" + text + "\": " + message); };

        // The printer name starts the value, its first argument. A list in brackets names none.
        const std::string first_argument =
            option.arguments.empty() ? std::string{} : option.arguments.front();
        tl::expected<PrinterProfileValue, std::string> read = option.starts_with_list ?
            PrinterProfileValue{.printer_index = std::nullopt, .profile = first_argument} :
            read_printer_prefix(printer_preset_names, first_argument);
        if (!read.has_value()) {
            return error(read.error());
        }
        const bool named_printer = read->printer_index.has_value();
        // The arguments without the printer name or the leading colon, split as the command line
        // splits the value.
        std::vector<std::string> arguments = option.arguments;
        const bool first_argument_read =
            !arguments.empty() && arguments.front().size() != read->profile.size();
        if (first_argument_read) {
            arguments.front() = read->profile;
        }
        const std::vector<std::string> split_arguments =
            option.split != nullptr ? (*option.split)(arguments, first_argument_read) : arguments;
        AssignedConfigOption assigned{
            .option        = &option,
            .arguments     = split_arguments,
            .named_printer = named_printer
        };

        if (option.job_wide) {
            if (named_printer) {
                return error(
                    "The option is used for every printer and takes no printer name. Start a "
                    "value with a colon to keep the text up to its first colon, e.g. "
                    + option.option
                    + " \":"
                    + text
                    + "\"."
                );
            }
            if (std::ranges::any_of(
                    result.job_wide,
                    [&option](const AssignedConfigOption& given)
                    { return given.option->option == option.option; }
                ))
            {
                return tl::make_unexpected(option.option + " is given more than once.");
            }
            result.job_wide.push_back(std::move(assigned));
            continue;
        }

        if (!named_printer && occupied_printers.size() > 1) {
            return error(
                "The project has objects on the beds of several printers ("
                + boost::algorithm::join(occupied_names, ", ")
                + "). Give the printer of every value as <printer name>:<value>, e.g. "
                + option.option
                + "=\""
                + occupied_names.front()
                + ":"
                + join_arguments(arguments)
                + "\"."
            );
        }

        const std::optional<std::size_t> printer_index =
            named_printer ? read->printer_index : unnamed_printer;
        auto option_values = std::ranges::find(
            given_values,
            option.option,
            &std::pair<std::string, std::vector<GivenPrinterValue>>::first
        );
        if (option_values == given_values.end()) {
            option_values = given_values.emplace(
                given_values.end(),
                option.option,
                std::vector<GivenPrinterValue>{}
            );
        }
        option_values->second.push_back(
            {.value = text, .printer_index = printer_index, .named_printer = named_printer}
        );

        PrinterOptions& printer       = printers[printer_index];
        printer.printer.printer_index = printer_index;
        if (printer_index.has_value()) {
            printer.printer.printer_name = names.at(printer_index.value());
        }

        std::vector<AssignedConfigOption>& printer_options = printer.printer.options;
        const auto given                                   = std::ranges::find_if(
            printer_options,
            [&option](const AssignedConfigOption& given)
            { return given.option->option == option.option; }
        );
        if (given == printer_options.end()) {
            if (!named_printer) {
                printer.split_arguments[printer_options.size()] = split_arguments;
            }
            printer_options.push_back(std::move(assigned));
            continue;
        }
        if (!option.joins_values || named_printer || given->named_printer) {
            return tl::make_unexpected(
                option.option
                + " is given more than once"
                + (printer.printer.printer_name.empty() ?
                       "" :
                       " for the printer " + printer.printer.printer_name)
                + "."
            );
        }
        // The values make one value, of the arguments of every value as the command line
        // joined them.
        std::vector<std::string>& joined =
            printer.split_arguments[static_cast<std::size_t>(given - printer_options.begin())];
        joined.insert(joined.end(), split_arguments.begin(), split_arguments.end());
        given->arguments = joined;
    }

    for (PrinterOptions& printer : printers | std::views::values) {
        result.printers.push_back(std::move(printer.printer));
    }
    for (const auto& [option, values] : given_values) {
        for (std::string& warning :
             unoccupied_printer_warnings(option, values, names, occupied_printers))
        {
            result.warnings.push_back(std::move(warning));
        }
    }
    return result;
}

} // namespace Slic3r::App
