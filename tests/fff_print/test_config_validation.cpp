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
using Domain::FloatOrPercentage;
using Domain::GCodeFlavor;
using Domain::InfillPattern;
using Domain::Percentage;
using Domain::SupportMaterialStyle;
using Domain::SupportMode;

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
    case Domain::FDMConfigLocation::Printer:
        boxes.push_back(&config.printer);
        break;
    case Domain::FDMConfigLocation::Print:
        boxes.push_back(&config.print);
        break;
    case Domain::FDMConfigLocation::Project:
        boxes.push_back(&config.project);
        break;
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
    default:
        FAIL("Unexpected location of " + key);
    }
    for (Domain::ConfigBox* box : boxes) {
        box->items.opt(key).set(value);
    }
}

bool has_error(const std::vector<Error>& errors, const ErrorCode code, const std::string& key)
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
    ErrorCode code;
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
         ErrorCode::ValueOutOfRange,
         "perimeters"},
        {"top_solid_layers < 0",
         [](TestConfig& c) { set_value(c, "top_solid_layers", -1); },
         ErrorCode::ValueOutOfRange,
         "top_solid_layers"},
        {"bottom_solid_layers < 0",
         [](TestConfig& c) { set_value(c, "bottom_solid_layers", -1); },
         ErrorCode::ValueOutOfRange,
         "bottom_solid_layers"},
        {"infill_every_layers < 1",
         [](TestConfig& c) { set_value(c, "infill_every_layers", 0); },
         ErrorCode::ValueOutOfRange,
         "infill_every_layers"},
        {"skirt_height < 0",
         [](TestConfig& c) { set_value(c, "skirt_height", -1); },
         ErrorCode::ValueOutOfRange,
         "skirt_height"},
        {"fill_density > 100 %",
         [](TestConfig& c) { set_value(c, "fill_density", Percentage{150.}); },
         ErrorCode::ValueOutOfRange,
         "fill_density"},
        {"extrusion_multiplier > max",
         [](TestConfig& c) { set_value(c, "extrusion_multiplier", 3.); },
         ErrorCode::ValueOutOfRange,
         "extrusion_multiplier"},
        {"extrusion_multiplier < 0",
         [](TestConfig& c) { set_value(c, "extrusion_multiplier", -1.); },
         ErrorCode::ValueNotPositive,
         "extrusion_multiplier"},
        {"extrusion_multiplier == 0",
         [](TestConfig& c) { set_value(c, "extrusion_multiplier", 0.); },
         ErrorCode::ValueNotPositive,
         "extrusion_multiplier"},
        {"bridge_flow_ratio == 0",
         [](TestConfig& c) { set_value(c, "bridge_flow_ratio", 0.); },
         ErrorCode::ValueNotPositive,
         "bridge_flow_ratio"},
        {"extruder_clearance_radius == 0",
         [](TestConfig& c) { set_value(c, "extruder_clearance_radius", 0.); },
         ErrorCode::ValueNotPositive,
         "extruder_clearance_radius"},
        {"extruder_clearance_height == 0",
         [](TestConfig& c) { set_value(c, "extruder_clearance_height", 0.); },
         ErrorCode::ValueNotPositive,
         "extruder_clearance_height"},
        {"filament_diameter < 1",
         [](TestConfig& c) { set_value(c, "filament_diameter", 0.2); },
         ErrorCode::FilamentDiameterTooSmall,
         "filament_diameter"},
        {"nozzle_diameter < 0.005",
         [](TestConfig& c) { c.hw_config = create_dummy_hw_config(1, 0.001); },
         ErrorCode::NozzleDiameterTooSmall,
         ""},
        {"firmware retraction with a flavor without it",
         [](TestConfig& c)
         {
             set_value(c, "use_firmware_retraction", true);
             set_value(c, "gcode_flavor", GCodeFlavor::gcfTeacup);
         },
         ErrorCode::FirmwareRetractionGCodeFlavor,
         "use_firmware_retraction"},
        {"firmware retraction with wipe",
         [](TestConfig& c)
         {
             set_value(c, "use_firmware_retraction", true);
             set_value(c, "gcode_flavor", GCodeFlavor::gcfMarlinFirmware);
             set_value(c, "wipe", true);
         },
         ErrorCode::FirmwareRetractionWithWipe,
         "wipe"},
        // 2.x read only the wipe of the printer, the wipe of the filament conflicts the same way.
        {"firmware retraction with the wipe of a filament",
         [](TestConfig& c)
         {
             set_value(c, "use_firmware_retraction", true);
             set_value(c, "gcode_flavor", GCodeFlavor::gcfKlipper);
             set_value(c, "wipe", false);
             c.filament.at(0).overrides.set("wipe", true);
         },
         ErrorCode::FirmwareRetractionWithWipe,
         "wipe"},
        {"firmware retraction with Prusa Buddy",
         [](TestConfig& c)
         {
             set_value(c, "use_firmware_retraction", true);
             set_value(c, "gcode_flavor", GCodeFlavor::gcfPrusaFirmwareBuddy);
         },
         ErrorCode::FirmwareRetractionGCodeFlavor,
         "gcode_flavor"},
        // Lightning extrudes a third of the rectilinear filament of a 20 mm cube at 100 %.
        {"100 % fill density with a sparse fill pattern",
         [](TestConfig& c)
         {
             set_value(c, "fill_density", Percentage{100.});
             set_value(c, "fill_pattern", InfillPattern::ipLightning);
         },
         ErrorCode::FillPatternNotSolid,
         "fill_pattern"},
        {"first layer extrusion width > 10 x nozzle diameter",
         [](TestConfig& c) { set_value(c, "first_layer_extrusion_width", FloatOrPercentage{5.}); },
         ErrorCode::ExcesiveExtrusionWidth,
         "first_layer_extrusion_width"},
        {"first layer extrusion width > 10 x nozzle diameter as a percentage",
         [](TestConfig& c)
         { set_value(c, "first_layer_extrusion_width", FloatOrPercentage{Percentage{1100.}}); },
         ErrorCode::ExcesiveExtrusionWidth,
         "first_layer_extrusion_width"},
        // The percentage of an automatic speed resolves to zero, 2.x checked the percentage.
        {"negative percentage of an automatic speed",
         [](TestConfig& c)
         {
             set_value(c, "solid_infill_speed", FloatOrPercentage{0.});
             set_value(c, "first_layer_solid_infill_speed", FloatOrPercentage{Percentage{-10.}});
         },
         ErrorCode::ValueOutOfRange,
         "first_layer_solid_infill_speed"},
        // The support flows of the checks below cannot be computed from a negative width.
        {"negative support extrusion width with organic supports",
         [](TestConfig& c)
         {
             set_value(c, "support_material", SupportMode::Everywhere);
             set_value(c, "support_material_style", SupportMaterialStyle::smsOrganic);
             set_value(c, "support_material_extrusion_width", FloatOrPercentage{-0.5});
         },
         ErrorCode::ValueOutOfRange,
         "support_material_extrusion_width"},
    };

    for (const InvalidConfig& invalid : cases) {
        INFO(invalid.name);
        TestConfig config{1};
        invalid.modify(config);
        const std::vector<Error> errors{update_errors(config)};
        CHECK(has_error(errors, invalid.code, invalid.key));
    }
}

