#pragma once

#include "Slic3r/Domain/ConfigValue.hpp"
#include "Slic3r/Domain/ObjectID.hpp"
#include "Slic3r/Domain/Preset/HwConfig.hpp"
#include "libslic3r/SlicingStatus.hpp"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace Slic3r::Biz::Slicing {

using ConfigValues = std::map<std::string, Domain::ConfigValue>;

/** @brief What the print uses of its configuration. */
struct ValidationContext
{
    /**
     * Whether the print can have a wipe tower. Without one, the settings of the wipe tower are
     * not checked: they cannot change the output, and 2.x profiles keep placeholder values for
     * them, such as a width of 0 that 2.x accepted.
     */
    bool wipe_tower{true};
    /**
     * The material slots the print uses, 0-based, every slot if empty. Of a value per material
     * slot (a tool or filament value) only the elements of these slots are checked: the value of
     * a tool that prints nothing cannot change the output.
     */
    std::vector<unsigned> used_slots;
    /** The 0-based tool of each material slot, a slot is its own tool if it is not here. */
    std::vector<std::size_t> slot_tools;
};

/**
 * @brief Checks FFF config values against the limits of their definitions.
 *
 * A value out of the <min, max> range of its definition is a ValueOutOfRange error. A value that
 * has to be greater than zero (bridge_flow_ratio, extrusion_multiplier, extruder_clearance_radius,
 * extruder_clearance_height) and is not is a ValueNotPositive error. A fill density of 100 % with a
 * fill pattern that is not one of the top fill patterns is a FillPatternNotSolid error, as in 2.x.
 *
 * The values are checked as they are set, in the units of their definitions: a percentage by its
 * number, every element of a vector, of a value per material slot the elements of the used slots.
 * When such a value differs between the tools, an override set it: the error names the tools of
 * the invalid elements.
 *
 * @param values The values to check, by their keys. Keys without a definition are skipped.
 * @param parent The values that @p values override, or nullptr. A value equal to its parent
 * value is not checked, its error belongs to the parent.
 * @param model_object_id The object the values belong to, none for the print values.
 * @param context What the print uses, the settings of unused features are not checked.
 * @param errors The errors are appended here.
 */
void validate_config_values(
    const ConfigValues& values,
    const ConfigValues* parent,
    const std::optional<Domain::ObjectID>& model_object_id,
    const ValidationContext& context,
    std::vector<Error>& errors
);

/**
 * @brief Checks the composite FFF print configuration before slicing, as 2.x did.
 *
 * Besides the checks of validate_config_values(), the filament diameter has to be at least 1 mm,
 * the nozzle diameter at least 0.005 mm, the first layer extrusion width at most ten times the
 * largest nozzle diameter, and firmware retraction needs a G-code flavor that supports it and no
 * wipe.
 *
 * @param print_values All values of the print configuration, by their keys, in the units of their
 * definitions.
 * @param hw_config The printer hardware, it gives the nozzle diameters.
 * @param context What the print uses, the settings of unused features are not checked.
 */
std::vector<Error> validate_print_config(
    const ConfigValues& print_values,
    const Domain::Preset::HwPrinterConfig& hw_config,
    const ValidationContext& context
);

} // namespace Slic3r::Biz::Slicing
