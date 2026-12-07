#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <Slic3r/App/DialogNavigation.hpp>
#include <Slic3r/App/Platform/ImGuiInput.hpp>
#include <Slic3r/App/Yoga/ComboBox.hpp>
#include <Slic3r/App/Yoga/Dialog.hpp>
#include <Slic3r/App/Yoga/InputText.hpp>
#include <Slic3r/App/Yoga/LayoutButton.hpp>
#include <Slic3r/App/Yoga/Menu.hpp>
#include <Slic3r/App/Yoga/MenuItem.hpp>
#include <Slic3r/App/Yoga/Text.hpp>
#include <Slic3r/App/Yoga/Validator.hpp>

#include "YogaComponentFixture.hpp"

#include <imgui_internal.h>

#include <algorithm>
#include <map>
#include <optional>

using namespace Slic3r::App::Yoga;
namespace Platform = Slic3r::App::Platform;
using Catch::Matchers::WithinAbs;

namespace {

struct MemoryGeometryStore : public IDialogGeometryStore
{
    std::optional<DialogGeometry> dialog_geometry(const std::string& name) const override
    {
        const auto it = entries.find(name);
        return it == entries.end() ? std::nullopt : std::optional{it->second};
    }
    void set_dialog_geometry(const std::string& name, const DialogGeometry& geometry) override
    {
        entries[name] = geometry;
    }
    void remove_dialog_geometry(const std::string& name) override { entries.erase(name); }

    std::map<std::string, DialogGeometry> entries;
};

struct TestDialog : public Dialog
{
    explicit TestDialog(const std::string& name) : Dialog(name) {}

    using Dialog::append_tab;
    using Dialog::close_button;
    using Dialog::content;
    using Dialog::header_menu;
    using Dialog::maximize_button;
    using Dialog::pin_button;
    using Dialog::remove_tab;
    using Dialog::set_implicit_size;
    using Dialog::title;
};

struct DialogFixture : public YogaComponentFixture
{
    DialogFixture()
    {
        root.set_dialog_geometry_store(&store);

        anchor = window->emplace_back<Item>();
        anchor->set_position_type(YGPositionTypeAbsolute);
        anchor->set_left(100.f);
        anchor->set_top(100.f);
        anchor->set_width(100.f);
        anchor->set_height(50.f);

        dialog = window->emplace_back<TestDialog>("TestDialog");
        dialog->set_implicit_size(200.f, std::nullopt);
        dialog->content_item()->set_min_width(100.f);
        dialog->content_item()->set_min_height(100.f);
        dialog->attach_to_item(anchor, Position::Right);
    }

    ~DialogFixture() { root.set_dialog_geometry_store(nullptr); }

    Vec2f pos() const
    {
        return {dialog->content_item()->left(), dialog->content_item()->top()};
    }
    Vec2f size() const
    {
        return {dialog->content_item()->width(), dialog->content_item()->height()};
    }
    Vec2f header_point() const { return pos() + Vec2f{size().x() * 0.5f, 20.f}; }
    Vec2f grip_point() const { return pos() + size() - Vec2f{2.f, 2.f}; }

    void open_and_settle()
    {
        dialog->open();
        render();
        render();
    }

    void drag(const Vec2f& from, const Vec2f& delta)
    {
        mouse_move(from.x(), from.y());
        render();
        mouse_down();
        render();
        mouse_move(from.x() + delta.x(), from.y() + delta.y());
        render();
        render();
        mouse_up();
        render();
    }

    static void require_close(const Vec2f& actual, const Vec2f& expected)
    {
        REQUIRE_THAT(actual.x(), WithinAbs(expected.x(), 1.f));
        REQUIRE_THAT(actual.y(), WithinAbs(expected.y(), 1.f));
    }

    void click(const Item* button)
    {
        Vec2f local = Vec2f{button->width(), button->height()} * 0.5f;
        for (const Item* item = button; item != dialog->content_item(); item = item->parent_item()) {
            local += Vec2f{item->left(), item->top()};
        }
        const Vec2f point = pos() + local;
        simulate_click(point.x(), point.y());
        render();
    }

    void set_viewport_size(const Vec2f& size)
    {
        default_size_info.viewport_size_x = size.x();
        default_size_info.viewport_size_y = size.y();
        ImGui::GetIO().DisplaySize        = ImVec2(size.x(), size.y());
        render();
        render();
    }

    /**
     * @return rectangle of the dialog as ImGui rendered it in the last frame
     */
    ImRect rendered_rect() const
    {
        const ImGuiWindow* imgui_window =
            ImGui::FindWindowByName(dialog->content_item()->object_name().c_str());
        REQUIRE(imgui_window);
        return imgui_window->Rect();
    }

    /**
     * @brief Right click on the header of target at point and click the reset item of its menu
     */
    void reset_from_header_menu(TestDialog* target, const Vec2f& point)
    {
        simulate_click(point.x(), point.y(), ImGuiMouseButton_Right);
        render();
        Menu* menu = target->header_menu();
        // opened() asks ImGui from the current ID stack, the menu is inside the dialog window
        REQUIRE(menu->last_frame_opened());
        REQUIRE(menu->menu_item_count() == 1);
        const MenuItem* reset = menu->item_at(0);
        const Vec2f reset_point =
            reset->get_global_pos() + Vec2f{reset->width(), reset->height()} * 0.5f;
        simulate_click(reset_point.x(), reset_point.y());
        render();
        render();
    }

    MemoryGeometryStore store;
    Item* anchor       = nullptr;
    TestDialog* dialog = nullptr;
};

} // namespace

