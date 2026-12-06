#pragma once

#include "Slic3r/Domain/BedInstance.hpp"

#include <cstddef>
#include <functional>
#include <string_view>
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
 * @brief Tells whether @p output_filename_format uses BED_NUMBER_PLACEHOLDER in a placeholder
 * block ([...] or {...}).
 */
bool uses_bed_number(std::string_view output_filename_format);

/**
 * @brief Appends the bed number to the file name stem of @p path, e.g. "out.gcode" for bed 2 becomes
 * "out_bed2.gcode".
 */
boost::filesystem::path
with_bed_number_suffix(const boost::filesystem::path& path, std::size_t bed_number);

} // namespace Slic3r::Biz::ResultExport
