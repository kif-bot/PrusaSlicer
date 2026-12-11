// Scratch reproducers for the E39 triage (#315, #316, #318). Not part of any commit.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <cmath>
#include <map>
#include <numbers>
#include <string>
#include <vector>
#include <libslic3r/Print.hpp>
#include <libslic3r/GCode/SmoothPath.hpp>
#include <libslic3r/GCode/ExtrusionOrder.hpp>
#include <Slic3r/Biz/Algorithms/ModelObject.hpp>
#include <Slic3r/Biz/Algorithms/TriangleMesh.hpp>
#include <Slic3r/Biz/Algorithms/TriangleSelector.hpp>
#include <Slic3r/Biz/GCodeReader/GCodeReader.hpp>
#include <Slic3r/Domain/ConfigBoxesFDM.hpp>
#include "test_data.hpp"

using namespace Slic3r;
using Biz::GCodeReader::GCodeReader;
using Catch::Approx;
using Slic3r::Test::TestConfig;

namespace {

// Start points (x, y, z) of the external perimeter loops in the G-code.
std::vector<Vec3d> external_perimeter_starts(const std::string &gcode, Vec2d *bbox_centre = nullptr)
{
    std::vector<Vec3d> result;
    Vec2d bb_min{1e9, 1e9}, bb_max{-1e9, -1e9};
    std::string role;
    bool in_loop{false};
    GCodeReader parser;
    parser.parse_buffer(gcode, [&](GCodeReader &self, const GCodeReader::GCodeLine &line) {
        if (const std::string_view comment = line.comment(); comment.starts_with("TYPE:")) {
            role = std::string(comment.substr(5));
            return;
        }
        const bool extruding{line.extruding(self) && line.dist_XY(self) > 0};
        if (extruding && role == "External perimeter") {
            const Vec2d to{line.new_X(self), line.new_Y(self)};
            bb_min = bb_min.cwiseMin(to);
            bb_max = bb_max.cwiseMax(to);
            if (!in_loop) {
                result.emplace_back(self.x(), self.y(), self.z());
            }
            in_loop = true;
        } else if (line.dist_XY(self) > 0 || extruding) {
            in_loop = false;
        }
    });
    if (bbox_centre != nullptr)
        *bbox_centre = (bb_min + bb_max) / 2.;
    return result;
}

TestConfig base_config()
{
    TestConfig config;
    config.print.items.opt("perimeters").set(2);
    config.print.items.opt("fill_density").set(Domain::Percentage{0});
    config.print.items.opt("top_solid_layers").set(0);
    config.print.items.opt("bottom_solid_layers").set(1);
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("layer_height").set(0.2);
    config.print.items.opt("first_layer_height").set(Domain::FloatOrPercentage{0.2});
    config.print.items.opt("seam_position").set(Domain::SeamPosition::spAligned);
    return config;
}

} // namespace

TEST_CASE("E39 #318: clipping the seam gap keeps the scarf ramp-down extrusion fraction", "[E39]")
{
    // The end of a scarf loop: the extrusion fraction ramps down from 1 to 0 over two segments.
    Geometry::ArcWelder::Path path;
    path.push_back({Point{0, 0}});
    path.push_back({Point{scaled(1.0), 0}});
    path.back().e_fraction = 0.5f;
    path.push_back({Point{scaled(2.0), 0}});
    path.back().e_fraction = 0.0f;
    GCode::SmoothPath smooth_path{GCode::SmoothPathElement{ExtrusionAttributes{}, path}};

    // The seam gap (15 % of a 0.4 mm nozzle) clips the end of the loop.
    GCode::clip_end(smooth_path, scaled(0.06), scaled(GCode::ExtrusionOrder::min_gcode_segment_length));

    const Geometry::ArcWelder::Segment &last{smooth_path.back().path.back()};
    INFO("The clipped end point extrudes " << last.e_fraction << " of the full flow");
    // Master: 1.0 (a default constructed segment), a jump from the ~0 ramp to full flow.
    CHECK(last.e_fraction <= 0.5f);
    CHECK(last.height_fraction == Approx(1.0f));
}