TEST_CASE_METHOD(DialogFixture, "Dialog: tab flex grow fills the top row with a centered label")
{
    TestDialog* tabbed = window->emplace_back<TestDialog>("TabbedDialog");
    tabbed->content_item()->set_width(300.f);
    tabbed->attach_to_center();
    LayoutButton* tab = tabbed->append_tab(std::string{});
    Item* label       = tab->emplace_back<Item>();
    label->set_width(30.f);
    label->set_height(10.f);
    // A single tab is a title, the tab bar needs two
    LayoutButton* second_tab = tabbed->append_tab(std::string{});
    second_tab->emplace_back<Item>()->set_width(30.f);
    tabbed->open();
    render();
    render();
    const float initial_tab_width = tab->width();
    const Item* buttons_area      = tabbed->close_button()->parent_item();
    const float initial_buttons_width = buttons_area->width();
    REQUIRE(initial_tab_width < initial_buttons_width);

    tabbed->set_tab_flex_grow(1);
    render();
    render();
    REQUIRE(tab->width() > initial_tab_width);
    REQUIRE(buttons_area->width() < initial_buttons_width);
    REQUIRE_THAT(
        tab->width() + second_tab->width() + buttons_area->width(),
        WithinAbs(tabbed->content_item()->width(), 1.f)
    );
    REQUIRE_THAT(label->left() + label->width() * 0.5f, WithinAbs(tab->width() * 0.5f, 1.f));
}

TEST_CASE_METHOD(DialogFixture, "Dialog: a single tab is shown as the title")
{
    dialog->set_movable(true);
    LayoutButton* first = dialog->append_tab("First");
    open_and_settle();
    const Text* title = dialog->title();

    // One tab: a left-aligned title in the header, no tab bar, the rest is the drag area
    REQUIRE(title->is_visible());
    REQUIRE_FALSE(first->is_visible());
    REQUIRE(title->text() == "First");
    REQUIRE(title->font_type() == Slic3r::App::Render::ImguiFontType::SemiBold);
    REQUIRE_THAT(title->get_global_pos().x() - pos().x(), WithinAbs(10.f, 1.f));
    REQUIRE(title->width() > 10.f);
    const Item* header = dialog->close_button()->parent_item();
    REQUIRE_THAT(header->get_global_pos().x(), WithinAbs(pos().x(), 1.f));
    REQUIRE_THAT(header->width(), WithinAbs(size().x(), 1.f));
    // Vertically centered in the header, the drag area starts right of it
    const Vec2f header_center = header->get_global_pos() + Vec2f{0.f, header->height() * 0.5f};
    REQUIRE_THAT(
        title->get_global_pos().y() + title->height() * 0.5f,
        WithinAbs(header_center.y(), 1.f)
    );
    const Item* handle = dialog->close_button()->parent_item()->get_item(1);
    REQUIRE(handle->get_global_pos().x() >= title->get_global_pos().x() + title->width() + 9.f);

    // Not a control: a click on the title changes nothing, a drag next to it moves the dialog
    const Vec2f title_point = title->get_global_pos() + Vec2f{2.f, title->height() * 0.5f};
    simulate_click(title_point.x(), title_point.y());
    render();
    REQUIRE(first->checked());
    REQUIRE_FALSE(dialog->detached());
    const Vec2f initial = pos();
    drag(
        title->get_global_pos() + Vec2f{title->width() + 20.f, title->height() * 0.5f},
        {30.f, 20.f}
    );
    require_close(pos(), initial + Vec2f{30.f, 20.f});

    // The title follows the tab label
    first->set_label("Renamed");
    render();
    render();
    REQUIRE(title->text() == "Renamed");

    // Two tabs: the tab bar, no title
    LayoutButton* second = dialog->append_tab("Second");
    render();
    render();
    REQUIRE_FALSE(title->is_visible());
    REQUIRE(first->is_visible());
    REQUIRE(second->is_visible());
    REQUIRE(header->get_global_pos().x() > pos().x() + first->width() - 1.f);

    // Back to one tab
    dialog->remove_tab(1);
    render();
    render();
    REQUIRE(title->is_visible());
    REQUIRE(title->text() == "Renamed");
}

TEST_CASE_METHOD(DialogFixture, "Dialog: header drag detaches until closed")
{
    dialog->set_movable(true);
    open_and_settle();
    const Vec2f initial = pos();

    drag(header_point(), {50.f, 30.f});
    require_close(pos(), initial + Vec2f{50.f, 30.f});
    REQUIRE(dialog->detached());

    anchor->set_left(300.f);
    render();
    render();
    require_close(pos(), initial + Vec2f{50.f, 30.f});

    dialog->close();
    render();
    open_and_settle();
    REQUIRE_FALSE(dialog->detached());
    require_close(pos(), initial + Vec2f{200.f, 0.f});
}

TEST_CASE_METHOD(DialogFixture, "Dialog: header drag area shows a move cursor")
{
    open_and_settle();
    mouse_move(header_point().x(), header_point().y());
    render();
    render();
    REQUIRE(ImGui::GetMouseCursor() == ImGuiMouseCursor_Arrow);

    dialog->set_resizable(true);
    render();
    render();
    mouse_move(header_point().x(), header_point().y());
    render();
    render();
    REQUIRE(ImGui::GetMouseCursor() == ImGuiMouseCursor_ResizeAll);

    click(dialog->maximize_button());
    mouse_move(header_point().x(), header_point().y());
    render();
    render();
    REQUIRE(dialog->maximized());
    REQUIRE(ImGui::GetMouseCursor() == ImGuiMouseCursor_Arrow);
}

TEST_CASE_METHOD(DialogFixture, "Dialog: corner resize respects min and max size")
{
    dialog->set_resizable(true);
    dialog->content_item()->set_max_width(300.f);
    dialog->content_item()->set_max_height(300.f);
    open_and_settle();

    drag(grip_point(), {500.f, 500.f});
    require_close(size(), {300.f, 300.f});
    REQUIRE(dialog->detached());

    drag(grip_point(), {-500.f, -500.f});
    require_close(size(), {100.f, 100.f});
}

