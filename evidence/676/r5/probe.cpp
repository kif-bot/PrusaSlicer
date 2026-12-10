

// Probe for review round 5 of #709 (public interface only): the arrange on a plate at
// X 2080..2120 mm, then the check of the returned schedule.
TEST_CASE("Probe 709 r5", "[probe709r5]")
{
    const coord_t mm  = 1000000;
    const auto rect = [&](const coord_t x0, const coord_t y0, const coord_t x1, const coord_t y1)
    { return Slic3r::Polygon{Point(x0, y0), Point(x1, y0), Point(x1, y1), Point(x0, y1)}; };
    const auto square = [&](const Point& c, const coord_t h) { return rect(c.x() - h, c.y() - h, c.x() + h, c.y() + h); };
    const coord_t level_height = 5 * mm;
    PrinterGeometry geometry;
    geometry.plate           = rect(2080 * mm, 0, 2120 * mm, 200 * mm);
    geometry.convex_heights  = {0};
    geometry.box_heights     = {level_height};
    geometry.extruder_slices = {{0, {square(Point(0, 0), 20 * mm)}}, {level_height, {square(Point(0, 0), 20 * mm)}}};
    SolverConfiguration configuration(geometry);
    configuration.optimization_timeout = "0";
    ObjectToPrint object;
    object.id = 1;
    object.total_height = 10 * mm;
    object.pgns_at_height.emplace_back(0, square(Point(1000 * mm, 30 * mm + 70000), 5 * mm));
    object.pgns_at_height.emplace_back(level_height, square(Point(1200 * mm, 50 * mm), 5 * mm));
    const auto plates = schedule_ObjectsForSequentialPrint(configuration, geometry, {object});
    const ScheduledObject& s = plates.at(0).scheduled_objects.at(0);
    printf("arrange: object origin at (%d, %d)\n", s.x, s.y);
    try {
        const auto conflict = check_ScheduledObjectsForSequentialConflict(configuration, geometry, {object}, plates);
        printf("check of that schedule: %s\n", conflict ? "conflict" : "no conflict");
    } catch (const ObjectOutOfRangeException& e) {
        printf("check of that schedule: ObjectOutOfRangeException id %d\n", e.object_id);
    }
}