TEST_CASE("E39 #316: a painted seam enforcer holds with the XY size compensation", "[E39]")
{
    constexpr double radius{10.};
    constexpr int facets{64};
    const Domain::TriangleMesh mesh{
        Biz::Algorithms::TriangleMesh::its_make_cylinder(radius, 10., 2. * std::numbers::pi / facets)};

    for (const double xy_compensation : {0., 0.15, -0.1}) {
        INFO("xy_size_compensation " << xy_compensation);
        TestConfig config{base_config()};
        config.print.items.opt("xy_size_compensation").set(xy_compensation);

        Print print;
        Domain::Model model;
        Domain::ModelObject *object = model.add_object();
        object->name += "object.stl";
        Domain::ModelVolume &volume{*Biz::Algorithms::ModelObject::add_volume(object, mesh)};
        // Paint the side facets that face +X (within 7 degrees) as seam enforcers.
        const indexed_triangle_set &its = volume.mesh().its;
        Biz::Algorithms::TriangleSelector selector{volume.mesh()};
        int painted{0};
        for (size_t facet = 0; facet < its.indices.size(); ++facet) {
            const Vec3f &a = its.vertices[its.indices[facet][0]];
            const Vec3f &b = its.vertices[its.indices[facet][1]];
            const Vec3f &c = its.vertices[its.indices[facet][2]];
            const Vec3f normal = (b - a).cross(c - a).normalized();
            if (std::abs(normal.z()) < 0.1f && std::abs(std::atan2(normal.y(), normal.x())) < 7. * std::numbers::pi / 180.) {
                selector.set_facet(int(facet), Domain::TriangleSelector::TriangleStateType::ENFORCER);
                ++painted;
            }
        }
        REQUIRE(painted > 0);
        volume.seam_facets.set_data(selector.serialize());
        object->add_instance();
        Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
        Vec2d centre;
        const std::vector<Vec3d> starts{external_perimeter_starts(Test::gcode(print), &centre)};
        REQUIRE(!starts.empty());
        int off_paint{0};
        double worst{0.};
        for (const Vec3d &start : starts) {
            const double angle{std::atan2(start.y() - centre.y(), start.x() - centre.x()) * 180. / std::numbers::pi};
            worst = std::max(worst, std::abs(angle));
            off_paint += std::abs(angle) > 10.;
        }
        INFO(off_paint << " of " << starts.size() << " seams are off the painted strip, worst angle " << worst);
        CHECK(off_paint == 0);
    }
}

TEST_CASE("E39 #315: the aligned seam keeps away from the anchor of a bridge", "[E39]")
{
    // Two cylinders (r 6 mm, 25 mm high, 30 mm apart) joined by a 6 mm wide slab at z 15..20 that
    // bridges the 18.4 mm gap between them.
    indexed_triangle_set its{Biz::Algorithms::TriangleMesh::its_make_cylinder(6., 25., 2. * std::numbers::pi / 64.)};
    indexed_triangle_set second{Biz::Algorithms::TriangleMesh::its_make_cylinder(6., 25., 2. * std::numbers::pi / 64.)};
    for (stl_vertex &v : second.vertices)
        v.x() += 30.f;
    Domain::its_merge(its, std::move(second));
    indexed_triangle_set slab{Biz::Algorithms::TriangleMesh::its_make_cube(30., 6., 5.)};
    for (stl_vertex &v : slab.vertices)
        v += Vec3f{0.f, -3.f, 15.f};
    Domain::its_merge(its, std::move(slab));

    TestConfig config{base_config()};
    Print print;
    Domain::Model model;
    Test::init_print({Domain::TriangleMesh{std::move(its)}}, print, model, config);
    Vec2d centre;
    const std::vector<Vec3d> starts{external_perimeter_starts(Test::gcode(print), &centre)};
    // Mesh origin in G-code coordinates: the outline spans x -6..36, y -6..6.
    const Vec2d origin{centre - Vec2d{15., 0.}};
    const double dx{std::sqrt(36. - 9.)};
    const std::vector<Vec2d> anchors{{dx, -3.}, {dx, 3.}, {30. - dx, -3.}, {30. - dx, 3.}};
    int near_anchor{0}, bridge_layers{0};
    double closest{1e9};
    for (const Vec3d &start : starts) {
        if (start.z() <= 15. + EPSILON || start.z() > 20. + EPSILON)
            continue;
        ++bridge_layers;
        double d{1e9};
        for (const Vec2d &anchor : anchors)
            d = std::min(d, (Vec2d{start.x(), start.y()} - origin - anchor).norm());
        closest = std::min(closest, d);
        near_anchor += d < 1.;
    }
    INFO(near_anchor << " of " << bridge_layers << " bridge layer seams lie within 1 mm of a bridge anchor, closest " << closest);
    REQUIRE(bridge_layers > 0);
    CHECK(near_anchor == 0);
}