TEST_CASE_METHOD(DialogFixture, "Dialog: grip double click does not auto-fit the window")
{
    dialog->set_resizable(true);
    dialog->content_item()->set_max_width(400.f);
    dialog->content_item()->set_max_height(400.f);
    open_and_settle();
    const Vec2f initial_size = size();

    drag(grip_point(), {100.f, 100.f});
    const Vec2f enlarged = size();
    require_close(enlarged, initial_size + Vec2f{100.f, 100.f});

    const ImGuiWindow* imgui_window =
        ImGui::FindWindowByName(dialog->content_item()->object_name().c_str());
    REQUIRE(imgui_window != nullptr);

    const Vec2f grip = grip_point();
    mouse_move(grip.x(), grip.y());
    render();
    for (int i = 0; i < 2; ++i) {
        mouse_down();
        render();
        require_close({imgui_window->Size.x, imgui_window->Size.y}, enlarged);
        mouse_up();
        render();
    }
    render();
    require_close(size(), enlarged);
}

TEST_CASE_METHOD(DialogFixture, "Dialog: resize stops at the viewport edge without moving")
{
    dialog->attach_to_center();
    dialog->set_resizable(true);
    dialog->content_item()->set_max_width(5000.f);
    dialog->content_item()->set_max_height(5000.f);
    open_and_settle();
    const Vec2f initial_pos = pos();

    drag(grip_point(), {2000.f, 2000.f});
    require_close(pos(), initial_pos);
    require_close(size(), {1280.f - initial_pos.x(), 720.f - initial_pos.y()});

    const Vec2f bottom_left = pos() + Vec2f{2.f, size().y() - 2.f};
    drag(bottom_left, {-2000.f, 0.f});
    REQUIRE_THAT(pos().x(), WithinAbs(0.f, 1.f));
    require_close(pos() + size(), {1280.f, 720.f});
}

TEST_CASE_METHOD(DialogFixture, "Dialog: header double click toggles maximize")
{
    dialog->set_resizable(true);
    open_and_settle();
    const Vec2f initial_pos  = pos();
    const Vec2f initial_size = size();

    const auto double_click = [this](const Vec2f& point) {
        mouse_move(point.x(), point.y());
        render();
        for (int i = 0; i < 2; ++i) {
            mouse_down();
            render();
            mouse_up();
            render();
        }
        render();
    };

    double_click(header_point());
    REQUIRE(dialog->maximized());
    require_close(size(), {1280.f, 720.f});

    double_click(header_point());
    REQUIRE_FALSE(dialog->maximized());
    require_close(pos(), initial_pos);
    require_close(size(), initial_size);
}

TEST_CASE_METHOD(DialogFixture, "Dialog: maximize fills the viewport and restores")
{
    dialog->set_resizable(true);
    open_and_settle();
    const Vec2f initial_pos  = pos();
    const Vec2f initial_size = size();

    click(dialog->maximize_button());
    REQUIRE(dialog->maximized());
    require_close(pos(), {0.f, 0.f});
    require_close(size(), {1280.f, 720.f});

    click(dialog->maximize_button());
    REQUIRE_FALSE(dialog->maximized());
    require_close(pos(), initial_pos);
    require_close(size(), initial_size);
}

TEST_CASE_METHOD(DialogFixture, "Dialog: maximize fills the work area with a margin and follows it")
{
    WorkArea area{{300.f, 50.f}, {700.f, 600.f}};
    root.set_work_area_function([&area] { return std::optional{area}; });
    dialog->set_resizable(true);
    open_and_settle();
    const Vec2f initial_pos  = pos();
    const Vec2f initial_size = size();

    EvaluatedUnit margin{10_fpx};
    margin.evaluate(default_size_info);
    REQUIRE(margin.result > 0.f);

    click(dialog->maximize_button());
    REQUIRE(dialog->maximized());
    require_close(pos(), area.pos + Vec2f{margin.result, margin.result});
    require_close(size(), area.size - Vec2f{2.f * margin.result, 2.f * margin.result});

    // A side panel collapses: the work area grows and the maximized dialog follows
    area = WorkArea{{0.f, 50.f}, {1000.f, 600.f}};
    render();
    render();
    require_close(pos(), area.pos + Vec2f{margin.result, margin.result});
    require_close(size(), area.size - Vec2f{2.f * margin.result, 2.f * margin.result});

    click(dialog->maximize_button());
    REQUIRE_FALSE(dialog->maximized());
    require_close(pos(), initial_pos);
    require_close(size(), initial_size);
    root.set_work_area_function(nullptr);
}

TEST_CASE_METHOD(DialogFixture, "Dialog: maximize into a work area smaller than the minimum size")
{
    // Near the right viewport edge: the minimum size would push the dialog out of the viewport
    const WorkArea area{{900.f, 50.f}, {300.f, 250.f}};
    root.set_work_area_function([&area] { return std::optional{area}; });
    dialog->set_resizable(true);
    dialog->content_item()->set_min_width(600.f);
    dialog->content_item()->set_min_height(400.f);
    open_and_settle();

    click(dialog->maximize_button());
    REQUIRE(dialog->maximized());
    render();
    render();
    const ImRect rect = rendered_rect();
    REQUIRE(rect.Min.x >= area.pos.x());
    REQUIRE(rect.Min.y >= area.pos.y());
    REQUIRE(rect.Max.x <= area.pos.x() + area.size.x() + 0.5f);
    REQUIRE(rect.Max.y <= area.pos.y() + area.size.y() + 0.5f);

    // Settled: no further frames are requested while idle
    render_requests = 0;
    render();
    render();
    REQUIRE(render_requests == 0);

    // Restored: the minimum size applies again
    click(dialog->maximize_button());
    REQUIRE_FALSE(dialog->maximized());
    REQUIRE(size().x() >= 600.f);
    REQUIRE(size().y() >= 400.f);
    root.set_work_area_function(nullptr);
}

