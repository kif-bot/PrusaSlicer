#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/libpgcode/LineContextCollector.hpp"
#include "Slic3r/Biz/libpgcode/LineView.hpp"

#include <memory>
#include <string>
#include <vector>

using namespace Slic3r::Biz::libpgcode;

namespace {

// A view of lines "L0\n" .. "L<n-1>\n", line i has a context with layer == i.
LineView make_view(const int count)
{
    std::string text;
    auto table = std::make_shared<LineContextTable>();
    std::vector<uint32_t> ids;
    for (int i = 0; i < count; ++i) {
        text += "L" + std::to_string(i) + "\n";
        LineContext context;
        context.layer = i;
        ids.emplace_back(table->intern(context));
    }
    LineView view(std::move(text));
    view.set_contexts(std::move(table), std::move(ids));
    return view;
}

std::vector<std::string> lines(const LineView& view)
{
    std::vector<std::string> out;
    for (const std::string_view line : view)
        out.emplace_back(line);
    return out;
}

std::vector<int> layers(const LineView& view)
{
    std::vector<int> out;
    for (size_t i = 0; i < view.size(); ++i)
        out.emplace_back(view.context(i).layer);
    return out;
}

} // namespace

TEST_CASE("LineView without contexts returns the unknown context", "[LineContext]")
{
    const LineView view(std::string("G1 X1\nG1 X2\n"));
    CHECK(!view.has_contexts());
    CHECK(view.context(1) == unknown_line_context());
    CHECK(view.objects().empty());
}

TEST_CASE("LineView rejects contexts not matching its lines", "[LineContext]")
{
    LineView view(std::string("G1 X1\nG1 X2\n"));
    auto table        = std::make_shared<LineContextTable>();
    const uint32_t id = table->intern(LineContext{});
    CHECK_THROWS(view.set_contexts(table, std::vector<uint32_t>{id}));
    CHECK_THROWS(view.set_contexts(table, std::vector<uint32_t>{id, id + 1}));
    CHECK(!view.has_contexts());
}

TEST_CASE("Edits propagate line contexts", "[LineContext]")
{
    LineView view = make_view(6);
    view.apply_edits({
        {EditingType::Insertion, 0, {"I0a\n", "I0b\n"}},
        {EditingType::Replacement, 1, {"R1a\n", "R1b\n"}},
        {EditingType::Insertion, 2, {"I2\n"}},
        {EditingType::Deletion, 3, {}},
        {EditingType::Replacement, 4, {"R4\n"}},
    });

    CHECK(
        lines(view)
        == std::vector<
            std::string>{"I0a\n", "I0b\n", "L0\n", "R1a\n", "R1b\n", "I2\n", "L2\n", "R4\n", "L5\n"}
    );
    // Inserted lines inherit the context of the line they are inserted at,
    // replacing lines keep the context of the replaced line.
    CHECK(layers(view) == std::vector<int>{0, 0, 0, 1, 1, 2, 2, 4, 5});
    CHECK(view.context_ids().size() == view.size());
}

TEST_CASE("The last line can be replaced", "[LineContext]")
{
    SECTION("by a shorter line")
    {
        LineView view = make_view(3);
        view.apply_edits({{EditingType::Replacement, 2, {"R\n"}}});
        CHECK(lines(view) == std::vector<std::string>{"L0\n", "L1\n", "R\n"});
        CHECK(view.str() == "L0\nL1\nR\n");
        CHECK(layers(view) == std::vector<int>{0, 1, 2});
    }
    SECTION("by longer lines, with other edits")
    {
        LineView view = make_view(3);
        view.apply_edits({
            {EditingType::Replacement, 0, {"R0 longer\n"}},
            {EditingType::Replacement, 2, {"R2 longer\n", "R2 second\n"}},
        });
        CHECK(
            lines(view)
            == std::vector<std::string>{"R0 longer\n", "L1\n", "R2 longer\n", "R2 second\n"}
        );
        CHECK(view.str() == "R0 longer\nL1\nR2 longer\nR2 second\n");
        CHECK(layers(view) == std::vector<int>{0, 1, 2, 2});
    }
}