TEST_CASE("A flow error of the validation is an error of the settings", "[ConfigValidation]")
{
    // A support width in its range but below the layer height gives no flow, the check of the
    // organic supports computes the flow before the width is checked against the layer height.
    TestConfig config{1};
    set_value(config, "support_material", SupportMode::Everywhere);
    set_value(config, "support_material_style", SupportMaterialStyle::smsOrganic);
    set_value(config, "support_material_extrusion_width", FloatOrPercentage{0.01});
    std::vector<Error> errors;
    REQUIRE_NOTHROW(errors = update_errors(config));
    CHECK(has_error(errors, ErrorCode::InvalidFlow, ""));
}

TEST_CASE(
    "The settings of a wipe tower the print does not have are not checked",
    "[ConfigValidation]"
)
{
    // 2.x accepted a zero width, its profiles keep it for a disabled wipe tower.
    SECTION("disabled wipe tower")
    {
        TestConfig config{1};
        set_value(config, "wipe_tower", false);
        set_value(config, "wipe_tower_width", 0.);
        CHECK(update_errors(config).empty());
        CHECK_FALSE(Test::slice({TestMesh::cube_20x20x20}, config).empty());
    }
    SECTION("single material")
    {
        TestConfig config{1};
        set_value(config, "wipe_tower", true);
        set_value(config, "wipe_tower_width", 0.);
        CHECK(update_errors(config).empty());
    }
    SECTION("a wipe tower is checked")
    {
        TestConfig config{2};
        set_value(config, "wipe_tower", true);
        set_value(config, "perimeter_extruder", 1);
        set_value(config, "infill_extruder", 2);
        set_value(config, "solid_infill_extruder", 2);
        set_value(config, "wipe_tower_width", 0.);
        Print print;
        Domain::Model model;
        init_print({TestMesh::cube_20x20x20}, print, model, TestConfig{2});
        CHECK(has_error(
            update_errors(print, model, config),
            ErrorCode::ValueOutOfRange,
            "wipe_tower_width"
        ));
    }
}

