
TEST_CASE("DIAG side regions", "[.diag]")
{
    const auto run = [](const char* name, const TestConfig& config, const PaintedBox& box) {
        slice_painted_box(config, box, [&](const PrintObject& object) {
            std::printf("== %s, %zu layers\n", name, object.layers().size());
            for (size_t layer_idx = 0; layer_idx < object.layers().size(); ++layer_idx) {
                const Layer& layer = *object.layers()[layer_idx];
                const auto id = [&layer](const Point& p) -> std::string {
                    const LayerRegion* r = region_at(layer, p);
                    if (r == nullptr) return "-";
                    for (size_t i = 0; i < layer.regions().size(); ++i)
                        if (layer.regions()[i] == r)
                            return std::to_string(i) + "/e" + std::to_string(r->region().config().get<int>("perimeter_extruder"))
                                + (r->perimeters().empty() ? "" : "w");
                    return "?";
                };
                const Point center{Biz::Algorithms::BoundingBox::center(get_extents(layer.lslices))};
                std::printf("L%02zu c=%s R=%s L=%s B=%s F=%s nreg=%zu\n", layer_idx, id(center).c_str(),
                    id(point_inside(layer, Side::Right)).c_str(), id(point_inside(layer, Side::Left)).c_str(),
                    id(point_inside(layer, Side::Back)).c_str(), id(point_inside(layer, Side::Front)).c_str(), layer.regions().size());
            }
        });
    };
    const TestConfig two = virtual_extruders_config(2, {virtual_extruder(3, {{1, 0.5}, {2, 0.5}}), virtual_extruder(4, {{1, 1.0}})});
    run("R2", two, PaintedBox{{{Side::Right, PaintState::Extruder2}}});
    run("R2 B2", two, PaintedBox{{{Side::Right, PaintState::Extruder2}, {Side::Back, PaintState::Extruder2}}});
    run("R2 F2 B2", two, PaintedBox{{{Side::Right, PaintState::Extruder2}, {Side::Front, PaintState::Extruder2}, {Side::Back, PaintState::Extruder2}}});
    run("R3 F4 B2 (head: virtual)", two, PaintedBox{{{Side::Right, PaintState::Extruder3}, {Side::Front, PaintState::Extruder4}, {Side::Back, PaintState::Extruder2}}});
    run("R2 L2", two, PaintedBox{{{Side::Right, PaintState::Extruder2}, {Side::Left, PaintState::Extruder2}}});
    const TestConfig three = virtual_extruders_config(3, {});
    run("R2 F3 B3 (3 tools)", three, PaintedBox{{{Side::Right, PaintState::Extruder2}, {Side::Front, PaintState::Extruder3}, {Side::Back, PaintState::Extruder3}}});
    run("R2 F3 (3 tools)", three, PaintedBox{{{Side::Right, PaintState::Extruder2}, {Side::Front, PaintState::Extruder3}}});
}
