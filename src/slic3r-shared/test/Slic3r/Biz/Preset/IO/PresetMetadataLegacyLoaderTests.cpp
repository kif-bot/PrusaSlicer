#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"

#include <catch2/catch_test_macros.hpp>
#include "Slic3r/TestUtils/AppInstanceMessageHandlerScope.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/TestData.hpp"

#include "Slic3r/Biz/Preset/IO/BundleLoader.hpp"
#include "Slic3r/Biz/Preset/IO/BundlePaths.hpp"
#include "Slic3r/Biz/Preset/IO/PresetMetadataLegacyLoader.hpp"
#include "Slic3r/Domain/Percentage.hpp"
#include "Slic3r/Domain/Workbench.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Biz/Expr/Parser.hpp"

TEST_CASE("PresetMetadataLegacyLoader tests", "[preset][legacy]")
{
    using namespace Slic3r;
    using namespace Slic3r::Biz;
    using namespace Slic3r::Biz::Preset::IO;
    namespace fs = boost::filesystem;


    Domain::Workbench workbench;

    App::Platform::StdMainThreadDispatcher dispatcher;
    Tests::AppInstanceMessageHandlerScope app_instance_message_handler_scope{dispatcher};
    Tests::JobManagerScope job_manager_scope{dispatcher};
    App::Plater::ThumbnailImageGenerator thumbnail_image_generator;
    ProjectInteractor project_interactor{workbench, dispatcher, thumbnail_image_generator};
    Scene::SceneInteractor& scene_interactor{project_interactor.scene_interactor()};

    fs::path data_dir{Tests::get_datadir()};

    set_data_dir(Tests::get_datadir().string());

    project_interactor.preset_interactor().load_preset_bundle(
        BundlePaths::make_test_runtime(data_dir)
    );

    auto can_parse_exprs = [](const auto& exprs)
    {
        static Expr::Parser parser;
        try {
            for (const auto& expr : exprs) {
                parser.parse(expr);
            }
            return true;
        } catch (...) {
            return false;
        }
    };

    const Domain::Preset::Bundle& preset_bundle = project_interactor.workbench().preset_bundle();

    SECTION("FDM: XL will load successfully")
    {
        const Domain::ConfigPackFDM config;
        LegacyPresetMetadata legacy_preset = {
            .technology           = Domain::PrinterTechnology::FFF,
            .printer_model        = "XLIS",
            .printer_notes        = "",
            .tools                = {
                LegacyHwToolConfig{.nozzle_diameter = 0.6}
            },
            .printer_settings_id  = "Original Prusa XL 1T",
            .print_settings_id    = "10mm Fast",
            .material_settings_id = {"Generic PETG"}
        };
        auto result = load_legacy_preset_metadata(legacy_preset, config, preset_bundle);
        REQUIRE(result.has_value());
        auto v = result.value();
        REQUIRE(v.hw_config.technology == Domain::PrinterTechnology::FFF);
        REQUIRE(v.hw_config.tools.size() == 1);
        REQUIRE(v.hw_config.name == "Prusa XL 0.6");
        REQUIRE(v.printer.name == "Original Prusa XL 1T");
        REQUIRE(v.print.name == "10mm Fast");
        REQUIRE(v.materials.size() == 1);
        REQUIRE(v.materials.at(0).name == "Generic PETG");

        REQUIRE(!v.printer.conditions.empty());
        REQUIRE(!v.print.conditions.empty());
        REQUIRE(!v.tools.at(0).conditions.empty());
        REQUIRE(!v.materials.at(0).conditions.empty());
        REQUIRE(can_parse_exprs(v.printer.conditions));
        REQUIRE(can_parse_exprs(v.print.conditions));
        REQUIRE(can_parse_exprs(v.tools.at(0).conditions));
        REQUIRE(can_parse_exprs(v.materials.at(0).conditions));
    }

    SECTION("SLA: SL1S will load successfully")
    {
        const Domain::ConfigPackSLA config;
        LegacyPresetMetadata legacy_preset = {
            .technology           = Domain::PrinterTechnology::SLA,
            .printer_model        = "SL1S",
            .printer_notes        = "",
            .tools                = {
                LegacyHwToolConfig{.nozzle_diameter = 0.4}
            },
            .printer_settings_id  = "Original SL1 SPEED",
            .print_settings_id    = "0.10mm Fast",
            .material_settings_id = {"Generic Resin"}
        };
        auto result = load_legacy_preset_metadata(legacy_preset, config, preset_bundle);
        REQUIRE(result.has_value());
        auto v = result.value();
        REQUIRE(v.hw_config.technology == Domain::PrinterTechnology::SLA);
        REQUIRE(v.hw_config.tools.size() == 1);
        REQUIRE(v.hw_config.name == "SL1S SPEED");
        REQUIRE(v.printer.name == "Original SL1 SPEED");
        REQUIRE(v.print.name == "0.10mm Fast");

        REQUIRE(v.materials.size() == 1);
        REQUIRE(v.materials.at(0).name == "Generic Resin");

        REQUIRE(!v.printer.conditions.empty());
        REQUIRE(!v.print.conditions.empty());
        REQUIRE(!v.materials.at(0).conditions.empty());

        REQUIRE(can_parse_exprs(v.printer.conditions));
        REQUIRE(can_parse_exprs(v.print.conditions));
        REQUIRE(can_parse_exprs(v.materials.at(0).conditions));
    }

    dispatcher.close();
}

