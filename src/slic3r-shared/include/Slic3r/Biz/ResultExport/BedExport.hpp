#pragma once

#include "Slic3r/Domain/BedInstance.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <boost/filesystem/path.hpp>

namespace Slic3r::Domain {
class ConfigContainer;
class Project;
} // namespace Slic3r::Domain

namespace Slic3r::Biz::ResultExport {

/**
 * @brief Name of the output filename format placeholder holding the number of the exported bed.
 *
 * The number is 1-based and equal to Domain::BedInstance::index(), the number shown for the bed
 * in the user interface.
 */
inline constexpr std::string_view BED_NUMBER_PLACEHOLDER{"bed_number"};

/**
 * @brief Name of the output filename format placeholder holding the name of the printer of the
 * exported bed, as returned by printer_names().
 */
inline constexpr std::string_view PRINTER_NAME_PLACEHOLDER{"printer_name"};

/**
 * @brief Returns the beds of @p config_container holding at least one printable object instance,
 * ordered by their numbers.
 *
 * Instances partially outside of a bed count for that bed. Instances that are not printable (as
 * set in the user interface) are ignored, slicing ignores them too.
 */
std::vector<std::reference_wrapper<const Domain::BedInstance>>
occupied_beds(const Domain::ConfigContainer& config_container);

/**
 * @brief Returns the printable object instances partially outside of @p bed_instance. Slicing the
 * bed does not print them.
 */
Domain::ConstModelInstanceList instances_partially_outside(const Domain::BedInstance& bed_instance);

/**
 * @brief Returns the printable object instances of @p project that are neither completely nor
 * partially on any bed of any printer of the project, so slicing no bed prints them.
 */
Domain::ConstModelInstanceList instances_outside_of_beds(const Domain::Project& project);

/**
 * @brief Returns the names of the printers (config containers) of @p project used in output file
 * names, in the order of the printers in the project.
 *
 * The name of a printer is its printer preset name made safe for file names: characters that
 * are not allowed in file names on some platform (<>:"/\|?* and control characters) and commas
 * (which separate the beds given to --bed) are replaced by '_', spaces at the ends are removed,
 * an empty name becomes "printer". The names are unique, also when letter case is ignored: a
 * printer named like an earlier one gets its 1-based position in the project appended, e.g. the
 * second of two printers named "MK4" is "MK4_2". Names are compared by the simple case folding of
 * Unicode (see simple_case_fold()), so the second of "Étage" and "étage" is "étage_2". Such a name
 * that differs from an earlier one in the case of letters other than ASCII ones is made so that
 * it is the same as no other name, also no name compared by the case of ASCII letters only (as
 * the names were made before), and the printer preset name of no other printer.
 */
std::vector<std::string> printer_names(const Domain::Project& project);

/**
 * @brief Returns the printer preset names of the printers of @p project, in their order.
 */
std::vector<std::string> printer_preset_names(const Domain::Project& project);

/**
 * @brief Returns the names in output file names of the printers of the given printer preset
 * names, see printer_names(const Domain::Project&).
 */
std::vector<std::string> printer_names(const std::vector<std::string>& preset_names);

/**
 * @brief Returns the name of @p config_container in output file names, see printer_names().
 */
std::string
printer_name(const Domain::Project& project, const Domain::ConfigContainer& config_container);

/**
 * @brief Finds the printer of @p project named @p name: by its name in output file names (see
 * printer_names()), otherwise by its printer preset name.
 *
 * The name in output file names takes precedence, also over the printer preset name of another
 * printer, so it finds every printer: with the printers "Lab, XL" and "Lab_ XL" the name "Lab_ XL"
 * finds the first one, "Lab_ XL_2" the second one. A printer whose name in output file names
 * differs because of the simple case folding (see printer_names()) is also found by the name it
 * had when names were compared by the case of ASCII letters only, before its printer preset name.
 * A printer preset name is ambiguous when several printers have it and none has it as its name.
 * @return The index of the printer in the project, or the error when no printer has the name or
 * the name is ambiguous.
 */
std::variant<std::size_t, std::string>
find_printer(const Domain::Project& project, std::string_view name);

/**
 * @brief Finds the printer named @p name among the printers of the given printer preset names, in
 * the order of a project, see find_printer(const Domain::Project&, std::string_view). Used to find
 * a printer by the names its project had before its printer presets were changed.
 */
std::variant<std::size_t, std::string>
find_printer(const std::vector<std::string>& preset_names, std::string_view name);

/**
 * @brief Tells whether @p name is the name of a printer of @p project as find_printer() looks it
 * up: its name in output file names, its earlier name or its printer preset name. find_printer() may still find
 * such a name ambiguous.
 */
bool names_printer(const Domain::Project& project, std::string_view name);

/**
 * @brief Tells whether @p name names a printer of the given printer preset names, see
 * names_printer(const Domain::Project&, std::string_view).
 */
bool names_printer(const std::vector<std::string>& preset_names, std::string_view name);

/**
 * @brief Appends the printer name and the bed number, each when given, to the file name stem of
 * @p path, e.g. "out.gcode" for bed 1 of the printer "MK4" becomes "out_MK4_bed1.gcode".
 *
 * The suffix goes before the extension of @p path, also when the printer name contains a dot.
 */
boost::filesystem::path with_bed_suffix(
    const boost::filesystem::path& path,
    std::optional<std::string_view> printer_name,
    std::optional<std::size_t> bed_number
);

/**
 * @brief Appends the bed number to the file name stem of @p path, e.g. "out.gcode" for bed 2 becomes
 * "out_bed2.gcode".
 */
boost::filesystem::path
with_bed_number_suffix(const boost::filesystem::path& path, std::size_t bed_number);

} // namespace Slic3r::Biz::ResultExport
