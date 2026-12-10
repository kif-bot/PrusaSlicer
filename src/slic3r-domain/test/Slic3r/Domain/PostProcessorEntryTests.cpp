#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Domain/ConfigDef.hpp"
#include "Slic3r/Domain/ConfigDefsFDM.hpp"
#include "Slic3r/Domain/PostProcessPlan.hpp"
#include "Slic3r/Domain/PostProcessorEntry.hpp"
#include "Slic3r/Domain/RemovedConfigOptions.hpp"

#include <algorithm>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace Slic3r::Domain;

namespace {

const std::string valid_entry{
    R"({"plugin":"com.example.tools.pause","version":"1.2.0","enabled":true,"params":{"z":10.5,"layers":3,"beep":false,"text":"Pause"}})"
};

PostProcessPlanEntry plan_entry(const std::string& plugin_id, Sizes thumbnail_sizes = {})
{
    PostProcessPlanEntry entry;
    entry.plugin_id       = plugin_id;
    entry.bundle_id       = "com.example";
    entry.bundle_version  = "1.0.0";
    entry.content_hash    = "hash";
    entry.title           = "Title";
    entry.params          = {{"z", 1.0}};
    entry.thumbnail_sizes = std::move(thumbnail_sizes);
    entry.bundle_files    = std::make_shared<const PostProcessBundleFiles>(
        PostProcessBundleFiles{{"main.lua", "function process() end"}}
    );
    return entry;
}

} // namespace

TEST_CASE("A post-processor entry parses its fields", "[PostProcessorEntry]")
{
    const auto entry{PostProcessorEntry::parse(valid_entry)};
    REQUIRE(entry);
    CHECK(entry->plugin == "com.example.tools.pause");
    CHECK(entry->bundle_id() == "com.example.tools");
    CHECK(entry->version == "1.2.0");
    CHECK(entry->enabled);
    REQUIRE(entry->params.size() == 4);
    CHECK(entry->params.at("z") == PostProcessorParamValue{10.5});
    CHECK(entry->params.at("layers") == PostProcessorParamValue{3});
    CHECK(entry->params.at("beep") == PostProcessorParamValue{false});
    CHECK(entry->params.at("text") == PostProcessorParamValue{std::string{"Pause"}});
}

TEST_CASE("A post-processor entry round-trips through its JSON", "[PostProcessorEntry]")
{
    PostProcessorEntry entry;
    entry.plugin  = "com.example.pause";
    entry.version = "2.0.1-beta.1";
    entry.enabled = false;
    // An integral float stays a float, an integer stays an integer.
    entry.params =
        {{"z", 10.0}, {"count", 2}, {"name", std::string{"\"quoted\" ; \\ text\n"}}, {"on", true}};

    const std::string json{entry.serialize()};
    CHECK(json.find('\n') == std::string::npos);
    CHECK(
        json.rfind(
            R"({"plugin":"com.example.pause","version":"2.0.1-beta.1","enabled":false,"params":{)",
            0
        )
        == 0
    );

    const auto parsed{PostProcessorEntry::parse(json)};
    REQUIRE(parsed);
    CHECK(*parsed == entry);
    CHECK(parsed->serialize() == json);

    SECTION("defaults")
    {
        const auto minimal{PostProcessorEntry::parse(R"({"plugin":"a.b","version":"1.0.0"})")};
        REQUIRE(minimal);
        CHECK(minimal->enabled);
        CHECK(minimal->params.empty());
        CHECK(
            minimal->serialize()
            == R"({"plugin":"a.b","version":"1.0.0","enabled":true,"params":{}})"
        );
    }
    SECTION("unknown keys are ignored")
    {
        const auto newer{PostProcessorEntry::parse(
            R"({"plugin":"a.b","version":"1.0.0","future":{"x":[1,2]},"params":{}})"
        )};
        REQUIRE(newer);
        CHECK(newer->plugin == "a.b");
    }
}

