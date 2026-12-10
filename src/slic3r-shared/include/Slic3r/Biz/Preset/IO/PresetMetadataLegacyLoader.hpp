#pragma once

#include <tl/expected.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/Preset/Bundle.hpp"
#include "Slic3r/Domain/Preset/SelectedPreset.hpp"
#include "Slic3r/Biz/Config/ConfigLegacy.hpp"
#include "Slic3r/Biz/Config/ConfigLoad.hpp"

namespace Slic3r::Biz::Preset::IO {
/**
 * @brief The printer with a multi-material unit a single extruder multi-material printer of
 * PrusaSlicer 2.x is loaded as, when its printer model has no multi-material unit in 2.x (#695).
 */
struct LegacyMmuVariant
{
    // What decided the multi-material unit.
    enum class Source
    {
        // A word of the parent preset of the printer preset (`inherits`).
        Inherits,
        // A word of the name of the printer preset.
        Name,
        // A word of the printer notes.
        Notes,
        // None of them names one: the newest of the printer model.
        Default,
    };

    // The name of the printer of PrusaSlicer 3.0.
    std::string printer_name;
    Source source{Source::Default};
    // The word that names it (MMU2S, MK3SMMU3), empty for Source::Default.
    std::string named;
    // The number of filaments of the 2.x printer.
    std::size_t filament_count{0};
    // The names of the printers of PrusaSlicer 3.0 with the other multi-material units of the
    // printer model that the printer could be switched to (the nozzle and the filaments fit).
    std::vector<std::string> other_printer_names;
};

/**
 * @brief The preset metadata of a PrusaSlicer 2.x configuration: the printer configuration of the
 * bundle matching its printer model, fitted to its extruders.
 *
 * @param mmu_variant Set when the printer is loaded with a multi-material unit of its printer
 * model (see LegacyMmuVariant), reset otherwise.
 */
tl::expected<Domain::Preset::SelectedPresetMetadata, std::string> load_legacy_preset_metadata(
    const LegacyPresetMetadata& legacy_preset,
    const Domain::ConfigPack& config,
    const Domain::Preset::Bundle& preset_bundle,
    std::optional<LegacyMmuVariant>* mmu_variant = nullptr
);

/**
 * @brief How a printer of PrusaSlicer 2.x is loaded with a multi-material unit, and why that one:
 * a translated sentence for the user.
 */
std::string describe_legacy_mmu_variant(
    const LegacyPresetMetadata& legacy_preset,
    const LegacyMmuVariant& variant
);

/**
 * @brief The preset and configuration of a PrusaSlicer 2.x configuration (of a project or a
 * configuration file) on the printer of the bundle that matches its printer model.
 *
 * The configuration is fitted to the tools and material slots of the matched printer.
 *
 * @param mmu_variant Set when the printer is loaded with a multi-material unit of its printer
 * model (see LegacyMmuVariant), reset otherwise.
 * @return The checked preset and configuration, or why there is none (no printer of the bundle
 * matches, or the configuration does not fit it).
 */
tl::expected<Biz::Config::PresetAndConfig, std::string> make_legacy_preset_and_config(
    const LegacyPresetMetadata& legacy_preset,
    Domain::ConfigPack config_pack,
    const Domain::Preset::Bundle& preset_bundle,
    std::optional<LegacyMmuVariant>* mmu_variant = nullptr
);
}