TEST_CASE("New lines which are not moves get the move kind Other", "[LineContext]")
{
    std::string text = "G1 X1 E1\nG1 X2 E2\nG1 X3\n";
    auto table       = std::make_shared<LineContextTable>();
    LineContext extrude;
    extrude.layer      = 3;
    extrude.kind       = MoveKind::Extrude;
    LineContext travel = extrude;
    travel.kind        = MoveKind::Travel;
    const uint32_t e   = table->intern(extrude);
    const uint32_t t   = table->intern(travel);
    const auto shared  = std::shared_ptr<const LineContextTable>(table);
    LineView view(std::move(text));
    view.set_contexts(shared, std::vector<uint32_t>{e, e, t});

    view.apply_edits({
        {EditingType::Insertion, 1, {"M73 P10 R2\n", "G1 X5 E5\n", "N5 G1 X6 E6*12\n"}},
        {EditingType::Replacement, 2, {"; replaced\n"}},
    });

    CHECK(
        lines(view)
        == std::vector<std::string>{
            "G1 X1 E1\n",
            "M73 P10 R2\n",
            "G1 X5 E5\n",
            "N5 G1 X6 E6*12\n",
            "G1 X2 E2\n",
            "; replaced\n"
        }
    );
    std::vector<MoveKind> kinds;
    for (size_t i = 0; i < view.size(); ++i)
        kinds.emplace_back(view.context(i).kind);
    // A new move keeps the inherited kind, its kind depends on the state of the preceding lines. The
    // G-code processor does not read a numbered line as a move.
    CHECK(
        kinds
        == std::vector<MoveKind>{
            MoveKind::Extrude,
            MoveKind::Other,
            MoveKind::Extrude,
            MoveKind::Other,
            MoveKind::Extrude,
            MoveKind::Other,
        }
    );
    // The other fields are inherited.
    for (size_t i = 0; i < view.size(); ++i)
        CHECK(view.context(i).layer == 3);
    // The shared table is not modified.
    CHECK(shared->size() == 2);
}

TEST_CASE("Move commands are the ones the G-code processor reads", "[LineContext]")
{
    CHECK(is_move_command("G1 X1"));
    CHECK(is_move_command("  G3 X1 Y1 I1 J0\n"));
    CHECK(is_move_command("G0;comment"));
    CHECK(is_move_command("g2 x1 y1 i1 j0"));
    // The command is the first word.
    CHECK(!is_move_command("G0X1"));
    CHECK(!is_move_command("N12 G3 X1 Y1 I1 J0*55"));
    CHECK(!is_move_command("G28"));
    CHECK(!is_move_command("G10"));
    CHECK(!is_move_command("G1.1"));
    CHECK(!is_move_command("M73 P1"));
    CHECK(!is_move_command("; G1 X1"));
    CHECK(!is_move_command("(G1 X1)"));
    CHECK(!is_move_command(""));
}

TEST_CASE("Edits on a view without contexts keep it without contexts", "[LineContext]")
{
    LineView view(std::string("A\nB\n"));
    view.apply_edits({{EditingType::Insertion, 1, {"X\n"}}});
    CHECK(lines(view) == std::vector<std::string>{"A\n", "X\n", "B\n"});
    CHECK(!view.has_contexts());
}

TEST_CASE("Pushed lines inherit the last context", "[LineContext]")
{
    LineView view = make_view(2);
    view.push_lines("P\nQ\n");
    CHECK(layers(view) == std::vector<int>{0, 1, 1, 1});
}

