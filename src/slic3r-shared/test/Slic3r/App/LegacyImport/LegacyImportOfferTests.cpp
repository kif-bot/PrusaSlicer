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
using Slic3r::App::LegacyImport::DeferredLegacyPresetImport;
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
    Bundle no_user_presets;
    no_user_presets.vendor_bundles["PrusaResearch"].presets[PresetKind::FdmPrinter].push_back(
        preset("MK4S", PresetKind::FdmPrinter, PresetOrigin::System)
    );
    Bundle user_presets{no_user_presets};
    user_presets.vendor_bundles["PrusaResearch"].presets[PresetKind::FdmMaterial].push_back(
        preset("My PLA", PresetKind::FdmMaterial, PresetOrigin::User)
    );

    int searches = 0;
    std::vector<fs::path> found{fs::path{"config"} / "PrusaSlicer"};
    const auto find = [&searches, &found]()
    {
        ++searches;
        return found;
    };

    SECTION("All conditions hold")
    {
        CHECK(should_offer_legacy_preset_import(&no_user_presets, false, find));
        CHECK(searches == 1);
    }
    SECTION("More than one data directory")
    {
        found.push_back(fs::path{"config"} / "PrusaSlicer-beta");
        CHECK(should_offer_legacy_preset_import(&no_user_presets, false, find));
    }
    SECTION("No data directory of PrusaSlicer 2.x")
    {
        found.clear();
        CHECK_FALSE(should_offer_legacy_preset_import(&no_user_presets, false, find));
        CHECK(searches == 1);
    }
    // In the other cases the folders are not searched at all (they would be searched at start-up).
    SECTION("The user has presets")
    {
        CHECK_FALSE(should_offer_legacy_preset_import(&user_presets, false, find));
        CHECK(searches == 0);
    }
    SECTION("Dismissed")
    {
        CHECK_FALSE(should_offer_legacy_preset_import(&no_user_presets, true, find));
        CHECK(searches == 0);
    }
    SECTION("No preset bundle is loaded")
    {
        CHECK_FALSE(should_offer_legacy_preset_import(nullptr, false, find));
        CHECK(searches == 0);
    }
}

TEST_CASE("The dismissed key is the persisted setting", "[LegacyImportOffer]")
{
    // A rename would lose the "Don't show again" of every user.
    CHECK(
        std::string{Slic3r::App::LegacyImport::OFFER_DISMISSED_KEY}
        == "legacy_preset_import_offer_dismissed"
    );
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

TEST_CASE("The import of the offer runs the command of the menu item", "[LegacyImportOffer]")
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

TEST_CASE("The import of the offer does nothing without the command", "[LegacyImportOffer]")
{
    CommandRegistry registry;
    CHECK_FALSE(run_legacy_preset_import_command(registry));
}

TEST_CASE(
    "The import asked for in the welcome dialog starts only after the dialog is finished",
    "[LegacyImportOffer]"
)
{
    using Outcome = DeferredLegacyPresetImport::Outcome;
    CommandRegistry registry;
    int imports  = 0;
    bool enabled = true;
    registry.register_command(
        std::make_unique<FuncCommand>(
            CommandName::ImportLegacyPresets,
            [&imports]() { ++imports; },
            FuncCommandExtraOpts{.enabled = [&enabled]() { return enabled; }}
        )
    );
    const auto start = [&registry]() { return run_legacy_preset_import_command(registry); };

    DeferredLegacyPresetImport deferred;
    SECTION("The button only records the request: no plan before the dialog is finished")
    {
        deferred.request();
        deferred.request();
        CHECK(deferred.requested());
        CHECK(imports == 0);

        // finalize(): once, after the dialog is closed.
        CHECK(deferred.run(start) == Outcome::Started);
        CHECK(imports == 1);
        CHECK_FALSE(deferred.requested());
        CHECK(deferred.run(start) == Outcome::NotRequested);
        CHECK(imports == 1);
    }
    SECTION("Not asked for: nothing starts")
    {
        CHECK(deferred.run(start) == Outcome::NotRequested);
        CHECK(imports == 0);
    }
    SECTION("Dismissed after the click: nothing starts")
    {
        deferred.request();
        deferred.cancel();
        CHECK(deferred.run(start) == Outcome::NotRequested);
        CHECK(imports == 0);
    }
    SECTION("Another import is busy: reported, not lost silently")
    {
        deferred.request();
        enabled = false;
        CHECK(deferred.run(start) == Outcome::NotStarted);
        CHECK(imports == 0);
    }
}
