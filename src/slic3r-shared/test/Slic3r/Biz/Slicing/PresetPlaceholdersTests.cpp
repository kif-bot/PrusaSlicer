#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/Slicing/TestUtils.hpp"

#include <chrono>
#include <string>
#include <variant>

using namespace Slic3r;
using Biz::Slicing::StatusCode;
using Domain::SlicingId;
using Test::get_cubes_model;
using Test::ModelOnBed;
using Test::ResultListener;
using Test::SlicingFixture;
using Test::StatusEvents;
using Test::wait_for_status;

namespace {

// Writes the preset name placeholders of the custom G-code into one comment line.
constexpr const char* PRESET_NAMES_GCODE{
    "; PRESET NAMES <{printer_preset}>|<{print_preset}>|<{filament_preset[0]}>"
    "|<{physical_printer_preset}>"
};

// The comment line of PRESET_NAMES_GCODE, empty when the G-code has none.
std::string preset_names_line(const std::string& gcode)
{
    const size_t begin{gcode.find("; PRESET NAMES ")};
    if (begin == std::string::npos) {
        return {};
    }
    return gcode.substr(begin, gcode.find('\n', begin) - begin);
}

struct PresetPlaceholdersFixture : SlicingFixture
{
    PresetPlaceholdersFixture()
    {
        // One material slot, as the metadata of a selected preset has.
        model_on_bed.preset_metadata.materials.resize(1);
        slicing.set_listener<Biz::Slicing::IFDMResultListener>(&result_listener);
        std::get<Domain::ConfigPackFDM>(model_on_bed.config)
            .printer.items.opt("end_gcode")
            .set(std::string{PRESET_NAMES_GCODE});
    }

    void update()
    {
        slicing.update_process(
            model_on_bed.model,
            model_on_bed.project_metadata,
            model_on_bed.preset_metadata,
            model_on_bed.config,
            model_on_bed.bed_instance
        );
    }

    // Slices the bed and returns the comment line of PRESET_NAMES_GCODE of its G-code.
    std::string slice()
    {
        using namespace std::chrono_literals;
        status_listener.status_events.clear();
        result_listener.gcodes.clear();
        slicing.slice_bed(id);
        REQUIRE(wait_for_status(
            dispatcher,
            status_listener,
            30s,
            [](const StatusEvents& events)
            {
                return !events.empty()
                    && (events.back().status_code == StatusCode::Finished
                        || events.back().status_code == StatusCode::InvalidData);
            }
        ));
        REQUIRE(status_listener.status_events.back().status_code == StatusCode::Finished);
        REQUIRE(result_listener.gcodes.contains(id.bed_instance_id));
        return preset_names_line(result_listener.gcodes.at(id.bed_instance_id)->str());
    }

    ModelOnBed model_on_bed{get_cubes_model(1, 1)};
    SlicingId id{0, model_on_bed.bed_instance.id().id};
    ResultListener result_listener;
};

} // namespace

TEST_CASE_METHOD(
    PresetPlaceholdersFixture,
    "The custom G-code gets the preset names",
    "[slicing][PresetPlaceholders][timeout]"
)
{
    SECTION("Empty preset names")
    {
        update();
        CHECK(slice() == "; PRESET NAMES <>|<>|<>|<>");
    }

    SECTION("Preset names, spaces kept")
    {
        model_on_bed.preset_metadata.printer.name           = "Original Prusa MK4 0.4";
        model_on_bed.preset_metadata.print.name             = "0.20mm SPEED @MK4 0.4";
        model_on_bed.preset_metadata.materials.front().name = "Prusament PLA @MK4 0.4";
        update();
        CHECK(
            slice()
            == "; PRESET NAMES <Original Prusa MK4 0.4>|<0.20mm SPEED @MK4 0.4>"
               "|<Prusament PLA @MK4 0.4>|<>"
        );
    }
}

TEST_CASE_METHOD(
    PresetPlaceholdersFixture,
    "A changed preset name alone exports the G-code again",
    "[slicing][PresetPlaceholders][timeout]"
)
{
    model_on_bed.preset_metadata.print.name = "Print A";
    update();
    REQUIRE(slice() == "; PRESET NAMES <>|<Print A>|<>|<>");

    // The print config is the same, only the name differs.
    model_on_bed.preset_metadata.print.name = "Print B";
    update();
    CHECK(slice() == "; PRESET NAMES <>|<Print B>|<>|<>");
}

TEST_CASE_METHOD(
    PresetPlaceholdersFixture,
    "A changed physical printer name exports the G-code again",
    "[slicing][PresetPlaceholders][PhysicalPrinter][timeout]"
)
{
    model_on_bed.preset_metadata.physical_printer_name = "Office MK4";
    update();
    REQUIRE(slice() == "; PRESET NAMES <>|<>|<>|<Office MK4>");

    SECTION("The same name keeps the result")
    {
        status_listener.status_events.clear();
        slicing.refresh_physical_printer_name(
            id.project_id,
            model_on_bed.model,
            model_on_bed.project_metadata,
            model_on_bed.preset_metadata,
            model_on_bed.config,
            model_on_bed.bed_instance
        );
        CHECK(status_listener.status_events.empty());
        CHECK(slicing.get_status(id) == StatusCode::Finished);
    }

    SECTION("Another name exports the G-code again")
    {
        model_on_bed.preset_metadata.physical_printer_name = "Home MK4";
        slicing.refresh_physical_printer_name(
            id.project_id,
            model_on_bed.model,
            model_on_bed.project_metadata,
            model_on_bed.preset_metadata,
            model_on_bed.config,
            model_on_bed.bed_instance
        );
        CHECK(slicing.get_status(id) == StatusCode::Modified);
        CHECK(slice() == "; PRESET NAMES <>|<>|<>|<Home MK4>");
    }
}

TEST_CASE_METHOD(
    PresetPlaceholdersFixture,
    "Another physical printer keeps the G-code which does not use its name",
    "[slicing][PresetPlaceholders][PhysicalPrinter][timeout]"
)
{
    // As in PrusaSlicer 2.x (prusa3d/PrusaSlicer#8800): another physical printer of the same
    // printer preset needs no new export when no custom G-code template uses its name.
    std::get<Domain::ConfigPackFDM>(model_on_bed.config)
        .printer.items.opt("end_gcode")
        .set(std::string{"; PRESET NAMES <{printer_preset}>|<{print_preset}>"});
    model_on_bed.preset_metadata.physical_printer_name = "Office MK4";
    update();
    REQUIRE(slice() == "; PRESET NAMES <>|<>");
    model_on_bed.preset_metadata.physical_printer_name = "Home MK4";

    SECTION("The refresh of the name keeps the result")
    {
        status_listener.status_events.clear();
        slicing.refresh_physical_printer_name(
            id.project_id,
            model_on_bed.model,
            model_on_bed.project_metadata,
            model_on_bed.preset_metadata,
            model_on_bed.config,
            model_on_bed.bed_instance
        );
        CHECK(status_listener.status_events.empty());
        CHECK(slicing.get_status(id) == StatusCode::Finished);
        // The name is remembered: the same name does not ask for a refresh again.
        CHECK_FALSE(slicing.physical_printer_name_changed(id, "Home MK4"));
    }

    SECTION("An update with the new name keeps the result")
    {
        update();
        CHECK(slicing.get_status(id) == StatusCode::Finished);
    }
}