namespace {

namespace fs = boost::filesystem;
using Slic3r::Biz::LegacyHwToolConfig;
using Slic3r::Biz::LegacyPresetMetadata;
using Slic3r::Biz::Preset::IO::LegacyMmuVariant;

/**
 * @brief The presets of the application (resources/presets): the printer configurations of the
 * Prusa printers with and without a multi-material unit.
 */
struct ApplicationBundle
{
    const Slic3r::Biz::Preset::IO::BundlePaths paths{
        Slic3r::Biz::Preset::IO::BundlePaths::make_test_runtime(fs::path{TEST_RESOURCES_DIR})
    };
    const Slic3r::Domain::Preset::Bundle bundle{Slic3r::Biz::Preset::IO::load_bundle(paths)};

    ~ApplicationBundle()
    {
        boost::system::error_code error;
        fs::remove_all(fs::path{paths.user_bundle_path}.parent_path(), error);
    }
};

const std::string mk3_notes{
    "Don't remove the following keywords! These keywords are used in the \"compatible printer\" condition of the "
    "print and filament profiles to link the particular print and filament profiles to this printer profile.\n"
    "PRINTER_VENDOR_PRUSA3D\nPRINTER_MODEL_MK3\n"
};

/**
 * @brief A user printer of PrusaSlicer 2.x on the Original Prusa i3 MK3S with single extruder multi
 * material switched on: `extruders` extruders with the nozzle, a filament for each.
 */
LegacyPresetMetadata mk3s_semm(std::size_t extruders, double nozzle = 0.4)
{
    LegacyPresetMetadata legacy_preset{
        .technology    = Slic3r::Domain::PrinterTechnology::FFF,
        .printer_model = "MK3S",
        .printer_notes = mk3_notes,
        .tools         = std::vector<
                    LegacyHwToolConfig>(extruders, LegacyHwToolConfig{.nozzle_diameter = nozzle}),
        .printer_settings_id            = "MMU",
        .print_settings_id              = "0.20mm QUALITY @MK3",
        .material_settings_id           = {},
        .printer_inherits               = "Original Prusa i3 MK3S & MK3S+",
        .single_extruder_multi_material = true,
    };
    for (std::size_t i = 0; i < extruders; ++i)
        legacy_preset.material_settings_id.push_back(
            i % 2 == 0 ? "Prusament PLA" : "Prusament PETG"
        );
    return legacy_preset;
}

} // namespace