TEST_CASE("Invalid post-processor entries are rejected with a reason", "[PostProcessorEntry]")
{
    // Every field of a valid entry missing, of a wrong type, empty or out of range.
    const std::vector<std::string> invalid{
        "",
        "not json",
        R"({"plugin":"a.b","version":"1.0.0")",
        "[]",
        "null",
        R"("a.b")",
        R"({"version":"1.0.0"})",
        R"({"plugin":null,"version":"1.0.0"})",
        R"({"plugin":5,"version":"1.0.0"})",
        R"({"plugin":"","version":"1.0.0"})",
        R"({"plugin":"nodot","version":"1.0.0"})",
        R"({"plugin":".b","version":"1.0.0"})",
        R"({"plugin":"a.","version":"1.0.0"})",
        R"({"plugin":"a..b","version":"1.0.0"})",
        R"({"plugin":"a/b.c","version":"1.0.0"})",
        R"({"plugin":"a b.c","version":"1.0.0"})",
        R"({"plugin":"a.b"})",
        R"({"plugin":"a.b","version":1})",
        R"({"plugin":"a.b","version":""})",
        R"({"plugin":"a.b","version":"one"})",
        // Versions the shared semantic version parser accepts for the manifests.
        R"({"plugin":"a.b","version":"1.2."})",
        R"({"plugin":"a.b","version":"1..3"})",
        R"({"plugin":"a.b","version":"01.2.3"})",
        R"({"plugin":"a.b","version":"1.02.3"})",
        R"({"plugin":"a.b","version":"1.2"})",
        R"({"plugin":"a.b","version":"1.2.3.4"})",
        R"({"plugin":"a.b","version":"v1.2.3"})",
        R"({"plugin":"a.b","version":" 1.2.3"})",
        R"({"plugin":"a.b","version":"1.2.3 "})",
        R"({"plugin":"a.b","version":"1.2.3\u0000"})",
        R"({"plugin":"a.b","version":"1.2.3\u0000.4"})",
        R"({"plugin":"a.b","version":"1.2.3-"})",
        R"({"plugin":"a.b","version":"1.2.3-01"})",
        R"({"plugin":"a.b","version":"1.2.3-a..b"})",
        R"({"plugin":"a.b","version":"1.2.3-a_b"})",
        R"({"plugin":"a.b","version":"1.2.3+"})",
        R"({"plugin":"a.b","version":"1.2.3+a+b"})",
        R"({"plugin":"a.b","version":"1.0.0","enabled":"yes"})",
        R"({"plugin":"a.b","version":"1.0.0","enabled":1})",
        R"({"plugin":"a.b","version":"1.0.0","enabled":null})",
        R"({"plugin":"a.b","version":"1.0.0","params":[]})",
        R"({"plugin":"a.b","version":"1.0.0","params":"z=1"})",
        R"({"plugin":"a.b","version":"1.0.0","params":null})",
        R"({"plugin":"a.b","version":"1.0.0","params":{"z":null}})",
        R"({"plugin":"a.b","version":"1.0.0","params":{"z":[1]}})",
        R"({"plugin":"a.b","version":"1.0.0","params":{"z":{"v":1}}})",
        R"({"plugin":"a.b","version":"1.0.0","params":{"z":4294967296}})",
        R"({"plugin":"a.b","version":"1.0.0","params":{"z":-2147483649}})",
        R"({"plugin":"a.b","version":"1.0.0","params":{"z":18446744073709551615}})",
        R"({"plugin":"a.b","version":"1.0.0","params":{"":1}})",
    };
    for (const std::string& text : invalid) {
        INFO(text);
        const auto entry{PostProcessorEntry::parse(text)};
        REQUIRE_FALSE(entry);
        CHECK_FALSE(entry.error().empty());
    }

    SECTION("a null character anywhere")
    {
        // The JSON parser stops at a null character, the bytes after it must not be ignored.
        const std::string valid{R"({"plugin":"a.b","version":"1.0.0","enabled":true})"};
        REQUIRE(PostProcessorEntry::parse(valid));
        for (const std::string& text :
             {valid + '\0',
              valid + '\0' + "garbage that is not JSON",
              valid + '\0' + valid,
              std::string(1, '\0') + valid,
              valid.substr(0, 10) + '\0' + valid.substr(10)})
        {
            INFO(text.size());
            const auto entry{PostProcessorEntry::parse(text)};
            REQUIRE_FALSE(entry);
            CHECK_FALSE(entry.error().empty());
        }
    }

    SECTION("boundary values are valid")
    {
        const auto entry{PostProcessorEntry::parse(
            R"({"plugin":"a-1.b_2","version":"0.0.0","params":{"max":2147483647,"min":-2147483648,"big":1e300,"empty":""}})"
        )};
        REQUIRE(entry);
        CHECK(entry->params.at("max") == PostProcessorParamValue{2147483647});
        CHECK(entry->params.at("min") == PostProcessorParamValue{-2147483647 - 1});

        for (const std::string version :
             {"10.20.30",
              "1.0.0-alpha",
              "1.0.0-alpha.1",
              "1.0.0-0.3.7",
              "1.0.0-x-y.7z.92",
              "1.0.0+20130313144700",
              "1.0.0-beta+exp.sha.5114f85",
              "1.0.0+0123",
              "1.0.0-a-0"})
        {
            INFO(version);
            CHECK(PostProcessorEntry::parse(R"({"plugin":"a.b","version":")" + version + R"("})"));
        }
    }
}

