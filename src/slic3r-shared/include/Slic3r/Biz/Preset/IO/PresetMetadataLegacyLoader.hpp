#pragma once

#include <tl/expected.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/Preset/Bundle.hpp"
#include "Slic3r/Domain/Preset/SelectedPreset.hpp"
#include "Slic3r/Biz/Config/ConfigLegacy.hpp"
#include "Slic3r/Biz/Config/ConfigLoad.hpp"

namespace Slic3r::Biz::Preset::IO {
/**
 * @brief Why a PrusaSlicer 2.x configuration is not loaded.
 */
struct LegacyPresetError
{
    enum class Kind
    {
        // PrusaSlicer 3.0 has no printer profile (vendor template) for its printer: a printer of
        // another vendor or a custom printer (#658).
        NoPrinterProfile,
        // Its printer has a printer profile, but the configuration does not fit it.
        Other,
    };

    Kind kind{Kind::Other};
    // A translated description for the user, without a way out (see legacy_printer_way_out()).
    std::string message;

    bool operator==(const LegacyPresetError&) const = default;
};

/**
 * @brief Where a PrusaSlicer 2.x configuration comes from, for the way out of a refusal.
 */
enum class LegacyConfigSource
{
    // A project (3MF), loaded by the application or the command line.
    Project,
    // A configuration file loaded by the command line (--load).
    CommandLineConfiguration,
};

/**
 * @brief What the user can do with a PrusaSlicer 2.x configuration refused with
 * LegacyPresetError::Kind::NoPrinterProfile: a translated sentence.
 */
std::string legacy_printer_way_out(LegacyConfigSource source);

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
tl::expected<Domain::Preset::SelectedPresetMetadata, LegacyPresetError> load_legacy_preset_metadata(
    const LegacyPresetMetadata& legacy_preset,
    const Domain::ConfigPack& config,
    const Domain::Preset::Bundle& preset_bundle,
    std::optional<LegacyMmuVariant>* mmu_variant = nullptr
);

/**
 * @brief Whether a custom G-code of PrusaSlicer 2.x issues M600 (a filament change by hand), as
 * the tool change G-code of a single extruder multi-material printer without a multi-material unit
 * does: such a printer is not loaded with a multi-material unit (#695).
 *
 * A line issues it when its command (the first word, after an optional line number N<n>) is M600,
 * in any case, followed by the end of the word: not M6000, M60 or M600.1. A comment (from `;` to
 * the end of the line, as GCodeReader reads it) issues nothing. The macro language ({...} and
 * [...], also over several lines: placeholders, conditions, blocks with their strings and `;`) is
 * not G-code: the G-code around it counts, its text does not (G-code it writes as text is not
 * seen).
 *
 * @param gcode The value as the 2.x configuration reader decodes it (real newlines).
 */
bool legacy_gcode_issues_m600(std::string_view gcode);

/**
 * @brief How a printer of PrusaSlicer 2.x is loaded with a multi-material unit, and why that one:
 * a translated sentence for the user.
 */
std::string describe_legacy_mmu_variant(
    const LegacyPresetMetadata& legacy_preset,
    const LegacyMmuVariant& variant
);

/**
 * @brief Fits the project settings of a PrusaSlicer 2.x configuration loaded with a multi-material
 * unit to its `slot_count` filament slots: the extruder colors and the purge volume matrix (kept for
 * the 2.x extruders, computed for the slots added). Call after the filaments are padded to the slots.
 */
void fit_legacy_project_to_slots(Domain::ConfigPackFDM& config, std::size_t slot_count);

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
tl::expected<Biz::Config::PresetAndConfig, LegacyPresetError> make_legacy_preset_and_config(
    const LegacyPresetMetadata& legacy_preset,
    Domain::ConfigPack config_pack,
    const Domain::Preset::Bundle& preset_bundle,
    std::optional<LegacyMmuVariant>* mmu_variant = nullptr
);
}