TEST_CASE_METHOD(DialogFixture, "Dialog: maximized at a fractional scale requests no frames while idle")
{
    // 125 % display scale and a work area starting between pixels, e.g. after a 5 px padding
    // and a 300 px wide left column; the maximized position and the position the popup keeps
    // inside the viewport have to agree, or each frame would request another one
    const float scale_factor = Object::scale_factor();
    Object::set_scale_factor(1.25f);
    const WorkArea area{{304.8f, 45.f}, {700.3f, 600.f}};
    root.set_work_area_function([&area] { return std::optional{area}; });
    dialog->set_resizable(true);
    dialog->content_item()->set_min_width(200.f);
    dialog->content_item()->set_min_height(150.f);
    open_and_settle();

    click(dialog->maximize_button());
    REQUIRE(dialog->maximized());
    render();
    render();
    const ImRect rect = rendered_rect();
    REQUIRE(rect.Min.x >= area.pos.x());
    REQUIRE(rect.Max.x <= area.pos.x() + area.size.x() + 0.5f);

    render_requests = 0;
    for (int i = 0; i < 3; ++i) {
        render();
    }
    REQUIRE(render_requests == 0);

    root.set_work_area_function(nullptr);
    Object::set_scale_factor(scale_factor);
}

TEST_CASE_METHOD(DialogFixture, "Dialog: a temporarily smaller viewport keeps the position")
{
    dialog->set_movable(true);
    dialog->set_pinnable(true);
    open_and_settle();
    drag(header_point(), {300.f, 250.f});
    click(dialog->pin_button());
    const Vec2f placed      = pos();
    const Vec2f placed_size = size();
    REQUIRE(placed.y() + placed_size.y() > 350.f);

    const auto set_viewport_height = [this](float height) { set_viewport_size({1280.f, height}); };
    set_viewport_height(350.f);
    REQUIRE(pos().y() < placed.y());
    REQUIRE(pos().y() + size().y() <= 351.f);

    set_viewport_height(720.f);
    require_close(pos(), placed);
    require_close({store.entries["TestDialog"].left, store.entries["TestDialog"].top}, placed);

    // Moved while clamped: the new position is the user position
    set_viewport_height(350.f);
    drag(header_point(), {-20.f, -10.f});
    const Vec2f moved = pos();
    set_viewport_height(720.f);
    require_close(pos(), moved);
}

TEST_CASE_METHOD(DialogFixture, "Dialog: a drag past the viewport edge keeps the shown position")
{
    dialog->set_movable(true);
    open_and_settle();
    drag(header_point(), {2000.f, 0.f});
    const Vec2f shown = pos();
    REQUIRE_THAT(shown.x() + size().x(), WithinAbs(1280.f, 1.f));

    set_viewport_size({1600.f, 720.f});
    require_close(pos(), shown);
    set_viewport_size({1280.f, 720.f});
}

TEST_CASE_METHOD(
    DialogFixture,
    "Dialog: a smaller viewport at fractional scaling keeps the position"
)
{
    const float scale_factor = Object::scale_factor();
    Object::set_scale_factor(1.25f);
    dialog->set_movable(true);
    open_and_settle();
    drag(header_point(), {300.f, 251.f});
    const Vec2f placed = pos();

    for (const float height : {350.3f, 349.7f, 351.f}) {
        set_viewport_size({1280.f, height});
        REQUIRE(pos().y() < placed.y());
        set_viewport_size({1280.f, 720.f});
        require_close(pos(), placed);
    }
    Object::set_scale_factor(scale_factor);
}

TEST_CASE_METHOD(DialogFixture, "Dialog: maximize or pin while shifted by a smaller viewport")
{
    dialog->set_movable(true);
    dialog->set_pinnable(true);
    dialog->set_resizable(true);
    open_and_settle();
    drag(header_point(), {300.f, 250.f});
    const Vec2f placed    = pos();
    const auto stored_pos = [this]
    { return Vec2f{store.entries["TestDialog"].left, store.entries["TestDialog"].top}; };

    // Pinned while shifted: the placed position is stored
    set_viewport_size({1280.f, 350.f});
    REQUIRE(pos().y() < placed.y());
    click(dialog->pin_button());
    render();
    require_close(stored_pos(), placed);

    // Maximized and restored while shifted: the placed position stays the restore position
    click(dialog->maximize_button());
    REQUIRE(dialog->maximized());
    click(dialog->maximize_button());
    REQUIRE_FALSE(dialog->maximized());
    render();
    require_close(stored_pos(), placed);
    set_viewport_size({1280.f, 720.f});
    require_close(pos(), placed);

    dialog->close();
    render();
    open_and_settle();
    require_close(pos(), placed);
}

TEST_CASE_METHOD(DialogFixture, "Dialog: header menu resets size and position")
{
    dialog->set_movable(true);
    dialog->set_pinnable(true);
    dialog->set_resizable(true);
    open_and_settle();
    const Vec2f initial      = pos();
    const Vec2f initial_size = size();
    REQUIRE(dialog->pin_button()->tooltip() == "Remember position and size");

    drag(header_point(), {60.f, 40.f});
    drag(grip_point(), {50.f, 30.f});
    click(dialog->pin_button());
    REQUIRE(dialog->pinned());
    REQUIRE(dialog->pin_button()->tooltip() == "Forget position and size");
    click(dialog->maximize_button());
    REQUIRE(dialog->maximized());
    click(dialog->maximize_button());
    REQUIRE(dialog->detached());

    reset_from_header_menu(dialog, header_point());

    REQUIRE_FALSE(dialog->detached());
    REQUIRE_FALSE(dialog->maximized());
    REQUIRE_FALSE(dialog->pinned());
    REQUIRE_FALSE(store.entries.contains("TestDialog"));
    require_close(pos(), initial);
    require_close(size(), initial_size);
}