TEST_CASE(
    "The post-processor chain runs the print list before the printer list",
    "[PostProcessorEntry]"
)
{
    const std::string a{R"({"plugin":"x.a","version":"1.0.0"})"};
    const std::string b{R"({"plugin":"x.b","version":"1.0.0","enabled":false})"};
    const std::string c{R"({"plugin":"x.c","version":"1.0.0","params":{"n":1}})"};
    const std::string broken{R"({"plugin":"x.d"})"};
    const std::string broken_disabled{R"({"plugin":"bad id","enabled":false})"};

    const PostProcessorChain chain{
        chain_post_processor_entries({c, b, a, broken, broken_disabled}, {a, broken, c, a})
    };

    std::vector<std::string> ids;
    std::vector<PostProcessorEntryRef> refs;
    for (const ChainedPostProcessorEntry& chained : chain.entries) {
        ids.push_back(chained.entry.plugin);
        refs.push_back(chained.ref);
    }
    // Disabled entries are left out, duplicates are kept.
    CHECK(ids == std::vector<std::string>{"x.c", "x.a", "x.a", "x.c", "x.a"});
    CHECK(
        refs
        == std::vector<PostProcessorEntryRef>{
            {PostProcessorList::Print, 0},
            {PostProcessorList::Print, 2},
            {PostProcessorList::Printer, 0},
            {PostProcessorList::Printer, 2},
            {PostProcessorList::Printer, 3},
        }
    );
    // Invalid entries are reported with their position, a disabled one is not.
    REQUIRE(chain.invalid.size() == 2);
    CHECK(chain.invalid[0].ref == PostProcessorEntryRef{PostProcessorList::Print, 3});
    CHECK(chain.invalid[1].ref == PostProcessorEntryRef{PostProcessorList::Printer, 1});
    CHECK_FALSE(chain.invalid[0].message.empty());

    SECTION("an entry with a null character is invalid, also a disabled one")
    {
        const std::string tail{std::string{"\0", 1} + "garbage that is not JSON"};
        const PostProcessorChain with_nul{chain_post_processor_entries({a + tail, b + tail}, {})};
        CHECK(with_nul.entries.empty());
        REQUIRE(with_nul.invalid.size() == 2);
        CHECK(with_nul.invalid[0].ref == PostProcessorEntryRef{PostProcessorList::Print, 0});
        CHECK(with_nul.invalid[1].ref == PostProcessorEntryRef{PostProcessorList::Print, 1});
    }

    CHECK(config_key(PostProcessorList::Print) == "print_post_processors");
    CHECK(config_key(PostProcessorList::Printer) == "printer_post_processors");
}

