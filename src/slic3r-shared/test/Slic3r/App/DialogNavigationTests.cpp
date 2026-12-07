#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>

#include <Slic3r/App/DialogNavigation.hpp>
#include <Slic3r/App/Yoga/Dialog.hpp>
#include <Slic3r/App/Yoga/RootItem.hpp>

#include <set>

#include "Yoga/ImGuiFixture.hpp"

using namespace Slic3r;
using namespace Slic3r::App;
using namespace Slic3r::App::Yoga;

struct DialogFixture : public ImGuiFixture
{
    void init_dialogs()
    {
        dialog_A1  = root_item.emplace_back<Dialog>();
        dialog_A2  = root_item.emplace_back<Dialog>();
        dialog_A2A = root_item.emplace_back<Dialog>();
        dialog_A2B = root_item.emplace_back<Dialog>();
        dialog_B1  = root_item.emplace_back<Dialog>();
        dialog_B2  = root_item.emplace_back<Dialog>();
        dialog_B3  = root_item.emplace_back<Dialog>();

        dialog_A1->attach_to_center();
        dialog_navigation.insert_dialog(dialog_A1);
        dialog_A2->attach_to_center();
        dialog_navigation.insert_dialog(dialog_A2, dialog_A1);
        dialog_A2A->attach_to_center();
        dialog_navigation.insert_dialog(dialog_A2A, dialog_A2);
        dialog_A2B->attach_to_center();
        dialog_navigation.insert_dialog(dialog_A2B, dialog_A2);
        dialog_B1->attach_to_center();
        dialog_navigation.insert_dialog(dialog_B1);
        dialog_B2->attach_to_center();
        dialog_navigation.insert_dialog(dialog_B2, dialog_B1);
        dialog_B3->attach_to_center();
        dialog_navigation.insert_dialog(dialog_B3, dialog_B2);
    }

    RootItem root_item;
    DialogNavigation dialog_navigation;
    Dialog* dialog_A1{nullptr};
    Dialog* dialog_A2{nullptr};
    Dialog* dialog_A2A{nullptr};
    Dialog* dialog_A2B{nullptr};
    Dialog* dialog_B1{nullptr};
    Dialog* dialog_B2{nullptr};
    Dialog* dialog_B3{nullptr};
};

TEST_CASE_METHOD(ImGuiFixture, "DialogLogic simple open")
{
    DialogNavigation dialog_navigation;

    RootItem root_item;

    Dialog* dialog = root_item.emplace_back<Dialog>();

    dialog->attach_to_center();
    dialog_navigation.insert_dialog(dialog);

    dialog_navigation.open_dialog(dialog);

    REQUIRE(dialog->opened());
}

TEST_CASE_METHOD(ImGuiFixture, "DialogLogic simple close")
{
    DialogNavigation dialog_navigation;

    RootItem root_item;

    Dialog* dialog = root_item.emplace_back<Dialog>();

    dialog->attach_to_center();
    dialog_navigation.insert_dialog(dialog);

    dialog_navigation.open_dialog(dialog);

    dialog_navigation.open_dialog(nullptr);

    REQUIRE(!dialog->opened());
}

TEST_CASE_METHOD(DialogFixture, "DialogLogic tree open")
{
    init_dialogs();

    dialog_navigation.open_dialog(dialog_A2A);

    REQUIRE(dialog_A1->opened());
    REQUIRE(dialog_A2->opened());
    REQUIRE(dialog_A2A->opened());

    REQUIRE(!dialog_A2B->opened());
    REQUIRE(!dialog_B1->opened());
    REQUIRE(!dialog_B2->opened());
    REQUIRE(!dialog_B3->opened());
}

TEST_CASE_METHOD(DialogFixture, "DialogLogic tree close")
{
    init_dialogs();

    dialog_navigation.open_dialog(dialog_A2A);

    dialog_navigation.open_dialog(nullptr);

    REQUIRE(!dialog_A1->opened());
    REQUIRE(!dialog_A2->opened());
    REQUIRE(!dialog_A2A->opened());
    REQUIRE(!dialog_A2B->opened());
    REQUIRE(!dialog_B1->opened());
    REQUIRE(!dialog_B2->opened());
    REQUIRE(!dialog_B3->opened());
}

TEST_CASE_METHOD(DialogFixture, "DialogLogic tree switch")
{
    init_dialogs();

    dialog_navigation.open_dialog(dialog_A2A);

    dialog_navigation.open_dialog(dialog_B2);

    REQUIRE(!dialog_A1->opened());
    REQUIRE(!dialog_A2->opened());
    REQUIRE(!dialog_A2A->opened());
    REQUIRE(!dialog_A2B->opened());
    REQUIRE(dialog_B1->opened());
    REQUIRE(dialog_B2->opened());
    REQUIRE(!dialog_B3->opened());
}

TEST_CASE_METHOD(DialogFixture, "DialogLogic tree switch same branch")
{
    init_dialogs();

    dialog_navigation.open_dialog(dialog_A2A);

    REQUIRE(dialog_A1->opened());
    REQUIRE(dialog_A2->opened());
    REQUIRE(dialog_A2A->opened());
    REQUIRE(!dialog_A2B->opened());
    REQUIRE(!dialog_B1->opened());
    REQUIRE(!dialog_B2->opened());
    REQUIRE(!dialog_B3->opened());

    dialog_navigation.open_dialog(dialog_A2B);

    REQUIRE(dialog_A1->opened());
    REQUIRE(dialog_A2->opened());
    REQUIRE(!dialog_A2A->opened());
    REQUIRE(dialog_A2B->opened());
    REQUIRE(!dialog_B1->opened());
    REQUIRE(!dialog_B2->opened());
    REQUIRE(!dialog_B3->opened());
}