TEST_CASE_METHOD(DialogFixture, "Dialog: header menu resets a maximized pinned dialog")
{
    dialog->set_movable(true);
    dialog->set_pinnable(true);
    dialog->set_resizable(true);
    open_and_settle();
    const Vec2f initial      = pos();
    const Vec2f initial_size = size();

    drag(header_point(), {60.f, 40.f});
    click(dialog->pin_button());
    click(dialog->maximize_button());
    REQUIRE(dialog->maximized());
    REQUIRE(store.entries["TestDialog"].maximized);

    reset_from_header_menu(dialog, header_point());
    REQUIRE_FALSE(dialog->maximized());
    REQUIRE_FALSE(dialog->pinned());
    REQUIRE_FALSE(dialog->detached());
    REQUIRE_FALSE(store.entries.contains("TestDialog"));
    REQUIRE((dialog->content_item()->flags() & ImGuiWindowFlags_NoResize) == 0);
    require_close(pos(), initial);
    require_close(size(), initial_size);
}

TEST_CASE_METHOD(DialogFixture, "Dialog: header menu opens at the pointer inside the viewport")
{
    dialog->set_movable(true);
    open_and_settle();
    drag(header_point(), {800.f, 0.f});
    REQUIRE(pos().x() > 600.f);

    // The middle of the header, then its right end next to the close button
    for (const float from_right : {size().x() * 0.5f, 60.f}) {
        INFO("from right " << from_right);
        const Vec2f point{pos().x() + size().x() - from_right, pos().y() + 20.f};
        simulate_click(point.x(), point.y(), ImGuiMouseButton_Right);
        render();
        render();
        Menu* menu = dialog->header_menu();
        REQUIRE(menu->last_frame_opened());
        const Vec2f menu_pos = menu->get_global_pos();
        const Vec2f menu_end = menu_pos + Vec2f{menu->width(), menu->height()};
        // At the pointer, or shifted only as much as the viewport edge requires
        REQUIRE(menu_pos.x() <= point.x() + 1.f);
        REQUIRE(menu_end.x() >= point.x() - 1.f);
        REQUIRE_THAT(menu_pos.y(), WithinAbs(point.y(), 1.f));
        REQUIRE(menu_pos.x() >= 0.f);
        REQUIRE(menu_end.x() <= 1281.f);
        menu->close();
        render();
    }
}

TEST_CASE_METHOD(DialogFixture, "Dialog: pinned geometry is stored, restored and removed")
{
    dialog->set_movable(true);
    dialog->set_pinnable(true);
    open_and_settle();
    const Vec2f initial = pos();

    drag(header_point(), {40.f, 20.f});
    click(dialog->pin_button());
    REQUIRE(store.entries.contains("TestDialog"));
    require_close({store.entries["TestDialog"].left, store.entries["TestDialog"].top}, pos());

    drag(header_point(), {10.f, 10.f});
    const Vec2f moved = pos();
    require_close({store.entries["TestDialog"].left, store.entries["TestDialog"].top}, moved);

    dialog->close();
    render();
    open_and_settle();
    REQUIRE(dialog->pinned());
    REQUIRE(dialog->detached());
    require_close(pos(), moved);

    click(dialog->pin_button());
    REQUIRE_FALSE(store.entries.contains("TestDialog"));
    dialog->close();
    render();
    open_and_settle();
    REQUIRE_FALSE(dialog->pinned());
    REQUIRE_FALSE(dialog->detached());
    require_close(pos(), initial);
}

TEST_CASE_METHOD(DialogFixture, "Dialog: pin button click pins and unpins")
{
    dialog->set_movable(true);
    dialog->set_pinnable(true);
    open_and_settle();
    LayoutButton* pin_button = dialog->pin_button();

    click(pin_button);
    REQUIRE(dialog->pinned());
    REQUIRE(store.entries.contains("TestDialog"));

    click(pin_button);
    REQUIRE_FALSE(dialog->pinned());
    REQUIRE_FALSE(store.entries.contains("TestDialog"));

    dialog->close();
    render();
    open_and_settle();
    REQUIRE_FALSE(dialog->pinned());
}

TEST_CASE_METHOD(DialogFixture, "Dialog: unpinned resized dialog reopens at its implicit size")
{
    dialog->set_resizable(true);
    open_and_settle();
    const Vec2f initial_size = size();

    drag(grip_point(), {50.f, 50.f});
    require_close(size(), initial_size + Vec2f{50.f, 50.f});

    dialog->close();
    render();
    open_and_settle();
    REQUIRE_FALSE(dialog->detached());
    require_close(size(), initial_size);
}

TEST_CASE_METHOD(DialogFixture, "Dialog: min size larger than the viewport is capped by the viewport")
{
    dialog->set_resizable(true);
    dialog->content_item()->set_min_height(5000.f);
    open_and_settle();

    REQUIRE(dialog->content_item()->min_heigth() == Unit{5000.f});
    require_close(size(), {200.f, default_size_info.viewport_size_y});
}

TEST_CASE_METHOD(DialogFixture, "Dialog: dialog closed while maximized reopens restored")
{
    dialog->set_resizable(true);
    open_and_settle();
    const Vec2f initial_size = size();

    click(dialog->maximize_button());
    REQUIRE(dialog->maximized());
    dialog->close();
    render();
    open_and_settle();
    REQUIRE_FALSE(dialog->maximized());
    require_close(size(), initial_size);
}

TEST_CASE_METHOD(DialogFixture, "Dialog: centered dialog can be moved and resized")
{
    dialog->attach_to_center();
    dialog->set_resizable(true);
    dialog->content_item()->set_max_width(400.f);
    dialog->content_item()->set_max_height(400.f);
    open_and_settle();
    const Vec2f centered      = pos();
    const Vec2f centered_size = size();

    REQUIRE((dialog->content_item()->flags() & ImGuiWindowFlags_NoResize) == 0);
    drag(header_point(), {50.f, 30.f});
    require_close(pos(), centered + Vec2f{50.f, 30.f});
    REQUIRE(dialog->detached());

    drag(grip_point(), {60.f, 40.f});
    require_close(size(), centered_size + Vec2f{60.f, 40.f});

    dialog->close();
    render();
    open_and_settle();
    REQUIRE_FALSE(dialog->detached());
    require_close(size(), centered_size);
    require_close(pos(), centered);
}