TEST_CASE("The post-processor options are lists of entries", "[PostProcessorEntry]")
{
    for (const PostProcessorList list : {PostProcessorList::Print, PostProcessorList::Printer}) {
        const std::string name{config_key(list)};
        INFO(name);
        const auto& defs{get_defs_fdm().defs()};
        const auto it{std::ranges::find(defs, name, &ConfigItemDef::name)};
        REQUIRE(it != defs.end());
        CHECK(*it->type == typeid(std::vector<std::string>));
        const ConfigLocation location{
            list == PostProcessorList::Print ? FDMConfigLocation::Print : FDMConfigLocation::Printer
        };
        CHECK(it->location == location);
        // Shown in the settings by the list editor, so that a change makes the preset dirty; the
        // CLI has options of its own for the lists.
        CHECK(it->category != ConfigItemDef::Category::Hidden);
        CHECK(it->gui_type == ConfigItemDef::GUIType::post_processors);
        CHECK(it->cli == ConfigItemDef::nocli);
        CHECK(it->full_width);
    }
}

TEST_CASE("The short form of a post-processor entry is read strictly", "[PostProcessorEntry]")
{
    SECTION("Without a version")
    {
        const auto shorthand{PostProcessorShorthand::parse("com.example.tools.pause")};
        REQUIRE(shorthand.has_value());
        CHECK(shorthand->plugin == "com.example.tools.pause");
        CHECK_FALSE(shorthand->version.has_value());
        // The installed version is given to the entry, which is enabled without parameters.
        const PostProcessorEntry entry{shorthand->entry("1.2.0")};
        CHECK(
            entry.serialize()
            == R"({"plugin":"com.example.tools.pause","version":"1.2.0","enabled":true,"params":{}})"
        );
    }
    SECTION("With a version")
    {
        const auto shorthand{PostProcessorShorthand::parse("com.example.tools.pause@2.0.1")};
        REQUIRE(shorthand.has_value());
        CHECK(shorthand->plugin == "com.example.tools.pause");
        CHECK(shorthand->version == std::optional<std::string>{"2.0.1"});
        // The given version wins over the installed one.
        CHECK(shorthand->entry("1.2.0").version == "2.0.1");
        CHECK(PostProcessorEntry::parse(shorthand->entry("1.2.0").serialize()).has_value());
    }
    SECTION("Invalid text")
    {
        for (const std::string text :
             {"",
              "pause",
              "com.example..pause",
              ".com.example",
              "com.example.",
              "com.example/pause",
              "C:\\plugins\\pause.lua",
              "com.example.pause@",
              "com.example.pause@1.2",
              "com.example.pause@x.y.z",
              "com.example.pause@1.2.0@1.2.0",
              "@1.2.0"})
        {
            INFO(text);
            const auto shorthand{PostProcessorShorthand::parse(text)};
            REQUIRE_FALSE(shorthand.has_value());
            CHECK_FALSE(shorthand.error().empty());
        }
    }
}

TEST_CASE(
    "A post-processor entry on the command line is JSON when it starts with a brace",
    "[PostProcessorEntry]"
)
{
    CHECK(is_post_processor_json_text(valid_entry));
    CHECK(is_post_processor_json_text("  \n{"));
    // An invalid JSON entry is still an entry, kept as it is (D20).
    CHECK(is_post_processor_json_text("{not json"));
    CHECK_FALSE(is_post_processor_json_text("com.example.tools.pause"));
    CHECK_FALSE(is_post_processor_json_text(""));
    CHECK_FALSE(is_post_processor_json_text("   "));
}

TEST_CASE("post_process is a removed option", "[PostProcessorEntry]")
{
    const auto& defs{get_defs_fdm().defs()};
    CHECK(std::ranges::find(defs, "post_process", &ConfigItemDef::name) == defs.end());
    const std::optional<std::string_view> reason{removed_config_option_reason("post_process")};
    REQUIRE(reason.has_value());
    CHECK(reason->find("post-processor") != std::string_view::npos);
    CHECK_FALSE(removed_config_option_reason("layer_height").has_value());
    CHECK_FALSE(removed_config_option_reason("unknown_key").has_value());
}

