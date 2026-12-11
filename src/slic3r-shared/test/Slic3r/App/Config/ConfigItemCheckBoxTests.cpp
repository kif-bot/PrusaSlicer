#include <catch2/catch_test_macros.hpp>

#include <Slic3r/App/Config/ConfigItemCheckBox.hpp>
#include <Slic3r/Biz/IConfigBoxSetter.hpp>
#include <Slic3r/Domain/ConfigDefsFDM.hpp>

#include "../Yoga/YogaComponentFixture.hpp"

#include <algorithm>
#include <optional>

using namespace Slic3r;
using namespace Slic3r::Domain;

namespace {

/** @brief Hosts a ConfigItemCheckBox of a FDM config item. */
struct ConfigItemCheckBoxFixture : public YogaComponentFixture, public Biz::IConfigBoxSetter
{
    void make_check_box(const std::string& name)
    {
        const auto& defs = get_defs_fdm().defs();
        const auto def   = std::ranges::find(defs, name, &ConfigItemDef::name);
        REQUIRE(def != defs.end());
        item.emplace(*def, def->location);
        check_box =
            window->emplace_back<App::ConfigItemCheckBox>(0, *item, *this, std::vector<size_t>{0});
    }

    /// Like ObjectConfigItem::on_data_update(): the mixed flag first, then the value.
    void show(bool value, bool mixed)
    {
        item->set(value);
        check_box->set_mixed(mixed);
        check_box->set_state(*item);
        render();
    }

    const ConfigValue* get_override_original_value(const ConfigItem&, size_t) const override
    {
        return nullptr;
    }

    void set_item_value(const ConfigItem&, const ConfigValue&, const std::vector<size_t>&) override
    {}

    void set_item_override(const ConfigItem&, bool, size_t) override {}

    std::optional<ConfigItem> item;
    App::ConfigItemCheckBox* check_box = nullptr;
};

} // namespace

TEST_CASE_METHOD(
    ConfigItemCheckBoxFixture,
    "ConfigItemCheckBox: leaves the mixed state when the value is the same as before"
)
{
    make_check_box("wipe_into_objects");

    for (const bool value : {true, false}) {
        INFO(value);
        show(value, false);
        REQUIRE_FALSE(check_box->third_state());
        REQUIRE(check_box->checked() == value);

        // Several objects with different values, then one of them again.
        show(value, true);
        REQUIRE(check_box->third_state());

        show(value, false);
        CHECK_FALSE(check_box->third_state());
        CHECK(check_box->checked() == value);
    }
}