namespace {

struct EscapeFixture : public DialogFixture
{
    TestDialog* add_dialog(const std::string& name, float left, bool modal = false)
    {
        TestDialog* added = window->emplace_back<TestDialog>(name);
        added->set_implicit_size(200.f, 150.f);
        added->content_item()->set_modal(modal);
        added->open_at({left, 300.f});
        render();
        render();
        return added;
    }

    void focus(TestDialog* target)
    {
        const Vec2f point = Vec2f{target->content_item()->left(), target->content_item()->top()}
            + Vec2f{100.f, 20.f};
        simulate_click(point.x(), point.y());
    }

    /**
     * @brief Esc key change as the platform delivers it: queued to ImGui, the scene event tagged
     * with the id of the ImGui event; the scene handles it before the next frame
     */
    static Platform::KeyboardEvent escape_event(bool down, bool repeat = false)
    {
        using Type = Platform::KeyboardEvent::Type;
        Platform::KeyboardEvent
            event{down ? Type::KeyDown : Type::KeyUp, Platform::KeyCode::Escape, 0, repeat};
        event.set_imgui_event_id(Platform::imgui_add_key_event(ImGuiKey_Escape, down));
        return event;
    }

    bool press_escape()
    {
        const bool taken = root.handle_escape_key(escape_event(true));
        render();
        escape_seen_by_imgui = ImGui::IsKeyPressed(ImGuiKey_Escape);
        const bool release_taken = root.handle_escape_key(escape_event(false));
        REQUIRE(release_taken == taken);
        render();
        render();
        return taken;
    }

    static bool queued(const std::optional<uint32_t>& event_id)
    {
        const ImVector<ImGuiInputEvent>& queue = ImGui::GetCurrentContext()->InputEventsQueue;
        return event_id
            && std::any_of(
                   queue.begin(),
                   queue.end(),
                   [&](const ImGuiInputEvent& event) { return event.EventId == *event_id; }
            );
    }

    bool escape_seen_by_imgui = false;
};

} // namespace

TEST_CASE_METHOD(EscapeFixture, "Dialog Esc: closes the open dialog and hides the press from ImGui")
{
    TestDialog* first = add_dialog("FirstDialog", 50.f);

    REQUIRE(press_escape());
    REQUIRE_FALSE(first->opened());
    REQUIRE_FALSE(escape_seen_by_imgui);

    REQUIRE_FALSE(press_escape());
    REQUIRE(escape_seen_by_imgui);
}

TEST_CASE_METHOD(EscapeFixture, "Dialog Esc: never closes a non-closable dialog")
{
    TestDialog* fixed = add_dialog("FixedDialog", 50.f);
    fixed->set_closable(false);

    REQUIRE_FALSE(press_escape());
    REQUIRE(fixed->opened());

    TestDialog* fixed_modal = add_dialog("FixedModalDialog", 400.f, true);
    fixed_modal->set_closable(false);
    REQUIRE(press_escape());
    REQUIRE(fixed_modal->opened());
    REQUIRE(fixed->opened());
}

TEST_CASE_METHOD(EscapeFixture, "Dialog Esc: the most recently focused dialog closes first")
{
    TestDialog* first  = add_dialog("FirstDialog", 50.f);
    TestDialog* second = add_dialog("SecondDialog", 400.f);

    focus(first);
    REQUIRE(press_escape());
    REQUIRE_FALSE(first->opened());
    REQUIRE(second->opened());

    REQUIRE(press_escape());
    REQUIRE_FALSE(second->opened());
}

TEST_CASE_METHOD(EscapeFixture, "Dialog Esc: a child dialog closes before its focused parent")
{
    TestDialog* parent = add_dialog("ParentDialog", 50.f);
    TestDialog* child  = add_dialog("ChildDialog", 400.f);
    TestDialog* other  = add_dialog("OtherDialog", 750.f);
    child->set_parent_dialog(parent);

    focus(parent);
    REQUIRE(press_escape());
    REQUIRE_FALSE(child->opened());
    REQUIRE(parent->opened());
    REQUIRE(other->opened());

    REQUIRE(press_escape());
    REQUIRE_FALSE(parent->opened());
    REQUIRE(other->opened());
}

TEST_CASE_METHOD(EscapeFixture, "Dialog Esc: a modal dialog closes before non-modal dialogs")
{
    TestDialog* sidebar = add_dialog("SidebarDialog", 50.f);
    TestDialog* modal   = add_dialog("ModalDialog", 400.f, true);
    REQUIRE(modal->opened());

    REQUIRE(press_escape());
    REQUIRE_FALSE(modal->opened());
    REQUIRE(sidebar->opened());

    REQUIRE(press_escape());
    REQUIRE_FALSE(sidebar->opened());
}

TEST_CASE_METHOD(EscapeFixture, "Dialog Esc: an open combo list closes before its dialog")
{
    for (const bool modal : {false, true}) {
        TestDialog* host = add_dialog(modal ? "ModalHostDialog" : "HostDialog", 50.f, modal);
        ComboBox* combo  = host->content()->emplace_back<ComboBox>(
            std::initializer_list<std::string>{"alpha", "beta", "gamma"}
        );
        combo->set_width(150.f);
        combo->set_height(30.f);
        render();
        render();

        const Vec2f combo_pos = combo->get_global_pos();
        simulate_click(combo_pos.x() + 75.f, combo_pos.y() + 15.f);
        render();
        const int base_popups = modal ? 1 : 0;
        REQUIRE(ImGui::GetCurrentContext()->OpenPopupStack.Size == base_popups + 1);

        REQUIRE(press_escape());
        REQUIRE(ImGui::GetCurrentContext()->OpenPopupStack.Size == base_popups);
        REQUIRE(host->opened());

        REQUIRE(press_escape());
        REQUIRE_FALSE(host->opened());
    }
}