TEST_CASE("An edited post-processor entry keeps what it does not know", "[PostProcessorEntry]")
{
    const auto disable = [](PostProcessorEntry& entry) { entry.enabled = false; };

    SECTION("a valid entry is changed")
    {
        const auto edited{edit_post_processor_entry(valid_entry, disable)};
        REQUIRE(edited);
        const auto entry{PostProcessorEntry::parse(*edited)};
        REQUIRE(entry);
        CHECK_FALSE(entry->enabled);
        CHECK(entry->plugin == "com.example.tools.pause");
        CHECK(entry->params.size() == 4);
        CHECK(is_disabled_post_processor_entry(*edited));
        CHECK_FALSE(is_disabled_post_processor_entry(valid_entry));
    }
    SECTION("the keys of a newer version stay")
    {
        const std::string newer{
            R"({"plugin":"com.example.tools.pause","version":"1.2.0","schedule":{"every":2},"note":"x"})"
        };
        const auto edited{edit_post_processor_entry(newer, disable)};
        REQUIRE(edited);
        CHECK(
            *edited
            == R"({"plugin":"com.example.tools.pause","version":"1.2.0","enabled":false,"params":{},"schedule":{"every":2},"note":"x"})"
        );
    }
    SECTION("an invalid entry cannot be edited")
    {
        for (const std::string text :
             {std::string{"not json"},
              std::string{R"({"plugin":"x","version":"1.2.0","enabled":false})"},
              std::string{R"({"version":"1.2.0"})"}})
        {
            INFO(text);
            CHECK_FALSE(edit_post_processor_entry(text, disable));
        }
    }
    SECTION("an edit which makes the entry invalid is refused")
    {
        const auto edited{edit_post_processor_entry(
            valid_entry,
            [](PostProcessorEntry& entry) { entry.version = "1.2"; }
        )};
        CHECK_FALSE(edited);
    }
    SECTION("an invalid entry may be disabled")
    {
        CHECK(is_disabled_post_processor_entry(R"({"plugin":"x","enabled":false})"));
        CHECK_FALSE(is_disabled_post_processor_entry(R"({"plugin":"x","enabled":"no"})"));
        CHECK_FALSE(is_disabled_post_processor_entry("[1]"));
        CHECK_FALSE(is_disabled_post_processor_entry("not json"));
    }
}

TEST_CASE(
    "A post-processor entry stores only UTF-8 texts and finite numbers",
    "[PostProcessorEntry]"
)
{
    PostProcessorEntry entry{*PostProcessorEntry::parse(valid_entry)};
    REQUIRE(entry.validate());

    SECTION("valid UTF-8 is stored")
    {
        // "°C", "€", "𝄞" and a text with every length of a UTF-8 sequence.
        for (const char* text :
             {"\xC2\xB0"
              "C",
              "\xE2\x82\xAC",
              "\xF0\x9D\x84\x9E",
              "a\xC3\xA9\xE2\x82\xAC\xF0\x9D\x84\x9E"})
        {
            entry.params.insert_or_assign("text", std::string{text});
            CHECK(entry.validate());
            CHECK(PostProcessorEntry::parse(entry.serialize())->params == entry.params);
        }
    }
    SECTION("a text which is not UTF-8 is refused, also in a name")
    {
        // Latin-1 "°C", a lone continuation byte, an overlong '/', a surrogate, above U+10FFFF and
        // a truncated sequence.
        for (const char* text :
             {"\xB0"
              "C",
              "\x80",
              "\xC0\xAF",
              "\xED\xA0\x80",
              "\xF4\x90\x80\x80",
              "\xE2\x82"})
        {
            INFO(text);
            entry.params.insert_or_assign("text", std::string{text});
            CHECK_FALSE(entry.validate());
            CHECK(post_processor_param_problem("text", std::string{text}));
            // Serialising never throws.
            CHECK_NOTHROW(entry.serialize());
            entry.params.erase("text");
            entry.params.insert_or_assign(std::string{text}, 1);
            CHECK_FALSE(entry.validate());
            entry.params.erase(std::string{text});
        }
        CHECK(entry.validate());
    }
    SECTION("a number which is not finite is refused")
    {
        for (const double number :
             {std::numeric_limits<double>::quiet_NaN(),
              std::numeric_limits<double>::infinity(),
              -std::numeric_limits<double>::infinity()})
        {
            entry.params.insert_or_assign("z", number);
            CHECK_FALSE(entry.validate());
        }
    }
    SECTION("an edit to a value which cannot be stored is refused, not thrown")
    {
        tl::expected<std::string, std::string> edited;
        CHECK_NOTHROW(
            edited = edit_post_processor_entry(
                valid_entry,
                [](PostProcessorEntry& e)
                { e.params.insert_or_assign("text", std::string{"\xB0"}); }
            )
        );
        REQUIRE_FALSE(edited);
        CHECK(edited.error().find("UTF-8") != std::string::npos);
        CHECK_NOTHROW(
            edited = edit_post_processor_entry(
                valid_entry,
                [](PostProcessorEntry& e)
                { e.params.insert_or_assign("z", std::numeric_limits<double>::quiet_NaN()); }
            )
        );
        REQUIRE_FALSE(edited);
        CHECK(edited.error().find("finite") != std::string::npos);
    }
}