TEST_CASE(
    "A 2.x single extruder multi-material printer is loaded with the multi-material unit of its model",
    "[preset][legacy]"
)
{
    using namespace Slic3r::Biz::Preset::IO;
    const ApplicationBundle application;
    const Slic3r::Domain::ConfigPackFDM config;

    // Loads the printer, the multi-material unit it is loaded with and why.
    const auto load =
        [&](const LegacyPresetMetadata& legacy_preset, std::optional<LegacyMmuVariant>& variant)
    { return load_legacy_preset_metadata(legacy_preset, config, application.bundle, &variant); };

    SECTION("Without a name of a multi-material unit: the newest one of the model")
    {
        std::optional<LegacyMmuVariant> variant;
        const auto result = load(mk3s_semm(3), variant);
        REQUIRE(result.has_value());
        CHECK(result->hw_config.name == "Prusa MK3S & MK3S+ MMU3 0.4");
        CHECK(result->hw_config.material_slot_count() == 5);
        CHECK(result->hw_config.tools.size() == 1);
        CHECK(result->materials.size() == 3);
        REQUIRE(variant.has_value());
        CHECK(variant->printer_name == "Prusa MK3S & MK3S+ MMU3 0.4");
        CHECK(variant->source == LegacyMmuVariant::Source::Default);
        CHECK(variant->filament_count == 3);
        CHECK(variant->other_printer_names == std::vector<std::string>{"Prusa MK3S & MK3S+ MMU2S 0.4"});
        CHECK(
            describe_legacy_mmu_variant(mk3s_semm(3), *variant)
            == "PrusaSlicer 3.0 loads the printer preset \"MMU\" (printer model MK3S, single extruder multi material "
               "with 3 filaments) as Prusa MK3S & MK3S+ MMU3 0.4. It names no multi-material unit, so the newest one for its "
               "printer model is used. If the printer has another multi-material unit, switch the printer to Prusa MK3S "
               "& MK3S+ MMU2S 0.4."
        );
    }

    SECTION("Its parent preset names the multi-material unit first")
    {
        LegacyPresetMetadata legacy_preset{mk3s_semm(3)};
        legacy_preset.printer_inherits = "Original Prusa i3 MK3S & MK3S+ MMU2S";
        // The notes name another one: the parent decides.
        legacy_preset.printer_notes = mk3_notes + "PRINTER_MODEL_MK3SMMU3\n";
        std::optional<LegacyMmuVariant> variant;
        const auto result = load(legacy_preset, variant);
        REQUIRE(result.has_value());
        CHECK(result->hw_config.name == "Prusa MK3S & MK3S+ MMU2S 0.4");
        REQUIRE(variant.has_value());
        CHECK(variant->source == LegacyMmuVariant::Source::Inherits);
        CHECK(variant->named == "MMU2S");
        CHECK(
            describe_legacy_mmu_variant(legacy_preset, *variant)
            == "PrusaSlicer 3.0 loads the printer preset \"MMU\" (printer model MK3S, single extruder multi material "
               "with 3 filaments) as Prusa MK3S & MK3S+ MMU2S 0.4. Its parent preset \"Original Prusa i3 MK3S & MK3S+ "
               "MMU2S\" names MMU2S."
        );
    }

    SECTION("A preset named after the MMU2S printer is loaded as the MMU2S")
    {
        LegacyPresetMetadata legacy_preset{mk3s_semm(3)};
        legacy_preset.printer_settings_id = "Original Prusa i3 MK3S & MK3S+ MMU2S";
        std::optional<LegacyMmuVariant> variant;
        const auto result = load(legacy_preset, variant);
        REQUIRE(result.has_value());
        CHECK(result->hw_config.name == "Prusa MK3S & MK3S+ MMU2S 0.4");
        CHECK(result->hw_config.material_slot_count() == 5);
        REQUIRE(variant.has_value());
        CHECK(variant->source == LegacyMmuVariant::Source::Name);
        CHECK(variant->named == "MMU2S");
        CHECK(
            describe_legacy_mmu_variant(legacy_preset, *variant)
            == "PrusaSlicer 3.0 loads the printer preset \"Original Prusa i3 MK3S & MK3S+ MMU2S\" (printer model MK3S, "
               "single extruder multi material with 3 filaments) as Prusa MK3S & MK3S+ MMU2S 0.4. The name of the "
               "printer preset names MMU2S."
        );
    }

    SECTION("Its name names the multi-material unit, as a whole word")
    {
        LegacyPresetMetadata legacy_preset{mk3s_semm(3)};
        legacy_preset.printer_settings_id = "My mk3s mmu2 box";
        std::optional<LegacyMmuVariant> variant;
        const auto result = load(legacy_preset, variant);
        REQUIRE(result.has_value());
        CHECK(result->hw_config.name == "Prusa MK3S & MK3S+ MMU2S 0.4");
        REQUIRE(variant.has_value());
        CHECK(variant->source == LegacyMmuVariant::Source::Name);
        CHECK(variant->named == "MMU2");

        // Spellings with a space or a dash.
        for (const char* name : {"My MK3S MMU 2S", "My MK3S MMU-2S"}) {
            legacy_preset.printer_settings_id = name;
            REQUIRE(load(legacy_preset, variant).has_value());
            REQUIRE(variant.has_value());
            CHECK(variant->printer_name == "Prusa MK3S & MK3S+ MMU2S 0.4");
            CHECK(variant->source == LegacyMmuVariant::Source::Name);
        }
        legacy_preset.printer_settings_id = "My MK3S MMU 3";
        REQUIRE(load(legacy_preset, variant).has_value());
        REQUIRE(variant.has_value());
        CHECK(variant->printer_name == "Prusa MK3S & MK3S+ MMU3 0.4");
        CHECK(variant->source == LegacyMmuVariant::Source::Name);

        // Part of a word names none.
        legacy_preset.printer_settings_id = "MMU3x";
        REQUIRE(load(legacy_preset, variant).has_value());
        REQUIRE(variant.has_value());
        CHECK(variant->source == LegacyMmuVariant::Source::Default);
    }

    SECTION("Its printer notes name the multi-material unit")
    {
        LegacyPresetMetadata legacy_preset{mk3s_semm(3)};
        legacy_preset.printer_notes = mk3_notes + "PRINTER_MODEL_MK3SMMU2S\n";
        // A parent that names both multi-material units does not decide.
        legacy_preset.printer_inherits = "MK3S MMU2S upgraded to MMU3";
        std::optional<LegacyMmuVariant> variant;
        const auto result = load(legacy_preset, variant);
        REQUIRE(result.has_value());
        CHECK(result->hw_config.name == "Prusa MK3S & MK3S+ MMU2S 0.4");
        REQUIRE(variant.has_value());
        CHECK(variant->source == LegacyMmuVariant::Source::Notes);
        CHECK(variant->named == "MK3SMMU2S");
    }

    SECTION("More filaments than the multi-material unit has slots: refused as without it")
    {
        LegacyPresetMetadata legacy_preset{mk3s_semm(6)};
        std::optional<LegacyMmuVariant> variant;
        const auto result = load(legacy_preset, variant);
        REQUIRE_FALSE(result.has_value());
        CHECK_FALSE(variant.has_value());
        CHECK(result.error().message.find("6 filaments") != std::string::npos);
        CHECK(result.error().message.find("Prusa MK3S & MK3S+") != std::string::npos);
        CHECK(result.error().message.find("MMU3") == std::string::npos);
        // The message of a printer without single extruder multi material.
        legacy_preset.single_extruder_multi_material = false;
        const auto without                           = load(legacy_preset, variant);
        REQUIRE_FALSE(without.has_value());
        CHECK(result.error() == without.error());
    }

    SECTION("A tool change by hand (M600): refused with the advice to use color changes")
    {
        LegacyPresetMetadata legacy_preset{mk3s_semm(3)};
        legacy_preset.toolchange_gcode = "; swap the filament\nG1 E-2 F2400\nM600\nG1 E2 F2400";
        std::optional<LegacyMmuVariant> variant;
        const auto result = load(legacy_preset, variant);
        REQUIRE_FALSE(result.has_value());
        CHECK_FALSE(variant.has_value());
        CHECK(
            result.error().message
            == "The configuration of the printer preset \"MMU\" lists 3 filaments. PrusaSlicer 3.0 loads it as "
               "Prusa MK3S & MK3S+ 0.4, which has 1 filament slot, so it cannot be loaded. Its tool change G-code "
               "changes the filament by hand (M600). In PrusaSlicer 3.0, print with one filament and use color "
               "changes instead: set Extruders to 1 in PrusaSlicer 2.x (Printer Settings > General > Capabilities, "
               "in Expert mode) and save a copy of the project or export the configuration again."
        );

        // Also when the preset names a multi-material unit.
        legacy_preset.printer_settings_id = "Original Prusa i3 MK3S & MK3S+ MMU2S";
        REQUIRE_FALSE(load(legacy_preset, variant).has_value());
        CHECK_FALSE(variant.has_value());

        // A 2.x printer model with a multi-material unit and more extruders than its slots: the
        // advice to reduce the extruders, not to print with one filament.
        {
            LegacyPresetMetadata mmu_preset{mk3s_semm(6)};
            mmu_preset.printer_model    = "MK3SMMU3";
            mmu_preset.toolchange_gcode = "M600";
            const auto refused          = load(mmu_preset, variant);
            REQUIRE_FALSE(refused.has_value());
            CHECK(refused.error().message.find("which has 5 filament slots") != std::string::npos);
            CHECK(refused.error().message.find("set Extruders to 5 or fewer") != std::string::npos);
            CHECK(refused.error().message.find("print with one filament") == std::string::npos);
        }

        // M600 in a comment only: loaded with the multi-material unit.
        legacy_preset.toolchange_gcode = "G1 E-2 ; not M600\nG1 E2";
        const auto mapped = load(legacy_preset, variant);
        REQUIRE(mapped.has_value());
        CHECK(mapped->hw_config.name == "Prusa MK3S & MK3S+ MMU2S 0.4");
    }

    SECTION("Without single extruder multi material: refused as before")
    {
        LegacyPresetMetadata legacy_preset{mk3s_semm(2)};
        legacy_preset.single_extruder_multi_material = false;
        std::optional<LegacyMmuVariant> variant;
        const auto result = load(legacy_preset, variant);
        REQUIRE_FALSE(result.has_value());
        CHECK_FALSE(variant.has_value());
        CHECK(result.error().message.find("2 filaments") != std::string::npos);
        CHECK(result.error().message.find("1 filament slot") != std::string::npos);
    }

    SECTION("A single extruder with a filament: the printer of its model")
    {
        std::optional<LegacyMmuVariant> variant;
        const auto result = load(mk3s_semm(1), variant);
        REQUIRE(result.has_value());
        CHECK(result->hw_config.name == "Prusa MK3S & MK3S+ 0.4");
        CHECK_FALSE(variant.has_value());
    }

    SECTION("A nozzle the multi-material unit does not offer")
    {
        // The MK3S has a 0.8 mm nozzle, not with a multi-material unit (#705): no unit is a
        // candidate, the printer is refused as without the rule.
        std::optional<LegacyMmuVariant> variant;
        const auto result = load(mk3s_semm(3, 0.8), variant);
        REQUIRE_FALSE(result.has_value());
        CHECK_FALSE(variant.has_value());
        CHECK(result.error().message.find("lists 3 filaments") != std::string::npos);
        CHECK(
            result.error()
                .message.find("loads it as Prusa MK3S & MK3S+ 0.8, which has 1 filament slot")
            != std::string::npos
        );
        CHECK(result.error().message.find("nozzle") == std::string::npos);
        LegacyPresetMetadata without{mk3s_semm(3, 0.8)};
        without.single_extruder_multi_material = false;
        CHECK(load(without, variant).error() == result.error());
        // Without the multi-material unit the nozzle is found.
        LegacyPresetMetadata single{mk3s_semm(1, 0.8)};
        const auto loaded = load(single, variant);
        REQUIRE(loaded.has_value());
        CHECK(loaded->hw_config.name.find("0.8") != std::string::npos);
    }

    SECTION("The configuration gets a filament for each slot")
    {
        Slic3r::Domain::ConfigPackFDM pack{3};
        REQUIRE(pack.filament.size() == 3);
        std::optional<LegacyMmuVariant> variant;
        const auto result =
            make_legacy_preset_and_config(mk3s_semm(3), pack, application.bundle, &variant);
        INFO((result.has_value() ? std::string{} : result.error().message));
        REQUIRE(result.has_value());
        REQUIRE(variant.has_value());
        const auto& fdm = std::get<Slic3r::Domain::ConfigPackFDM>(result->config_pack());
        CHECK(fdm.filament.size() == 5);
        CHECK(fdm.tool.size() == 1);
        CHECK(result->preset_metadata().materials.size() == 5);
        CHECK(result->preset_metadata().materials.at(1).name == "Prusament PETG");
        CHECK(result->preset_metadata().materials.at(3).name == "Prusament PLA");
    }

    SECTION("The purge volumes and the colors of the extruders are fitted to the slots")
    {
        // 2 extruders with a custom purge volume matrix [from][to] of 2.x.
        Slic3r::Domain::ConfigPackFDM pack{2};
        pack.project.items.opt("wiping_volumes_matrix").set(std::vector<double>{0., 70., 80., 0.});
        pack.project.items.opt("wiping_volumes_use_custom_matrix").set(true);
        pack.project.items.opt("extruder_colour").set(std::vector<std::string>{"#FF0000", "#00FF00"});
        pack.printer.items.opt("multimaterial_purging").set(140.);
        std::optional<LegacyMmuVariant> variant;
        const auto result = make_legacy_preset_and_config(mk3s_semm(2), pack, application.bundle, &variant);
        INFO((result.has_value() ? std::string{} : result.error().message));
        REQUIRE(result.has_value());
        REQUIRE(variant.has_value());
        const auto& fdm = std::get<Slic3r::Domain::ConfigPackFDM>(result->config_pack());
        const auto matrix = fdm.project.items.opt("wiping_volumes_matrix").get<std::vector<double>>();
        REQUIRE(matrix.size() == 25);
        CHECK(fdm.project.items.opt("wiping_volumes_use_custom_matrix").get<bool>());
        for (std::size_t from = 0; from < 5; ++from) {
            for (std::size_t to = 0; to < 5; ++to) {
                INFO(from << " -> " << to);
                const double multiplier =
                    fdm.filament[to].items.opt("filament_purge_multiplier").get<Slic3r::Domain::Percentage>().value;
                const double expected = from == to ? 0. :
                    from == 0 && to == 1           ? 70. :
                    from == 1 && to == 0           ? 80. :
                                                     140. * multiplier / 100.;
                CHECK(matrix[from * 5 + to] == expected);
            }
        }
        CHECK(
            fdm.project.items.opt("extruder_colour").get<std::vector<std::string>>()
            == std::vector<std::string>{"#FF0000", "#00FF00", "#FF0000", "#FF0000", "#FF0000"}
        );
    }
}

