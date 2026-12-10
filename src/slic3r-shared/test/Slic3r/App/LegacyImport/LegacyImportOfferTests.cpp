#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "Slic3r/App/LegacyImport/LegacyImportOffer.hpp"
#include "Slic3r/App/Platform/CommandName.hpp"
#include "Slic3r/App/Platform/CommandRegistry.hpp"
#include "Slic3r/App/Platform/ICommand.hpp"
#include "Slic3r/Domain/Preset/Bundle.hpp"

#include <boost/filesystem/path.hpp>

#include <memory>
#include <string>
#include <vector>

// The offer of the welcome dialog to import the presets of PrusaSlicer 2.x: when it is shown, and
// that its button runs the command of the File > Import menu item.

namespace {

namespace fs = boost::filesystem;
using Slic3r::App::LegacyImport::has_user_presets;
using Slic3r::App::LegacyImport::run_legacy_preset_import_command;
using Slic3r::App::LegacyImport::should_offer_legacy_preset_import;
using Slic3r::App::Platform::CommandName;
using Slic3r::App::Platform::CommandRegistry;
using Slic3r::App::Platform::FuncCommand;
using Slic3r::App::Platform::FuncCommandExtraOpts;
using Slic3r::Domain::Preset::Bundle;
using Slic3r::Domain::Preset::PresetKind;
using Slic3r::Domain::Preset::PresetOrigin;
using Slic3r::Domain::Preset::RootPresetNode;

RootPresetNode preset(const std::string& id, const PresetKind kind, const PresetOrigin origin)
{
    RootPresetNode node;
    node.id     = id;
    node.kind   = kind;
    node.origin = origin;
    return node;
}

} // namespace

TEST_CASE("The import offer is shown only when every condition holds", "[LegacyImportOffer]")
{
    const std::vector<fs::path> found{fs::path{"config"} / "PrusaSlicer"};
    const std::vector<fs::path> none;

    CHECK(should_offer_legacy_preset_import(false, found, false));

    // Any one condition hides it.
    CHECK_FALSE(should_offer_legacy_preset_import(true, found, false));
    CHECK_FALSE(should_offer_legacy_preset_import(false, none, false));
    CHECK_FALSE(should_offer_legacy_preset_import(false, found, true));

    const bool user_presets = GENERATE(false, true);
    const bool dismissed    = GENERATE(false, true);
    CAPTURE(user_presets, dismissed);
    CHECK_FALSE(should_offer_legacy_preset_import(user_presets, none, dismissed));
    if (user_presets || dismissed) {
        CHECK_FALSE(should_offer_legacy_preset_import(user_presets, found, dismissed));
    }
}

TEST_CASE("The import offer is shown with more than one data directory", "[LegacyImportOffer]")
{
    const std::vector<fs::path> found{
        fs::path{"config"} / "PrusaSlicer",
        fs::path{"config"} / "PrusaSlicer-beta",
    };
    CHECK(should_offer_legacy_preset_import(false, found, false));
}

TEST_CASE("Only a user preset counts as a preset of the user", "[LegacyImportOffer]")
{
    Bundle bundle;
    SECTION("No presets")
    {
        CHECK_FALSE(has_user_presets(bundle));
    }
    SECTION("Only system presets")
    {
        auto& presets = bundle.vendor_bundles["PrusaResearch"].presets;
        presets[PresetKind::FdmPrinter].push_back(
            preset("MK4S", PresetKind::FdmPrinter, PresetOrigin::System)
        );
        presets[PresetKind::FdmMaterial].push_back(
            preset("Prusament PLA", PresetKind::FdmMaterial, PresetOrigin::System)
        );
        CHECK_FALSE(has_user_presets(bundle));
    }
    SECTION("Only runtime presets")
    {
        bundle.vendor_bundles["PrusaResearch"].presets[PresetKind::FdmPrint].push_back(
            preset("project", PresetKind::FdmPrint, PresetOrigin::Runtime)
        );
        CHECK_FALSE(has_user_presets(bundle));
    }
    SECTION("A user preset of any vendor and kind")
    {
        bundle.vendor_bundles["PrusaResearch"].presets[PresetKind::FdmPrinter].push_back(
            preset("MK4S", PresetKind::FdmPrinter, PresetOrigin::System)
        );
        bundle.vendor_bundles["Other"].presets[PresetKind::FdmMaterial].push_back(
            preset("My PLA", PresetKind::FdmMaterial, PresetOrigin::User)
        );
        CHECK(has_user_presets(bundle));
    }
}

TEST_CASE("The offer button runs the command of the menu item", "[LegacyImportOffer]")
{
    CommandRegistry registry;
    int imports  = 0;
    int others   = 0;
    bool enabled = true;
    registry.register_command(
        std::make_unique<FuncCommand>(
            CommandName::ImportLegacyPresets,
            [&imports]() { ++imports; },
            FuncCommandExtraOpts{.enabled = [&enabled]() { return enabled; }}
        )
    );
    registry.register_command(
        std::make_unique<FuncCommand>(CommandName::ImportConfigBundle, [&others]() { ++others; })
    );

    CHECK(run_legacy_preset_import_command(registry));
    CHECK(imports == 1);
    CHECK(others == 0);

    SECTION("Not while the command is disabled (an import is busy)")
    {
        enabled = false;
        CHECK_FALSE(run_legacy_preset_import_command(registry));
        CHECK(imports == 1);
    }
}

TEST_CASE("The offer button does nothing without the command", "[LegacyImportOffer]")
{
    CommandRegistry registry;
    CHECK_FALSE(run_legacy_preset_import_command(registry));
}
