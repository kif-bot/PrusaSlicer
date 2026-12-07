#pragma once

#include <tl/expected.hpp>

#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/Preset/Bundle.hpp"
#include "Slic3r/Domain/Preset/SelectedPreset.hpp"
#include "Slic3r/Biz/Config/ConfigLegacy.hpp"
#include "Slic3r/Biz/Config/ConfigLoad.hpp"

namespace Slic3r::Biz::Preset::IO {
tl::expected<Domain::Preset::SelectedPresetMetadata, std::string>
load_legacy_preset_metadata(const LegacyPresetMetadata& legacy_preset, const Domain::ConfigPack& config, const Domain::Preset::Bundle& preset_bundle);

/**
 * @brief The preset and configuration of a PrusaSlicer 2.x configuration (of a project or a
 * configuration file) on the printer of the bundle that matches its printer model.
 *
 * The configuration is fitted to the tools and material slots of the matched printer.
 *
 * @return The checked preset and configuration, or why there is none (no printer of the bundle
 * matches, or the configuration does not fit it).
 */
tl::expected<Biz::Config::PresetAndConfig, std::string> make_legacy_preset_and_config(
    const LegacyPresetMetadata& legacy_preset,
    Domain::ConfigPack config_pack,
    const Domain::Preset::Bundle& preset_bundle
);
}