TEST_CASE_METHOD(
    EscapeFixture,
    "Dialog Esc: a text edit started in the last frame is cancelled first"
)
{
    TestDialog* host = add_dialog("EditDialog", 50.f);
    InputText* input = host->content()->emplace_back<InputText>();
    input->set_width(150.f);
    input->set_height(30.f);
    render();
    render();

    const Vec2f input_pos = input->get_global_pos();
    simulate_click(input_pos.x() + 75.f, input_pos.y() + 15.f);
    // ImGui publishes WantTextInput only in the next frame, the edit is already active
    REQUIRE(Platform::imgui_text_edit_active());

    REQUIRE(press_escape());
    REQUIRE(host->opened());
    REQUIRE_FALSE(Platform::imgui_text_edit_active());
    REQUIRE(escape_seen_by_imgui);

    REQUIRE(press_escape());
    REQUIRE_FALSE(host->opened());
}

TEST_CASE_METHOD(EscapeFixture, "Dialog Esc: a consumed press stays hidden behind queued input")
{
    TestDialog* first  = add_dialog("FirstDialog", 50.f);
    TestDialog* second = add_dialog("SecondDialog", 400.f);
    mouse_move(5.f, 5.f);
    render();

    // ImGui trickles one button or key change per frame: the press is processed a frame later
    mouse_down();
    REQUIRE(root.handle_escape_key(escape_event(true)));
    bool seen = false;
    for (int frame = 0; frame < 3; ++frame) {
        render();
        seen = seen || ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsKeyDown(ImGuiKey_Escape);
    }
    mouse_up();
    REQUIRE(root.handle_escape_key(escape_event(false)));
    render();
    render();

    REQUIRE_FALSE(seen);
    REQUIRE_FALSE(second->opened());
    REQUIRE(first->opened());
}

TEST_CASE_METHOD(EscapeFixture, "Dialog Esc: a held key closes one layer only")
{
    TestDialog* host = add_dialog("HostDialog", 50.f);
    ComboBox* combo  = host->content()->emplace_back<ComboBox>(
        std::initializer_list<std::string>{"alpha", "beta", "gamma"}
    );
    combo->set_width(150.f);
    combo->set_height(30.f);
    render();
    render();
    const Vec2f combo_pos = combo->get_global_pos();
    simulate_click(combo_pos.x() + 75.f, combo_pos.y() + 15.f);
    render();
    REQUIRE(ImGui::GetCurrentContext()->OpenPopupStack.Size == 1);

    REQUIRE(root.handle_escape_key(escape_event(true)));
    bool seen = false;
    for (int repeat = 0; repeat < 3; ++repeat) {
        render();
        seen = seen || ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsKeyDown(ImGuiKey_Escape);
        // The OS repeats the held key; ImGui took the press it never saw as a new one
        REQUIRE(root.handle_escape_key(escape_event(true, true)));
    }
    render();
    seen = seen || ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsKeyDown(ImGuiKey_Escape);
    REQUIRE(root.handle_escape_key(escape_event(false)));
    render();
    render();

    REQUIRE_FALSE(seen);
    REQUIRE(ImGui::GetCurrentContext()->OpenPopupStack.Size == 0);
    REQUIRE(host->opened());

    REQUIRE(press_escape());
    REQUIRE_FALSE(host->opened());
}

TEST_CASE_METHOD(EscapeFixture, "Dialog Esc: a held button does not keep the dialog open")
{
    TestDialog* host     = add_dialog("HostDialog", 50.f);
    LayoutButton* button = host->content()->emplace_back<LayoutButton>("Hold");
    button->set_width(80.f);
    button->set_height(30.f);
    render();
    render();
    const Vec2f button_pos = button->get_global_pos();
    mouse_move(button_pos.x() + 40.f, button_pos.y() + 15.f);
    render();
    mouse_down();
    render();
    render();
    const ImGuiContext& context = *ImGui::GetCurrentContext();
    REQUIRE(context.ActiveId != 0);
    REQUIRE_FALSE(Platform::imgui_text_edit_active());

    REQUIRE(press_escape());
    REQUIRE_FALSE(host->opened());
    mouse_up();
    render();
}

TEST_CASE_METHOD(EscapeFixture, "Dialog Esc: only the handled press leaves the ImGui queue")
{
    TestDialog* host = add_dialog("HostDialog", 50.f);
    mouse_move(5.f, 5.f);
    render();

    // A press left to ImGui (a text edit was active) is still queued behind a mouse change
    mouse_down();
    const std::optional<uint32_t> earlier_down =
        Platform::imgui_add_key_event(ImGuiKey_Escape, true);
    REQUIRE(earlier_down);
    // Its release reaches the scene, which did not take that press
    REQUIRE_FALSE(root.handle_escape_key(escape_event(false)));
    // A new press closes the dialog
    const Platform::KeyboardEvent press = escape_event(true);
    REQUIRE(queued(press.imgui_event_id()));
    REQUIRE(root.handle_escape_key(press));

    REQUIRE(queued(earlier_down));
    REQUIRE_FALSE(queued(press.imgui_event_id()));
    render();
    REQUIRE_FALSE(host->opened());
    mouse_up();
    REQUIRE(root.handle_escape_key(escape_event(false)));
    render();
    render();
}