TEST_CASE_METHOD(DialogFixture, "DialogNavigation: inserted child dialog knows its parent")
{
    init_dialogs();

    REQUIRE(dialog_A1->parent_dialog() == nullptr);
    REQUIRE(dialog_A2->parent_dialog() == dialog_A1);
    REQUIRE(dialog_A2B->parent_dialog() == dialog_A2);
    REQUIRE(dialog_B3->parent_dialog() == dialog_B2);
}

namespace {

struct PinStore : public IDialogGeometryStore
{
    std::optional<DialogGeometry> dialog_geometry(const std::string& name) const override
    {
        return pinned.contains(name) ?
            std::optional{DialogGeometry{10.f, 10.f, 0.f, 0.f, false}} :
            std::nullopt;
    }

    void set_dialog_geometry(const std::string& name, const DialogGeometry&) override
    {
        pinned.insert(name);
    }

    void remove_dialog_geometry(const std::string& name) override
    {
        pinned.erase(name);
    }

    std::set<std::string> pinned;
};

/**
 * @brief Dialog tree of DialogFixture, the named dialogs can be pinned
 */
struct PinnedDialogFixture : public DialogFixture
{
    PinnedDialogFixture()
    {
        root_item.set_dialog_geometry_store(&store);
        init_dialogs();
    }

    ~PinnedDialogFixture()
    {
        root_item.set_dialog_geometry_store(nullptr);
    }

    /**
     * @brief The dialog opens pinned (with remembered geometry)
     */
    void pin(Dialog* dialog, const std::string& name)
    {
        dialog->content_item()->set_object_name(name);
        dialog->set_movable(true);
        dialog->set_pinnable(true);
        store.pinned.insert(name);
    }

    PinStore store;
};

} // namespace

TEST_CASE_METHOD(PinnedDialogFixture, "DialogNavigation: a pinned dialog tree stays open")
{
    pin(dialog_B2, "PinnedB2");
    dialog_navigation.open_dialog(dialog_B2);
    REQUIRE(dialog_B2->pinned());

    dialog_navigation.open_dialog(dialog_A2A);
    REQUIRE(dialog_A1->opened());
    REQUIRE(dialog_A2->opened());
    REQUIRE(dialog_A2A->opened());
    // Kept with its parent, its closed child stays closed
    REQUIRE(dialog_B1->opened());
    REQUIRE(dialog_B2->opened());
    REQUIRE(!dialog_B3->opened());

    // An unpinned tree still closes
    dialog_navigation.open_dialog(dialog_A2B);
    REQUIRE(!dialog_A2A->opened());
    REQUIRE(dialog_A2B->opened());
    REQUIRE(dialog_B2->opened());

    // Closing all closes the pinned dialogs too
    dialog_navigation.open_dialog(nullptr);
    REQUIRE(!dialog_A1->opened());
    REQUIRE(!dialog_B1->opened());
    REQUIRE(!dialog_B2->opened());
}

TEST_CASE_METHOD(PinnedDialogFixture, "DialogNavigation: a pinned side dialog stays open")
{
    pin(dialog_A2A, "PinnedA2A");
    dialog_navigation.open_dialog(dialog_A2A);
    dialog_navigation.open_dialog(dialog_A2B);
    REQUIRE(dialog_A2A->opened());
    REQUIRE(dialog_A2B->opened());

    // An unpinned dialog does not stay
    dialog_navigation.open_dialog(dialog_B1);
    REQUIRE(dialog_A2A->opened());
    REQUIRE(dialog_A2->opened());
    REQUIRE(!dialog_A2B->opened());
    REQUIRE(dialog_B1->opened());
}

TEST_CASE_METHOD(PinnedDialogFixture, "DialogNavigation: closing a dialog keeps the others open")
{
    pin(dialog_B1, "PinnedB1");
    dialog_navigation.open_dialog(dialog_B1);
    dialog_navigation.open_dialog(dialog_A2A);

    dialog_navigation.close_dialog(dialog_A2);
    REQUIRE(dialog_A1->opened());
    REQUIRE(!dialog_A2->opened());
    REQUIRE(!dialog_A2A->opened());
    REQUIRE(dialog_B1->opened());

    dialog_navigation.close_dialog(dialog_B1);
    REQUIRE(!dialog_B1->opened());
    REQUIRE(dialog_A1->opened());
}

TEST_CASE_METHOD(PinnedDialogFixture, "DialogNavigation: unpinning lets the dialog close again")
{
    pin(dialog_B1, "PinnedB1");
    dialog_navigation.open_dialog(dialog_B1);
    dialog_navigation.open_dialog(dialog_A1);
    REQUIRE(dialog_B1->opened());

    dialog_B1->reset_position_and_size();
    REQUIRE(!dialog_B1->pinned());
    dialog_navigation.open_dialog(dialog_A2);
    REQUIRE(!dialog_B1->opened());
}
