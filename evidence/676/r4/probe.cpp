

// Probe for review round 4 of #709 (public interface only).
TEST_CASE("Probe 709 r4", "[probe709r4]")
{
    const coord_t mm  = 1000000;
    const auto rect = [&](const coord_t x0, const coord_t y0, const coord_t x1, const coord_t y1)
    { return Slic3r::Polygon{Point(x0, y0), Point(x1, y0), Point(x1, y1), Point(x0, y1)}; };
    const auto square = [&](const Point& c, const coord_t h) { return rect(c.x() - h, c.y() - h, c.x() + h, c.y() + h); };
    // Finding 2: a plate at X 2080..2120 mm; an object whose level at the nozzle is centred at
    // X 1000 mm and whose later level is centred at X 1200 mm, moved by 1100 mm.
    {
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
        try {
            const auto plates = schedule_ObjectsForSequentialPrint(configuration, geometry, {object});
            const ScheduledObject& s = plates.at(0).scheduled_objects.at(0);
            printf("finding 2: arrange placed the object origin at (%d, %d); its first level then spans X %lld..%lld (plate 2080000000..2120000000)\n",
                   s.x, s.y, (long long) (995LL * mm + s.x), (long long) (1005LL * mm + s.x));
        } catch (const ObjectOutOfRangeException& e) {
            printf("finding 2: arrange threw ObjectOutOfRangeException id %d\n", e.object_id);
        } catch (const std::exception& e) {
            printf("finding 2: arrange threw %s\n", e.what());
        }
    }
    // Finding 5: a polygon spanning coord_t, through the check, with and without decimation.
    {
        PrinterGeometry geometry;
        geometry.plate           = rect(25 * mm, 5 * mm, 225 * mm, 205 * mm);
        geometry.convex_heights  = {0};
        geometry.extruder_slices = {{0, {square(Point(0, 0), 20 * mm)}}};
        ObjectToPrint small;
        small.id = 2; small.total_height = 10 * mm; small.pgns_at_height.emplace_back(0, square(Point(0, 0), 2 * mm));
        ObjectToPrint spanning;
        spanning.id = 5; spanning.total_height = 10 * mm;
        spanning.pgns_at_height.emplace_back(0, rect(std::numeric_limits<coord_t>::min(), 0, 2147383648, 10 * mm));
        for (const bool decimation : {true, false}) {
            SolverConfiguration configuration(geometry);
            if (!decimation) configuration.decimation_precision = SEQ_DECIMATION_PRECISION_UNDEFINED;
            std::string outcome;
            try {
                check_ScheduledObjectsForSequentialConflict(configuration, geometry, {small, spanning}, {});
                outcome = "no exception";
            } catch (const ObjectOutOfRangeException& e) { outcome = "ObjectOutOfRangeException id " + std::to_string(e.object_id);
            } catch (const ObjectTooLargeException& e) { outcome = std::string("ObjectTooLargeException: ") + e.what();
            } catch (const std::exception& e) { outcome = std::string("exception ") + e.what(); }
            printf("finding 5: check of the spanning polygon, decimation %s: %s\n", decimation ? "on" : "off", outcome.c_str());
        }
    }
}
