// Base-commit variant of tests/fff_print/test_config_validation.cpp (issue #703 evidence).
// The base has none of the new error codes, so a check only asks whether the update rejects the
// configuration at all; the cases and the setup are the same as in the PR.
#include <catch2/catch_test_macros.hpp>

#include "libslic3r/Print.hpp"
#include "Slic3r/Biz/Slicing/BackgroundProcess.hpp"
#include "Slic3r/Domain/MacroOverrides.hpp"

#include "test_data.hpp"

#include <algorithm>
#include <functional>
#include <string>
#include <vector>

using namespace Slic3r;
using namespace Slic3r::Test;
using Biz::Slicing::Error;
using Biz::Slicing::ErrorCode;
using Domain::GCodeFlavor;
using Domain::Percentage;

namespace {

class NoThumbnailGenerator : public Biz::Slicing::IThumbnailImageGenerator
{
    std::future<Biz::Slicing::ThumbnailImageResults>
    enqueue_thumbnail_requests(const Biz::Slicing::ThumbnailImageRequests&) override
    {
        std::promise<Biz::Slicing::ThumbnailImageResults> promise;
        promise.set_value(Biz::Slicing::ThumbnailImageResults{});
        return promise.get_future();
    }

    void handle_enqueued_requests() override {}
};

/**
 * @brief Updates the print as the slicing does before it starts, the errors of the update.
 */
std::vector<Error> update_errors(Print& print, Domain::Model& model, const TestConfig& config)
{
    const Domain::Preset::SelectedPresetMetadata preset_metadata{
        create_dummy_selected_preset_metadata(config.hw_config)
    };
    const auto gcode_metadata{Biz::Slicing::build_gcode_metadata({}, preset_metadata, config)};
    Domain::Bed bed;
    Domain::BedInstance bed_instance{bed};
    for (const Domain::ModelObject* object : model.objects) {
        for (Domain::ModelInstance* instance : object->instances) {
            bed_instance.model_instances.push_back(instance);
        }
    }
    const Biz::Slicing::UpdateResult result{print.update(
        model,
        config,
        bed_instance,
        preset_metadata,
        Biz::Slicing::build_metadata_serializer(gcode_metadata, preset_metadata, config),
        Domain::PostProcessPlan{}
    )};
    if (const auto* invalid{std::get_if<Biz::Slicing::ApplyStatus::InvalidData>(&result.status)}) {
        return invalid->errors;
    }
    return {};
}

/**
 * @brief The errors of an update to @p config of a print of a cube sliced with the default
 * configuration.
 */
std::vector<Error> update_errors(const TestConfig& config)
{
    Print print;
    Domain::Model model;
    init_print({TestMesh::cube_20x20x20}, print, model, TestConfig{1});
    return update_errors(print, model, config);
}

/**
 * @brief Sets the value of @p key in the box it is defined in, for every tool and material.
 */
template <typename T>
void set_value(TestConfig& config, const std::string& key, const T& value)
{
    const Domain::ConfigItemDef* def{Domain::find_def(key, Domain::PrinterTechnology::FFF)};
    REQUIRE(def != nullptr);
    std::vector<Domain::ConfigBox*> boxes;
    switch (std::get<Domain::FDMConfigLocation>(def->location)) {
    case Domain::FDMConfigLocation::Printer: boxes.push_back(&config.printer); break;
    case Domain::FDMConfigLocation::Print: boxes.push_back(&config.print); break;
    case Domain::FDMConfigLocation::Project: boxes.push_back(&config.project); break;
    case Domain::FDMConfigLocation::Tool:
        for (Domain::ToolPrintSettings& tool : config.tool) {
            boxes.push_back(&tool);
        }
        break;
    case Domain::FDMConfigLocation::Filament:
        for (Domain::FilamentSettings& filament : config.filament) {
            boxes.push_back(&filament);
        }
        break;
    default: FAIL("Unexpected location of " + key);
    }
    for (Domain::ConfigBox* box : boxes) {
        box->items.opt(key).set(value);
    }
}

bool has_error(const std::vector<Error>& errors, int, const std::string&)
{
    return !errors.empty();
}
[[maybe_unused]] static bool unused_has_error(const std::vector<Error>& errors, const ErrorCode code, const std::string& key)
{
    return std::ranges::any_of(
        errors,
        [&](const Error& error)
        {
            return error.code == code
                && (key.empty()
                    || std::ranges::find(error.item_keys, key) != error.item_keys.end());
        }
    );
}

struct InvalidConfig
{
    std::string name;
    std::function<void(TestConfig&)> modify;
    int code;
    std::string key;
};

} // namespace