TEST_CASE("Slicing and appending keep line contexts", "[LineContext]")
{
    LineView view = make_view(5);
    view.set_objects(ObjectTable{ObjectInfo{2, "box", 1, {}}});

    const LineView middle = view.slice(1, 4);
    CHECK(lines(middle) == std::vector<std::string>{"L1\n", "L2\n", "L3\n"});
    CHECK(layers(middle) == std::vector<int>{1, 2, 3});
    CHECK(middle.context_table() == view.context_table());
    CHECK(middle.objects() == view.objects());
    CHECK(view.slice(2, 2).empty());
    CHECK_THROWS(view.slice(3, 6));

    // Same table: ids are shared.
    LineView joined = view.slice(0, 1);
    joined.append(view.slice(4, 5));
    CHECK(lines(joined) == std::vector<std::string>{"L0\n", "L4\n"});
    CHECK(layers(joined) == std::vector<int>{0, 4});
    CHECK(joined.context_table() == view.context_table());

    // Different tables are merged, lines without contexts get the unknown context.
    LineView other = make_view(2);
    LineView plain(std::string("X\n"));
    joined.append(other);
    joined.append(plain);
    CHECK(lines(joined) == std::vector<std::string>{"L0\n", "L4\n", "L0\n", "L1\n", "X\n"});
    CHECK(layers(joined) == std::vector<int>{0, 4, 0, 1, -1});
    CHECK(joined.context(4) == unknown_line_context());

    LineView from_plain(std::string("Y\n"));
    from_plain.append(view.slice(3, 4));
    CHECK(layers(from_plain) == std::vector<int>{-1, 3});
    CHECK(from_plain.objects() == view.objects());
}

// A view of one line per object index, sharing one context table.
static LineView make_object_view(const std::vector<int32_t>& objects, ObjectTable table)
{
    std::string text;
    auto contexts = std::make_shared<LineContextTable>();
    std::vector<uint32_t> ids;
    for (const int32_t object : objects) {
        text += "O" + std::to_string(object) + "\n";
        LineContext context;
        context.object = object;
        ids.emplace_back(contexts->intern(context));
    }
    LineView view(std::move(text));
    view.set_contexts(std::move(contexts), std::move(ids));
    view.set_objects(std::move(table));
    return view;
}

static std::vector<std::string> object_names(const LineView& view)
{
    std::vector<std::string> out;
    for (size_t i = 0; i < view.size(); ++i) {
        const int32_t object = view.context(i).object;
        out.emplace_back(object < 0 ? "-" : view.objects().at(size_t(object)).name);
    }
    return out;
}

TEST_CASE("Appending a view with another object table remaps the object indices", "[LineContext]")
{
    const ObjectInfo a{0, "A", 0, {}};
    const ObjectInfo b{1, "B", 0, {}};
    const ObjectInfo c{2, "C", 0, {}};

    SECTION("Objects missing in the table are appended")
    {
        LineView view = make_object_view({0, -1}, ObjectTable{a});
        view.append(make_object_view({0, 1, -1}, ObjectTable{b, c}));
        CHECK(view.objects() == ObjectTable{a, b, c});
        CHECK(object_names(view) == std::vector<std::string>{"A", "-", "B", "C", "-"});
    }

    SECTION("Objects present in the table are reused")
    {
        LineView view = make_object_view({0, 1}, ObjectTable{a, b});
        view.append(make_object_view({0, 1}, ObjectTable{b, a}));
        CHECK(view.objects() == ObjectTable{a, b});
        CHECK(object_names(view) == std::vector<std::string>{"A", "B", "B", "A"});
    }

    SECTION("A shared context table is remapped as well")
    {
        LineView view  = make_object_view({0, 1}, ObjectTable{a, b});
        LineView other = view.slice(0, 2);
        other.set_objects(ObjectTable{c, a});
        view.append(other);
        CHECK(view.objects() == ObjectTable{a, b, c});
        CHECK(object_names(view) == std::vector<std::string>{"A", "B", "C", "A"});
    }

    SECTION("Equal object tables keep the indices")
    {
        LineView view = make_object_view({0, 1}, ObjectTable{a, b});
        view.append(make_object_view({1, 0}, ObjectTable{a, b}));
        CHECK(view.objects() == ObjectTable{a, b});
        CHECK(object_names(view) == std::vector<std::string>{"A", "B", "B", "A"});
    }

    SECTION("An empty view takes the object table of the appended view")
    {
        LineView view = make_object_view({0}, ObjectTable{a}).slice(0, 0);
        view.append(make_object_view({0}, ObjectTable{b}));
        CHECK(view.objects() == ObjectTable{b});
        CHECK(object_names(view) == std::vector<std::string>{"B"});
    }
}

TEST_CASE("Clearing a view drops its contexts", "[LineContext]")
{
    LineView view = make_view(3);
    view.clear();
    CHECK(view.empty());
    CHECK(!view.has_contexts());
    view.push_lines("A\n");
    CHECK(!view.has_contexts());
}
