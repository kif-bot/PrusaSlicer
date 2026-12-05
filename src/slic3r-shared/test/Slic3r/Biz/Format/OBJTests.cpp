#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/Format/OBJ.hpp"
#include "Slic3r/Domain/TriangleMesh.hpp"

#include "Slic3r/Log.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include <catch2/catch_test_macros.hpp>

#include <boost/filesystem.hpp>

using namespace Slic3r;

namespace fs = boost::filesystem;

TEST_CASE("OBJ export writes a mesh that can be loaded back", "[obj]")
{
    const Tests::TestTempDir temp_dir;
    const fs::path obj_path = temp_dir.path() / "cube.obj";

    CHECK(Biz::store_obj(obj_path.string(), Biz::Algorithms::TriangleMesh::make_cube(10., 10., 10.)));

    const auto mesh = Biz::load_obj(obj_path.string());
    REQUIRE(mesh);
    CHECK(mesh->facets_count() == 12);
}

TEST_CASE("OBJ export reports a failure to write into an opened file", "[obj]")
{
    // Writing into /dev/full fails with ENOSPC, after the file was opened successfully.
    const fs::path full_device{"/dev/full"};
    boost::system::error_code ec;
    if (!fs::exists(full_device, ec)) {
        SKIP("This platform has no /dev/full device.");
    }

    CHECK_FALSE(
        Biz::store_obj(full_device.string(), Biz::Algorithms::TriangleMesh::make_cube(10., 10., 10.))
    );
}