TEST_CASE("The default configuration passes the validation", "[ConfigValidation]")
{
    const TestConfig config{1};
    CHECK(update_errors(config).empty());
}

TEST_CASE("The validation rejects the values that 2.x rejected", "[ConfigValidation]")
{
    const std::vector<InvalidConfig> cases{
        {"perimeters < 0",
         [](TestConfig& c) { set_value(c, "perimeters", -2); },
         0,
         "perimeters"},
        {"top_solid_layers < 0",
         [](TestConfig& c) { set_value(c, "top_solid_layers", -1); },
         0,
         "top_solid_layers"},
        {"bottom_solid_layers < 0",
         [](TestConfig& c) { set_value(c, "bottom_solid_layers", -1); },
         0,
         "bottom_solid_layers"},
        {"infill_every_layers < 1",
         [](TestConfig& c) { set_value(c, "infill_every_layers", 0); },
         0,
         "infill_every_layers"},
        {"skirt_height < 0",
         [](TestConfig& c) { set_value(c, "skirt_height", -1); },
         0,
         "skirt_height"},
        {"fill_density > 100 %",
         [](TestConfig& c) { set_value(c, "fill_density", Percentage{150.}); },
         0,
         "fill_density"},
        {"extrusion_multiplier > max",
         [](TestConfig& c) { set_value(c, "extrusion_multiplier", 3.); },
         0,
         "extrusion_multiplier"},
        {"extrusion_multiplier < 0",
         [](TestConfig& c) { set_value(c, "extrusion_multiplier", -1.); },
         0,
         "extrusion_multiplier"},
        {"extrusion_multiplier == 0",
         [](TestConfig& c) { set_value(c, "extrusion_multiplier", 0.); },
         0,
         "extrusion_multiplier"},
        {"bridge_flow_ratio == 0",
         [](TestConfig& c) { set_value(c, "bridge_flow_ratio", 0.); },
         0,
         "bridge_flow_ratio"},
        {"extruder_clearance_radius == 0",
         [](TestConfig& c) { set_value(c, "extruder_clearance_radius", 0.); },
         0,
         "extruder_clearance_radius"},
        {"extruder_clearance_height == 0",
         [](TestConfig& c) { set_value(c, "extruder_clearance_height", 0.); },
         0,
         "extruder_clearance_height"},
        {"filament_diameter < 1",
         [](TestConfig& c) { set_value(c, "filament_diameter", 0.2); },
         0,
         "filament_diameter"},
        {"nozzle_diameter < 0.005",
         [](TestConfig& c) { c.hw_config = create_dummy_hw_config(1, 0.001); },
         0,
         ""},
        {"firmware retraction with a flavor without it",
         [](TestConfig& c)
         {
             set_value(c, "use_firmware_retraction", true);
             set_value(c, "gcode_flavor", GCodeFlavor::gcfTeacup);
         },
         0,
         "use_firmware_retraction"},
        {"firmware retraction with wipe",
         [](TestConfig& c)
         {
             set_value(c, "use_firmware_retraction", true);
             set_value(c, "gcode_flavor", GCodeFlavor::gcfMarlinFirmware);
             set_value(c, "wipe", true);
         },
         0,
         "wipe"},
    };

    for (const InvalidConfig& invalid : cases) {
        INFO(invalid.name);
        TestConfig config{1};
        invalid.modify(config);
        const std::vector<Error> errors{update_errors(config)};
        CHECK(has_error(errors, invalid.code, invalid.key));
    }
}

TEST_CASE("Firmware retraction passes with a flavor that supports it", "[ConfigValidation]")
{
    TestConfig config{1};
    set_value(config, "use_firmware_retraction", true);
    set_value(config, "gcode_flavor", GCodeFlavor::gcfMarlinFirmware);
    set_value(config, "wipe", false);
    CHECK(update_errors(config).empty());
}

