// Probe for review round 2 of #709 on 4f9abdef3c.
TEST_CASE("Probe 709 r2", "[probe709r2]")
{
    const coord_t mm  = 1000000;
    const auto rect = [&](const coord_t x0, const coord_t y0, const coord_t x1, const coord_t y1)
    { return Slic3r::Polygon{Point(x0, y0), Point(x1, y0), Point(x1, y1), Point(x0, y1)}; };
    const auto object = [&](const int id, const Slic3r::Polygon& polygon)
    {
        ObjectToPrint o; o.id = id; o.total_height = 10 * mm; o.pgns_at_height.emplace_back(0, polygon); return o;
    };
    PrinterGeometry geometry;
    geometry.plate           = rect(25 * mm, 5 * mm, 225 * mm, 205 * mm);
    geometry.convex_heights  = {0};
    geometry.extruder_slices = {{0, {rect(-20 * mm, -20 * mm, 20 * mm, 20 * mm)}}};
    const SolverConfiguration configuration(geometry);
    const ObjectToPrint small = object(2, rect(-2 * mm, -2 * mm, 2 * mm, 2 * mm));
    const Point distance(1060 * mm, 0);

    int not_contained = 0, cleared = 0, first_cleared = -1;
    for (int i = 0; i < 100; ++i) {
        Slic3r::Polygon quad{Point(-25 * mm, -25 * mm), Point(25 * mm, -25 * mm), Point(0, 450000 + i * 5000), Point(-25 * mm, 25 * mm)};
        const BoundingBox box = get_extents(quad);
        quad.translate(Point(-(box.min.x() + box.max.x()) / 2, -(box.min.y() + box.max.y()) / 2));
        Slic3r::Polygon far_quad = quad;
        far_quad.translate(distance);
        const ObjectToPrint centred = object(1, quad), far = object(1, far_quad);
        for (const bool extra_safety : {false, true}) {
            std::vector<Slic3r::Polygon> zones[2];
            Slic3r::Polygon polygons[2];
            Point shift;
            for (int k = 0; k < 2; ++k) {
                std::vector<Slic3r::Polygon> c, b; std::vector<std::vector<Slic3r::Polygon>> ec, eb;
                const Point s = prepare_ExtruderPolygonsAboutCenter(configuration, geometry, k ? far : centred, c, b, ec, eb, extra_safety);
                if (k) shift = s;
                prepare_ObjectPolygons(configuration, c, b, ec, eb, polygons[k], zones[k]);
            }
            const Point back(shift.x() / SEQ_SLICER_SCALE_FACTOR, shift.y() / SEQ_SLICER_SCALE_FACTOR);
            bool contained = true;
            for (const Slic3r::Polygon& zone : zones[0])
                for (const Point& p : zone.points)
                    if (std::ranges::none_of(zones[1], [&](const Slic3r::Polygon& z) {
                            Slic3r::Polygon moved = z; for (Point& q : moved.points) q -= back;
                            return Slic3r::Biz::Algorithms::Polygon::contains(moved, p, true); }))
                        contained = false;
            if (!contained) {
                ++not_contained;
                if (not_contained <= 2) {
                    std::ostringstream out;
                    out << "case " << i << " extra_safety " << extra_safety << ": centred polygon";
                    for (const Point& p : polygons[0].points) out << " (" << p.x() << "," << p.y() << ")";
                    out << "; moved polygon";
                    for (const Point& p : polygons[1].points) out << " (" << p.x() - back.x() << "," << p.y() - back.y() << ")";
                    WARN(out.str());
                }
            }
        }
        for (int x = -50; x <= 50; x += 2)
            for (int y = -50; y <= 50; y += 2) {
                const auto conflict = [&](const bool moved) {
                    ScheduledPlate plate;
                    const Point first = Point(125 * mm, 105 * mm) - (moved ? distance : Point(0, 0));
                    plate.scheduled_objects.emplace_back(1, first.x(), first.y());
                    plate.scheduled_objects.emplace_back(2, (125 + x) * mm, (105 + y) * mm);
                    return check_ScheduledObjectsForSequentialConflict(configuration, geometry, {moved ? far : centred, small}, {plate}).has_value();
                };
                if (conflict(false) && !conflict(true)) { ++cleared; if (first_cleared < 0) first_cleared = i; }
            }
    }
    WARN("shapes whose moved zones do not contain the centred zones: " << not_contained << " of 200; layouts that the centred object flags and the moved one clears: " << cleared << " (first case " << first_cleared << ")");
    CHECK(not_contained == 0);
    CHECK(cleared == 0);

    // A footprint far to the left of its origin: carried back, the position leaves coord_t.
    const ObjectToPrint far_left = object(1, rect(-2145 * mm, -5 * mm, -2135 * mm, 5 * mm));
    try {
        const auto plates = schedule_ObjectsForSequentialPrint(configuration, geometry, {far_left});
        for (const auto& plate : plates) for (const auto& o : plate.scheduled_objects)
            WARN("far left placement x " << o.x << ", y " << o.y << "; the footprint on the bed starts at x " << (int64_t{o.x} - 2145 * int64_t{mm}) / 1e6 << " mm");
        FAIL("wrapped placement returned");
    } catch (const ObjectOutOfRangeException& error) {
        WARN("far left: ObjectOutOfRangeException " << error.object_id);
    }
}
