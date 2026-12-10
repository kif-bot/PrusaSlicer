
TEST_CASE_METHOD(
    ResourcesFixture,
    "Sequential check of an object close to the range keeps its verdicts",
    "[SequentialPrint]"
)
{
    // A 10 mm square whose mesh lies 1021.03 to 1031.03 mm from its origin, off the 0.1 mm grid of
    // the solver. With the CORE One nozzle slice (at most 37 mm) its zone stays within the range of
    // the 32-bit Clipper, so the check takes it where it is, as the base did. A small square printed
    // after it, swept in steps of 0.05 mm away from it on each side, finds the same positions where
    // the verdict changes as on the base.
    const TestConfig config = printer("COREONE");
    const std::vector<Vec2d> boundary{
        {1021.03, -4.97}, {1031.03, -4.97}, {1031.03, 5.03}, {1021.03, 5.03}
    };
    // On the bed at X 120..130, Y 105..115.
    const Vec2d position{125. - 1026.03, 110. - 0.03};
    const auto conflicts = [&](const Vec2d& small_position)
    {
        Domain::Model model;
        add_prism(model, "boundary", boundary, position);
        add_prism(model, "small", square_mm(2.5), small_position);
        return check_sequential_conflict(model, config.get_view()).has_value();
    };
    // The first position, going away from the square, from which there is no conflict.
    const auto first_free = [&](const Vec2d& start, const Vec2d& step)
    {
        REQUIRE(conflicts(start));
        for (int i = 1; i <= 2000; ++i) {
            if (!conflicts(start + i * step)) {
                return i;
            }
        }
        return -1;
    };
    const int right = first_free(Vec2d{133., 110.}, Vec2d{0.05, 0.});
    const int left  = first_free(Vec2d{117., 110.}, Vec2d{-0.05, 0.});
    const int up    = first_free(Vec2d{125., 118.}, Vec2d{0., 0.05});
    const int down  = first_free(Vec2d{125., 102.}, Vec2d{0., -0.05});
    WARN("first free step right " << right << ", left " << left << ", up " << up << ", down " << down);
    CHECK(right == 530);
    CHECK(left == 651);
    CHECK(up == 370);
    CHECK(down == 729);
}