TEST_CASE("A 2.x custom G-code issues M600 when M600 is the command of a line", "[preset][legacy]")
{
    using Slic3r::Biz::Preset::IO::legacy_gcode_issues_m600;

    // The command of a line, in any case, after spaces or a line number.
    CHECK(legacy_gcode_issues_m600("M600"));
    CHECK(legacy_gcode_issues_m600("m600"));
    CHECK(legacy_gcode_issues_m600("G1 E-2\n  M600 ; change the filament\nG1 E2"));
    CHECK(legacy_gcode_issues_m600("G1 E-2\r\n\tM600\r\n"));
    CHECK(legacy_gcode_issues_m600("N10 M600"));
    CHECK(legacy_gcode_issues_m600("M600 B5"));
    CHECK(legacy_gcode_issues_m600("M0600"));
    // Around placeholders and conditions of the macro language.
    CHECK(legacy_gcode_issues_m600("{if next_extruder == 1}M600{endif}"));
    CHECK(legacy_gcode_issues_m600("{if previous_extruder != next_extruder}\nM600\n{endif}"));
    CHECK(legacy_gcode_issues_m600("M600 T[next_extruder]"));
    CHECK(legacy_gcode_issues_m600("M600{if layer_num > 1} Z5{endif}"));
    // After a block of the macro language over several lines, with `;` and strings in it.
    CHECK(legacy_gcode_issues_m600("{\nlocal a = 1;\n\"; \" + a + \"\\n\";\n}\nM600"));

    // Not M600.
    CHECK_FALSE(legacy_gcode_issues_m600(""));
    CHECK_FALSE(legacy_gcode_issues_m600("; M600"));
    CHECK_FALSE(legacy_gcode_issues_m600("G1 E-2 ; then M600 by hand"));
    CHECK_FALSE(legacy_gcode_issues_m600("M6000"));
    CHECK_FALSE(legacy_gcode_issues_m600("M60"));
    CHECK_FALSE(legacy_gcode_issues_m600("M600.1"));
    CHECK_FALSE(legacy_gcode_issues_m600("G1 M600"));
    CHECK_FALSE(legacy_gcode_issues_m600("M117 M600"));
    CHECK_FALSE(legacy_gcode_issues_m600("T[next_extruder]"));
    CHECK_FALSE(legacy_gcode_issues_m600("{\"M600\"}"));
    CHECK_FALSE(legacy_gcode_issues_m600("{\n\"M600\\n\";\n}"));
    CHECK_FALSE(legacy_gcode_issues_m600("{\nif a then\nM600\nendif\n}"));
    CHECK_FALSE(legacy_gcode_issues_m600("M"));
    CHECK_FALSE(legacy_gcode_issues_m600("N10"));
}

