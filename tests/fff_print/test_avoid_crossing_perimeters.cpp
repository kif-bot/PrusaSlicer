#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <Slic3r/Biz/GCodeReader/GCodeReader.hpp>

#include "test_data.hpp"

using namespace Slic3r;
using Biz::GCodeReader::GCodeReader;
using Domain::Percentage;
using Catch::Approx;

SCENARIO("Avoid crossing perimeters", "[AvoidCrossingPerimeters]") {
	WHEN("Two 20mm cubes sliced") {
        Test::TestConfig config;
        config.print.items.opt("avoid_crossing_perimeters").set(true);
        std::string gcode = Slic3r::Test::slice(
    	    { Slic3r::Test::TestMesh::cube_20x20x20, Slic3r::Test::TestMesh::cube_20x20x20 },
            config
        );
        THEN("gcode not empty") {
            REQUIRE(! gcode.empty());
        }
    }
}

namespace {

struct Retractions
{
    unsigned count{0};
    // Retractions without any move of the nozzle.
    unsigned without_wipe{0};
};

// The fixture uses absolute E and G1 moves only, which GCodeReader reads by default.
Retractions count_retractions(const std::string& gcode)
{
    // A retraction is the run of retracting moves before the next extrusion. It wipes when one of
    // its moves moves the nozzle. The last retraction, which no extrusion follows, is not counted.
    Retractions result;
    bool in_retraction{false};
    bool wiped{false};
    GCodeReader parser;
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            if (line.retracting(self)) {
                in_retraction = true;
                wiped         = wiped || line.dist_XY(self) > 0.;
            } else if (line.extruding(self) && in_retraction) {
                ++result.count;
                result.without_wipe += wiped ? 0 : 1;
                in_retraction = false;
                wiped         = false;
            }
        }
    );
    return result;
}

} // namespace

TEST_CASE("Avoid crossing perimeters does not drop the wipe of a retraction", "[AvoidCrossingPerimeters]")
{
    using namespace Slic3r::Test;
    TestConfig config;
    config.print.items.opt("wipe").set(true);
    config.print.items.opt("retract_before_wipe").set(Percentage{0.});
    // Retract at every travel longer than 2 mm, also inside the object.
    config.print.items.opt("only_retract_when_crossing_perimeters").set(false);
    config.print.items.opt("retract_length").set(1.0);
    config.print.items.opt("retract_before_travel").set(2.0);

    config.print.items.opt("avoid_crossing_perimeters").set(false);
    const Retractions straight{count_retractions(slice({TestMesh::cube_20x20x20}, config))};
    config.print.items.opt("avoid_crossing_perimeters").set(true);
    const Retractions avoiding{count_retractions(slice({TestMesh::cube_20x20x20}, config))};

    CAPTURE(straight.count, straight.without_wipe, avoiding.count, avoiding.without_wipe);
    REQUIRE(straight.count > 0);
    // The same travels retract: the cube needs no detour that would change them.
    REQUIRE(avoiding.count == straight.count);
    // As many retractions go without a wipe as with straight travels, where the wipe path allows
    // none (e.g. before anything was extruded).
    CHECK(avoiding.without_wipe == straight.without_wipe);
    CHECK(straight.without_wipe * 10 < straight.count);
}

TEST_CASE(
    "A wipe inside the object with avoid crossing perimeters de-retracts the extra length",
    "[AvoidCrossingPerimeters]"
)
{
    using namespace Slic3r::Test;
    TestConfig config;
    config.print.items.opt("avoid_crossing_perimeters").set(true);
    config.print.items.opt("wipe").set(true);
    // The wipe does the whole retraction.
    config.print.items.opt("retract_before_wipe").set(Percentage{0.});
    config.print.items.opt("only_retract_when_crossing_perimeters").set(false);
    config.print.items.opt("retract_length").set(0.8);
    config.print.items.opt("retract_before_travel").set(2.0);
    config.print.items.opt("retract_restart_extra").set(0.2);

    const std::string gcode = slice({TestMesh::cube_20x20x20}, config);

    double retracted{0.};
    unsigned wiped_restarts{0};
    bool wiped{false};
    GCodeReader parser;
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            if (line.retracting(self)) {
                retracted -= line.dist_E(self);
                wiped = wiped || line.dist_XY(self) > 0.;
            } else if (line.extruding(self) && retracted > 0.) {
                INFO("The retracted length and the extra length are de-retracted");
                CHECK(line.dist_E(self) == Approx(retracted + 0.2).margin(1e-5));
                wiped_restarts += wiped ? 1 : 0;
                retracted = 0.;
                wiped     = false;
            }
        }
    );
    CHECK(wiped_restarts > 0);
}