TEST_CASE("The values of a tool the print does not use are not checked", "[ConfigValidation]")
{
    // Two tools, the second one overrides the fill density. Everything is printed with the first
    // tool unless the infill is moved to the second one.
    const auto make_config = [](const int infill_extruder, const Percentage fill_density)
    {
        TestConfig config{2};
        set_value(config, "wipe_tower", false);
        set_value(config, "perimeter_extruder", 1);
        set_value(config, "infill_extruder", infill_extruder);
        set_value(config, "solid_infill_extruder", 1);
        set_value(config, "fill_pattern", InfillPattern::ipGyroid);
        config.tool.at(1).overrides.set("fill_density", fill_density);
        return config;
    };
    const auto errors_of = [](const TestConfig& config)
    {
        Print print;
        Domain::Model model;
        init_print({TestMesh::cube_20x20x20}, print, model, TestConfig{2});
        return update_errors(print, model, config);
    };
    const auto names_tool_2 = [](const std::vector<Error>& errors, const ErrorCode code)
    {
        return std::ranges::any_of(
            errors,
            [code](const Error& error)
            { return error.code == code && error.tool_indices == std::vector<std::size_t>{1}; }
        );
    };

    SECTION("a full density with a sparse pattern")
    {
        const TestConfig unused{make_config(1, Percentage{100.})};
        CHECK(errors_of(unused).empty());
        CHECK_FALSE(Test::slice({TestMesh::cube_20x20x20}, unused).empty());

        const std::vector<Error> errors{errors_of(make_config(2, Percentage{100.}))};
        CHECK(has_error(errors, ErrorCode::FillPatternNotSolid, "fill_density"));
        CHECK(names_tool_2(errors, ErrorCode::FillPatternNotSolid));
    }
    SECTION("a density out of its range")
    {
        CHECK(errors_of(make_config(1, Percentage{150.})).empty());

        const std::vector<Error> errors{errors_of(make_config(2, Percentage{150.}))};
        CHECK(has_error(errors, ErrorCode::ValueOutOfRange, "fill_density"));
        CHECK(names_tool_2(errors, ErrorCode::ValueOutOfRange));
    }
}

TEST_CASE("A print value invalid for every tool names no tool", "[ConfigValidation]")
{
    TestConfig config{2};
    set_value(config, "wipe_tower", false);
    set_value(config, "fill_density", Percentage{150.});
    Print print;
    Domain::Model model;
    init_print({TestMesh::cube_20x20x20}, print, model, TestConfig{2});
    const std::vector<Error> errors{update_errors(print, model, config)};
    REQUIRE(has_error(errors, ErrorCode::ValueOutOfRange, "fill_density"));
    for (const Error& error : errors) {
        CHECK(error.tool_indices.empty());
    }
}

TEST_CASE(
    "A change of a value as it is set only is checked on the next update",
    "[ConfigValidation]"
)
{
    // With a solid infill speed of 0 (automatic), the first layer speeds of 10 % and -10 % are
    // both sliced as 0, the update changes nothing that is sliced.
    TestConfig config{1};
    set_value(config, "solid_infill_speed", FloatOrPercentage{0.});
    set_value(config, "first_layer_solid_infill_speed", FloatOrPercentage{Percentage{10.}});
    Print print;
    Domain::Model model;
    init_print({TestMesh::cube_20x20x20}, print, model, config);
    REQUIRE(update_errors(print, model, config).empty());

    set_value(config, "first_layer_solid_infill_speed", FloatOrPercentage{Percentage{-10.}});
    CHECK(has_error(
        update_errors(print, model, config),
        ErrorCode::ValueOutOfRange,
        "first_layer_solid_infill_speed"
    ));
}

TEST_CASE("A full fill density passes with a solid fill pattern", "[ConfigValidation]")
{
    TestConfig config{1};
    set_value(config, "fill_density", Percentage{100.});
    set_value(config, "fill_pattern", InfillPattern::ipRectilinear);
    CHECK(update_errors(config).empty());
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
    REQUIRE(errors.size() == 1);
    CHECK(errors.front().code == ErrorCode::ValueOutOfRange);
    CHECK(errors.front().item_keys == std::vector<std::string>{"perimeters"});
    REQUIRE(errors.front().model_object_id.has_value());
    CHECK(errors.front().model_object_id->id == object.id().id);
    const auto* payload{
        std::get_if<Biz::Slicing::ValueOutOfRangeErrorPayload>(&errors.front().payload)
    };
    REQUIRE(payload != nullptr);
    CHECK(payload->min == 0.);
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
        Domain::PostProcessPlan{},
        false
    );

    NoThumbnailGenerator thumbnail_generator;
    try {
        print.slice(Domain::SlicingId{0, 0}, thumbnail_generator, std::nullopt);
        FAIL("The slicing did not fail.");
    } catch (const Biz::Slicing::Exception& exception) {
        CHECK(exception.error().code == ErrorCode::InvalidFlow);
    }
}
