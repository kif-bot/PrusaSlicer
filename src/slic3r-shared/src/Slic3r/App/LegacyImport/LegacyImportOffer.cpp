#include "Slic3r/App/LegacyImport/LegacyImportOffer.hpp"

#include "Slic3r/App/Platform/CommandName.hpp"
#include "Slic3r/App/Platform/CommandRegistry.hpp"
#include "Slic3r/Domain/Preset/Bundle.hpp"

#include <algorithm>

namespace Slic3r::App::LegacyImport {

bool has_user_presets(const Domain::Preset::Bundle& bundle)
{
    return std::ranges::any_of(
        bundle.vendor_bundles,
        [](const auto& vendor)
        {
            return std::ranges::any_of(
                vendor.second.presets,
                [](const auto& kind)
                {
                    return std::ranges::any_of(
                        kind.second,
                        [](const Domain::Preset::RootPresetNode& node)
                        { return node.origin == Domain::Preset::PresetOrigin::User; }
                    );
                }
            );
        }
    );
}

bool should_offer_legacy_preset_import(
    const bool has_user_presets,
    const std::vector<boost::filesystem::path>& legacy_datadirs,
    const bool dismissed
)
{
    return !has_user_presets && !legacy_datadirs.empty() && !dismissed;
}

bool run_legacy_preset_import_command(const Platform::CommandRegistry& registry)
{
    if (!registry.has_command(Platform::CommandName::ImportLegacyPresets)) {
        return false;
    }
    const Platform::ICommand& command =
        registry.command(Platform::CommandName::ImportLegacyPresets);
    if (!command.enabled()) {
        return false;
    }
    command.execute();
    return true;
}

} // namespace Slic3r::App::LegacyImport