TEST_CASE_METHOD(EscapeFixture, "Dialog: a modal dialog can be moved and resized")
{
    TestDialog* behind   = add_dialog("BehindDialog", 900.f);
    LayoutButton* button = behind->content()->emplace_back<LayoutButton>("Behind");
    button->set_width(80.f);
    button->set_height(30.f);
    int button_actions         = 0;
    button->callbacks().action = [&button_actions] { ++button_actions; };
    TestDialog* modal = add_dialog("MovableModalDialog", 300.f, true);
    modal->set_resizable(true);
    modal->content_item()->set_min_width(100.f);
    modal->content_item()->set_min_height(100.f);
    modal->content_item()->set_max_width(600.f);
    modal->content_item()->set_max_height(600.f);
    render();
    render();
    const auto modal_pos = [modal]
    { return Vec2f{modal->content_item()->left(), modal->content_item()->top()}; };
    const auto modal_size = [modal]
    { return Vec2f{modal->content_item()->width(), modal->content_item()->height()}; };
    const Vec2f initial_pos  = modal_pos();
    const Vec2f initial_size = modal_size();

    drag(initial_pos + Vec2f{initial_size.x() * 0.5f, 20.f}, {-100.f, -50.f});
    require_close(modal_pos(), initial_pos + Vec2f{-100.f, -50.f});
    require_close(modal_size(), initial_size);

    drag(modal_pos() + modal_size() - Vec2f{2.f, 2.f}, {80.f, 60.f});
    require_close(modal_pos(), initial_pos + Vec2f{-100.f, -50.f});
    require_close(modal_size(), initial_size + Vec2f{80.f, 60.f});

    // Still modal: the UI behind it stays blocked
    const Vec2f button_point =
        button->get_global_pos() + Vec2f{button->width(), button->height()} * 0.5f;
    simulate_click(button_point.x(), button_point.y());
    render();
    REQUIRE(button_actions == 0);
    REQUIRE(modal->opened());

    // Pinned geometry survives closing and opening again
    modal->set_pinnable(true);
    render();
    const Vec2f placed      = modal_pos();
    const Vec2f placed_size = modal_size();
    const LayoutButton* pin = modal->pin_button();
    const Vec2f pin_point   = pin->get_global_pos() + Vec2f{pin->width(), pin->height()} * 0.5f;
    simulate_click(pin_point.x(), pin_point.y());
    render();
    REQUIRE(modal->pinned());
    modal->close();
    render();
    modal->open_at({300.f, 300.f});
    render();
    render();
    require_close(modal_pos(), placed);
    require_close(modal_size(), placed_size);
}

TEST_CASE_METHOD(
    EscapeFixture,
    "Dialog: header menu resets a free-standing dialog to where it opened"
)
{
    TestDialog* free_dialog = add_dialog("FreeDialog", 200.f);
    free_dialog->set_movable(true);
    render();
    const auto free_pos = [free_dialog]
    { return Vec2f{free_dialog->content_item()->left(), free_dialog->content_item()->top()}; };
    const Vec2f opened_at = free_pos();
    require_close(opened_at, {200.f, 300.f});

    drag(opened_at + Vec2f{100.f, 20.f}, {150.f, 100.f});
    require_close(free_pos(), opened_at + Vec2f{150.f, 100.f});

    reset_from_header_menu(free_dialog, free_pos() + Vec2f{100.f, 20.f});
    require_close(free_pos(), opened_at);
}

TEST_CASE_METHOD(EscapeFixture, "Dialog Esc: the header menu closes before its modal dialog")
{
    TestDialog* modal = add_dialog("MenuModalDialog", 300.f, true);
    modal->set_movable(true);
    render();
    const Vec2f header =
        Vec2f{modal->content_item()->left(), modal->content_item()->top()} + Vec2f{100.f, 20.f};
    simulate_click(header.x(), header.y(), ImGuiMouseButton_Right);
    render();
    render();
    REQUIRE(modal->header_menu()->last_frame_opened());

    REQUIRE(press_escape());
    REQUIRE_FALSE(modal->header_menu()->last_frame_opened());
    REQUIRE(modal->opened());

    REQUIRE(press_escape());
    REQUIRE_FALSE(modal->opened());
}

TEST_CASE_METHOD(
    EscapeFixture,
    "Dialog Esc: the dialog opened or focused last among pinned ones closes first"
)
{
    Slic3r::App::DialogNavigation navigation;
    TestDialog* pinned = window->emplace_back<TestDialog>("PinnedDialog");
    TestDialog* other  = window->emplace_back<TestDialog>("OtherDialog");
    for (TestDialog* added : {pinned, other}) {
        added->set_implicit_size(200.f, 150.f);
        added->set_movable(true);
        added->set_pinnable(true);
        navigation.insert_dialog(added);
    }
    pinned->content_item()->set_left(50.f);
    pinned->content_item()->set_top(300.f);
    other->content_item()->set_left(500.f);
    other->content_item()->set_top(300.f);

    const auto pin = [this](TestDialog* target)
    {
        const LayoutButton* button = target->pin_button();
        const Vec2f point =
            button->get_global_pos() + Vec2f{button->width(), button->height()} * 0.5f;
        simulate_click(point.x(), point.y());
        render();
        REQUIRE(target->pinned());
    };
    navigation.open_dialog(pinned);
    render();
    render();
    pin(pinned);

    navigation.open_dialog(other);
    render();
    render();
    REQUIRE(pinned->opened());
    REQUIRE(other->opened());
    // Opened last: Esc acts on it first
    pin(other);
    navigation.open_dialog(other);
    render();
    render();

    // Opening an open dialog again focuses it
    navigation.open_dialog(pinned);
    render();
    render();
    REQUIRE(press_escape());
    REQUIRE_FALSE(pinned->opened());
    REQUIRE(other->opened());

    navigation.open_dialog(pinned);
    render();
    render();
    navigation.open_dialog(other);
    render();
    render();
    REQUIRE(press_escape());
    REQUIRE_FALSE(other->opened());
    REQUIRE(pinned->opened());
}