TEST_CASE("The validation checks the overrides of objects and volumes", "[ConfigValidation]")
{
    const TestConfig config{1};
    Print print;
    Domain::Model model;
    init_print({TestMesh::cube_20x20x20}, print, model, config);
    Domain::ModelObject& object{*model.objects.front()};

    SECTION("object")
    {
        object.object_settings.overrides.set("perimeters", -2);
    }
    SECTION("volume")
    {
        object.volumes.front()->volume_settings.overrides.set("perimeters", -2);
    }

    const std::vector<Error> errors{update_errors(print, model, config)};
    CHECK_FALSE(errors.empty());
}

TEST_CASE("The vase mode macro overrides pass the validation", "[ConfigValidation]")
{
    TestConfig config{1};
    config.macro_overrides[Domain::vase_mode_layer_id()] = Domain::make_vase_mode_layer(1);
    CHECK(update_errors(config).empty());
}

TEST_CASE("A flow error of the slicing is a slicing error", "[ConfigValidation]")
{
    // The validation rejects a zero bridge flow ratio, it is applied without it here, as settings
    // the validation does not know may still give no valid flow.
    TestConfig config{1};
    Print print;
    Domain::Model model;
    init_print({TestMesh::cube_20x20x20}, print, model, config);

    set_value(config, "bridge_flow_ratio", 0.);
    const auto full_config{prepare_slicing_input(config, {}, config.hw_config)};
    REQUIRE(full_config.has_value());
    const Domain::Preset::SelectedPresetMetadata preset_metadata{
        create_dummy_selected_preset_metadata(config.hw_config)
    };
    const auto gcode_metadata{Biz::Slicing::build_gcode_metadata({}, preset_metadata, config)};
    print.apply(
        model,
        *full_config,
        Domain::PartialConfig{},
        preset_metadata,
        "bed1",
        Biz::Slicing::build_metadata_serializer(gcode_metadata, preset_metadata, config),
        Domain::ModelWipeTower{},
        std::nullopt,
        {0},
        Domain::PostProcessPlan{}
    );

    NoThumbnailGenerator thumbnail_generator;
    try {
        print.slice(Domain::SlicingId{0, 0}, thumbnail_generator, std::nullopt);
        FAIL("The slicing did not fail.");
    } catch (const Biz::Slicing::Exception& exception) {
        SUCCEED("A slicing error.");
    }
}

// Review round 1 of #703: the same cases as the head tests, the master error codes do not exist,
// so a rejection is any error of the update.
TEST_CASE("Round 1: the validation rejects these values", "[ConfigValidation]")
{
    using Domain::FloatOrPercentage;
    const std::vector<std::pair<std::string, std::function<void(TestConfig&)>>> cases{
        {"100 % fill density with lightning",
         [](TestConfig& c)
         {
             set_value(c, "fill_density", Percentage{100.});
             set_value(c, "fill_pattern", Domain::InfillPattern::ipLightning);
         }},
        {"first layer extrusion width > 10 x nozzle diameter",
         [](TestConfig& c) { set_value(c, "first_layer_extrusion_width", FloatOrPercentage{5.}); }},
        {"negative percentage of an automatic speed",
         [](TestConfig& c)
         {
             set_value(c, "solid_infill_speed", FloatOrPercentage{0.});
             set_value(c, "first_layer_solid_infill_speed", FloatOrPercentage{Percentage{-10.}});
         }},
        {"negative support extrusion width with organic supports",
         [](TestConfig& c)
         {
             set_value(c, "support_material", Domain::SupportMode::Everywhere);
             set_value(c, "support_material_style", Domain::SupportMaterialStyle::smsOrganic);
             set_value(c, "support_material_extrusion_width", FloatOrPercentage{-0.5});
         }},
    };
    for (const auto& [name, modify] : cases) {
        INFO(name);
        TestConfig config{1};
        modify(config);
        std::vector<Error> errors;
        CHECK_NOTHROW(errors = update_errors(config));
        CHECK_FALSE(errors.empty());
    }
}