TEST_CASE("A post-processing plan compares everything but the bundle files", "[PostProcessPlan]")
{
    PostProcessPlan plan;
    plan.entries.push_back(plan_entry("com.example.a"));
    PostProcessPlan same;
    same.entries.push_back(plan_entry("com.example.a"));
    // Other bytes of the files, the same content hash: the same plan.
    same.entries.front().bundle_files = std::make_shared<const PostProcessBundleFiles>(
        PostProcessBundleFiles{{"main.lua", "-- edited"}}
    );
    CHECK(plan == same);

    const auto changed = [&plan](const auto& change)
    {
        PostProcessPlan other{plan};
        change(other);
        return other != plan;
    };
    CHECK(changed([](PostProcessPlan& p) { p.entries.front().content_hash = "other"; }));
    CHECK(changed([](PostProcessPlan& p) { p.entries.front().params["z"] = 2.0; }));
    CHECK(changed([](PostProcessPlan& p) { p.entries.front().params["z"] = 1; }));
    CHECK(changed([](PostProcessPlan& p) { p.entries.front().bundle_version = "1.0.1"; }));
    CHECK(changed([](PostProcessPlan& p) { p.entries.front().title = "Other"; }));
    CHECK(changed([](PostProcessPlan& p) { p.entries.front().source.index = 1; }));
    CHECK(changed([](PostProcessPlan& p) { p.entries.front().thumbnail_sizes = {Size{8, 8}}; }));
    CHECK(changed([](PostProcessPlan& p) { p.entries.push_back(p.entries.front()); }));
    CHECK(changed([](PostProcessPlan& p) { p.errors.push_back({std::nullopt, "x", "missing"}); }));
    CHECK(
        changed([](PostProcessPlan& p) { p.warnings.push_back({std::nullopt, "x", "version"}); })
    );

    CHECK(PostProcessPlan{}.empty());
    CHECK_FALSE(plan.empty());
    PostProcessPlan only_errors;
    only_errors.errors.push_back({PostProcessorEntryRef{}, "x", "missing"});
    CHECK_FALSE(only_errors.empty());
}

TEST_CASE("A post-processing plan requests each thumbnail size once", "[PostProcessPlan]")
{
    PostProcessPlan plan;
    plan.entries.push_back(plan_entry("com.example.a", {Size{300, 300}, Size{16, 16}}));
    plan.entries.push_back(
        plan_entry("com.example.b", {Size{16, 16}, Size{48, 32}, Size{300, 300}})
    );
    CHECK(plan.thumbnail_sizes() == Sizes{Size{300, 300}, Size{16, 16}, Size{48, 32}});
    CHECK(PostProcessPlan{}.thumbnail_sizes().empty());
}
