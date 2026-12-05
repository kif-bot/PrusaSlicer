#include "Slic3r/Biz/ResultExport/BedExport.hpp"

#include <catch2/catch_test_macros.hpp>

#include <boost/filesystem/path.hpp>

using namespace Slic3r::Biz::ResultExport;

namespace fs = boost::filesystem;

TEST_CASE("Bed number suffix is appended to the file name stem", "[ResultExport]")
{
    CHECK(with_bed_number_suffix(fs::path("out.gcode"), 1) == fs::path("out_bed1.gcode"));
    CHECK(
        with_bed_number_suffix(fs::path("dir") / "my.print.bgcode", 12)
        == fs::path("dir") / "my.print_bed12.bgcode"
    );
    CHECK(with_bed_number_suffix(fs::path("dir") / "out", 3) == fs::path("dir") / "out_bed3");
}

TEST_CASE("Output filename format using the bed number is detected", "[ResultExport]")
{
    CHECK(uses_bed_number("{input_filename_base}_{bed_number}.gcode"));
    CHECK(uses_bed_number("[input_filename_base]_[bed_number].gcode"));
    CHECK(uses_bed_number("plate{bed_number + 10}.gcode"));
    CHECK(uses_bed_number("{if bed_number > 1}more{endif}.gcode"));

    CHECK_FALSE(uses_bed_number("[input_filename_base].gcode"));
    CHECK_FALSE(uses_bed_number("bed_number.gcode"));
    CHECK_FALSE(uses_bed_number("{bed_numbers}.gcode"));
    CHECK_FALSE(uses_bed_number("{my_bed_number}.gcode"));
    CHECK_FALSE(uses_bed_number("{input_filename_base"));
}
