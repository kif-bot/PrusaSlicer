

// Probe for review round 3 of #709: an object close to an end of coord_t (public interface only).
TEST_CASE("Probe 709 r3", "[probe709r3]")
{
    const coord_t mm  = 1000000;
    const auto rect = [&](const coord_t x0, const coord_t y0, const coord_t x1, const coord_t y1)
    { return Slic3r::Polygon{Point(x0, y0), Point(x1, y0), Point(x1, y1), Point(x0, y1)}; };
    const auto object = [&](const int id, const Slic3r::Polygon& polygon)
    { ObjectToPrint o; o.id = id; o.total_height = 10 * mm; o.pgns_at_height.emplace_back(0, polygon); return o; };
    PrinterGeometry geometry;
    geometry.plate           = rect(25 * mm, 5 * mm, 225 * mm, 205 * mm);
    geometry.convex_heights  = {0};
    geometry.extruder_slices = {{0, {rect(-20 * mm, -20 * mm, 20 * mm, 20 * mm)}}};
    const SolverConfiguration configuration(geometry);
    const ObjectToPrint small = object(2, rect(-2 * mm, -2 * mm, 2 * mm, 2 * mm));
    for (const int64_t side : {int64_t{1}, int64_t{-1}}) {
        const coord_t low  = coord_t(side > 0 ? 2147430000 : -2147480000);
        const coord_t high = coord_t(side > 0 ? 2147480000 : -2147430000);
        const int64_t shift = side * 2147500000;
        const ObjectToPrint near_end  = object(1, rect(low, -5 * mm, high, 5 * mm));
        const ObjectToPrint reference = object(1, rect(coord_t(low - shift), -5 * mm, coord_t(high - shift), 5 * mm));
        printf("side %+d: strip x %d..%d, center rounded to the step %lld (beyond coord_t), reference strip x %d..%d\n",
               int(side), low, high, (long long) shift, coord_t(low - shift), coord_t(high - shift));
        const Point base(coord_t(side * 125 * mm), 105 * mm);
        for (const Point& offset : {Point(0, 0), Point(10 * mm, 0), Point(0, 30 * mm), Point(80 * mm, 80 * mm)}) {
            const auto conflict = [&](const ObjectToPrint& first, const Point& position) -> std::string {
                ScheduledPlate plate;
                plate.scheduled_objects.emplace_back(1, position.x(), position.y());
                plate.scheduled_objects.emplace_back(2, base.x() + offset.x(), base.y() + offset.y());
                try {
                    const auto c = check_ScheduledObjectsForSequentialConflict(configuration, geometry, {first, small}, {plate});
                    return c ? "conflict" : "clear";
                } catch (const ObjectOutOfRangeException& e) { return "ObjectOutOfRangeException id " + std::to_string(e.object_id);
                } catch (const std::exception& e) { return std::string("exception ") + e.what(); }
            };
            printf("  check, small at offset (%d, %d) mm: far object %s, reference %s\n", offset.x() / mm, offset.y() / mm,
                   conflict(near_end, Point(coord_t(base.x() - shift), base.y())).c_str(), conflict(reference, base).c_str());
        }
        const auto arrange = [&](const ObjectToPrint& o) -> std::string {
            try {
                const auto plates = schedule_ObjectsForSequentialPrint(configuration, geometry, {o});
                const ScheduledObject& s = plates.at(0).scheduled_objects.at(0);
                return "placed at (" + std::to_string(s.x) + ", " + std::to_string(s.y) + ")";
            } catch (const ObjectOutOfRangeException& e) { return "ObjectOutOfRangeException id " + std::to_string(e.object_id);
            } catch (const std::exception& e) { return std::string("exception ") + e.what(); }
        };
        const std::string r = arrange(reference);
        printf("  arrange: reference %s; far object %s (expected: the reference x minus %lld, when that fits coord_t)\n",
               r.c_str(), arrange(near_end).c_str(), (long long) shift);
    }
}