TEST_CASE(
    "A 2.x printer without a printer profile of PrusaSlicer 3.0 is refused by its name",
    "[preset][legacy]"
)
{
    using namespace Slic3r::Biz::Preset::IO;
    const ApplicationBundle application;
    const Slic3r::Domain::ConfigPackFDM config;

    // A user printer of PrusaSlicer 2.x on a printer of another vendor (#658).
    LegacyPresetMetadata legacy_preset{
        .technology    = Slic3r::Domain::PrinterTechnology::FFF,
        .printer_model = "ENDER3V2",
        .printer_notes =
            "Don't remove the following keywords!\nPRINTER_VENDOR_CREALITY\nPRINTER_MODEL_ENDER3V2\n",
        .tools                = {LegacyHwToolConfig{.nozzle_diameter = 0.4}},
        .printer_settings_id  = "Ender Dev",
        .print_settings_id    = "0.20mm SPEED",
        .material_settings_id = {"Generic PLA"},
        .printer_inherits     = "Creality Ender-3 V2",
    };
    const auto refused = [&]()
    {
        const auto result = load_legacy_preset_metadata(legacy_preset, config, application.bundle);
        REQUIRE_FALSE(result.has_value());
        CHECK(result.error().kind == LegacyPresetError::Kind::NoPrinterProfile);
        return result.error().message;
    };

    SECTION("An unknown printer model: its name, printer model and vendor")
    {
        CHECK(
            refused()
            == "The printer preset \"Ender Dev\" of PrusaSlicer 2.x is for the printer model \"ENDER3V2\" by "
               "CREALITY, for which PrusaSlicer 3.0 has no printer profile."
        );
        legacy_preset.printer_notes = "";
        CHECK(
            refused()
            == "The printer preset \"Ender Dev\" of PrusaSlicer 2.x is for the printer model \"ENDER3V2\", for "
               "which PrusaSlicer 3.0 has no printer profile."
        );
        legacy_preset.printer_settings_id = "";
        CHECK(
            refused()
            == "The configuration of PrusaSlicer 2.x is for the printer model \"ENDER3V2\", for which PrusaSlicer "
               "3.0 has no printer profile."
        );
    }

    SECTION("No printer model: a custom printer, by its vendor when the notes name one")
    {
        legacy_preset.printer_model = "";
        CHECK(
            refused()
            == "The printer preset \"Ender Dev\" of PrusaSlicer 2.x names no printer model, only the vendor "
               "CREALITY, so PrusaSlicer 3.0 has no printer profile for it."
        );
        legacy_preset.printer_notes = "";
        CHECK(
            refused()
            == "The printer preset \"Ender Dev\" of PrusaSlicer 2.x names no printer model (a custom printer), so "
               "PrusaSlicer 3.0 has no printer profile for it."
        );
        legacy_preset.printer_settings_id = "";
        CHECK(
            refused()
            == "The configuration of PrusaSlicer 2.x names no printer model (a custom printer), so PrusaSlicer 3.0 "
               "has no printer profile for it."
        );
    }

    SECTION("The way out depends on where the configuration comes from")
    {
        CHECK(
            legacy_printer_way_out(LegacyConfigSource::Project)
            == "To slice its objects with a printer of PrusaSlicer 3.0, load only its geometry: with File > Import > "
               "Import STL/3MF in the application, or in the command line by giving a printer, a print and a "
               "material profile (--printer-profile, --print-profile, --material-profile)."
        );
        CHECK(
            legacy_printer_way_out(LegacyConfigSource::CommandLineConfiguration)
            == "To slice with a printer of PrusaSlicer 3.0, give a printer, a print and a material profile "
               "(--printer-profile, --print-profile, --material-profile) instead of this configuration."
        );
    }

    SECTION("A printer with a profile that does not fit it is another refusal")
    {
        LegacyPresetMetadata mk3s{mk3s_semm(6)};
        const auto result = load_legacy_preset_metadata(mk3s, config, application.bundle);
        REQUIRE_FALSE(result.has_value());
        CHECK(result.error().kind == LegacyPresetError::Kind::Other);
    }
}
