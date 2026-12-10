#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Config/ConfigItemUtils.hpp"
#include "Slic3r/Domain/Config.hpp"
#include "Slic3r/Domain/ConfigDefsFDM.hpp"

#include <algorithm>
#include <optional>

using namespace Slic3r;
using namespace Slic3r::Domain;

TEST_CASE(
    "An optional value that is not set is shown with the text of its definition",
    "[ConfigItemUtils]"
)
{
    const auto& defs = get_defs_fdm().defs();
    const auto def = std::ranges::find(defs, std::string("solid_fill_angle"), &ConfigItemDef::name);
    REQUIRE(def != defs.end());
    REQUIRE(!def->nil_label.empty());
    const ConfigItem item(*def, def->location);

    CHECK(
        App::ConfigItemUtils::config_item_to_string(item, ConfigValue{std::optional<int>{}})
        == def->nil_label
    );
    CHECK(
        App::ConfigItemUtils::config_item_to_string(item, ConfigValue{std::optional<int>{60}})
        == "60 " + def->units.front()
    );
}
