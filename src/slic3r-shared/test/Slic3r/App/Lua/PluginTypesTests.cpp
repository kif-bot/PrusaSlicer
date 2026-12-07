#include "Slic3r/App/Lua/Plugin.hpp"
#include "Slic3r/App/Lua/PluginRegistry.hpp"
#include "Slic3r/Biz/Lua/LuaEngine.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"

#include <catch2/catch_test_macros.hpp>

#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/nowide/fstream.hpp>

#include <string>
#include <vector>

namespace fs = boost::filesystem;
using namespace Slic3r::App::Lua;

namespace {

struct RenderRequestScope : Slic3r::Biz::Platform::IRenderRequestHandler
{
    RenderRequestScope()
    {
        Slic3r::Biz::Platform::PlatformServices::instance().set_render_request_handler(this);
    }

    ~RenderRequestScope() override
    {
        Slic3r::Biz::Platform::PlatformServices::instance().set_render_request_handler(nullptr);
    }

    void request_render() override {}
};

void write_file(const fs::path& path, const std::string& content)
{
    boost::nowide::ofstream file{path};
    file << content;
}

// Uses the parts of the plugin sandbox that the pipeline profile restricts, so that this test
// fails if those restrictions leak into the engine of the existing plugin types.
constexpr const char* sandbox_probe = R"(
    math.randomseed()
    collectgarbage('collect')
    local finalized = setmetatable({}, {__gc = function() end})
    assert(type(string.dump) == 'function')
    assert(json == nil and base64 == nil)
)";

} // namespace

TEST_CASE("Existing plugin types load and run with the default engine", "[plugin][lua]")
{
    const fs::path root =
        fs::temp_directory_path() / fs::unique_path("slic3r-plugin-types-%%%%-%%%%");
    const fs::path bundle_dir = root / "com.test.types";
    fs::create_directories(bundle_dir);
    write_file(
        bundle_dir / "manifest.json",
        R"({"id":"com.test.types","version":"1.0.0","author":"tester","name":"Types",)"
        R"("license":"MIT","min_slicer_version":"3.0.0-alpha0","plugin_api_version":"1.0.0",)"
        R"("required_apis":{"project.plugin":"1.0.0","print.print_mode":"1.0.0"}})"
    );
    write_file(
        bundle_dir / "project.lua",
        std::string{R"(
info = {id = "project", type = "project.plugin", title = "Project", menu = "Test/Project",
        params = {{name = "count", type = "int", default = 2}}}
function execute(opts)
)"}
            + sandbox_probe
            +
            R"(
    local parts = {}
    for i = 1, opts.count do parts[#parts + 1] = string.rep("x", i) end
    return table.concat(parts, ",")
end
)"
    );
    write_file(
        bundle_dir / "mode.lua",
        std::string{R"(
info = {id = "mode", type = "print.print_mode", title = "Mode"}
function execute(opts)
)"}
            + sandbox_probe
            +
            R"(
    return {layer_height = 0.1}
end
)"
    );

    PluginRegistry registry;
    registry.scan(root.string(), false);

    const auto& plugins = registry.plugins();
    REQUIRE(plugins.count("com.test.types.project") == 1);
    REQUIRE(plugins.count("com.test.types.mode") == 1);
    const Plugin& project = plugins.at("com.test.types.project");
    const Plugin& mode    = plugins.at("com.test.types.mode");
    CHECK(project.meta().type == PluginType::ProjectPlugin);
    CHECK(project.meta().menu == std::vector<std::string>{"Test", "Project"});
    CHECK(mode.meta().type == PluginType::PrintMode);

    RenderRequestScope render_requests;
    {
        Slic3r::Biz::Lua::LuaEngine lua;
        const sol::object result = project.execute(lua, {{"count", 3}});
        REQUIRE(result.is<std::string>());
        CHECK(result.as<std::string>() == "x,xx,xxx");
    }
    {
        Slic3r::Biz::Lua::LuaEngine lua;
        const sol::object result = mode.execute(lua, {});
        REQUIRE(result.is<sol::table>());
        CHECK(result.as<sol::table>().get<double>("layer_height") == 0.1);
    }

    boost::system::error_code cleanup;
    fs::remove_all(root, cleanup);
}

// The checks of the post-processors are not applied to the other types: these entries load and
// run as before them.
TEST_CASE("Existing plugin types parse without the checks of post-processors", "[plugin][lua]")
{
    const fs::path root =
        fs::temp_directory_path() / fs::unique_path("slic3r-plugin-types-%%%%-%%%%");
    const fs::path bundle_dir = root / "com.test.legacy";
    fs::create_directories(bundle_dir);
    write_file(
        bundle_dir / "manifest.json",
        R"({"id":"com.test.legacy","version":"1.0.0","author":"tester","name":"Legacy",)"
        R"("license":"MIT","min_slicer_version":"3.0.0-alpha0","plugin_api_version":"1.0.0",)"
        R"("required_apis":{"project.plugin":"1.0.0","print.print_mode":"1.0.0"}})"
    );
    // An id that ends with a dot.
    write_file(
        bundle_dir / "dotted.lua",
        R"(info = {id = "generated.", type = "project.plugin", menu = "Test/Dotted"}
function execute(opts) return "dotted" end
)"
    );
    // A labeled parameter with an empty name.
    write_file(
        bundle_dir / "unnamed.lua",
        R"(info = {id = "unnamed", type = "project.plugin", menu = "Test/Unnamed",
        params = {{name = "", label = "Count", type = "int", default = 3}}}
function execute(opts) return "unnamed " .. tostring(opts[""]) end
)"
    );
    // A callable table as execute.
    write_file(
        bundle_dir / "callable.lua",
        R"(info = {id = "callable", type = "project.plugin", menu = "Test/Callable"}
execute = setmetatable({}, {__call = function(self, opts) return "callable" end})
)"
    );
    // A print mode with thumbnails larger than a post-processor may request.
    write_file(
        bundle_dir / "mode.lua",
        R"(info = {id = "mode", type = "print.print_mode", title = "Mode",
        thumbnails = {{w = 1024, h = 768}}}
function execute(opts) return {layer_height = 0.1} end
)"
    );

    PluginRegistry registry;
    registry.scan(root.string(), false);
    CHECK(registry.load_errors().empty());

    const auto& plugins = registry.plugins();
    CHECK(plugins.size() == 4);
    REQUIRE(plugins.count("com.test.legacy.generated.") == 1);
    REQUIRE(plugins.count("com.test.legacy.unnamed") == 1);
    REQUIRE(plugins.count("com.test.legacy.callable") == 1);
    REQUIRE(plugins.count("com.test.legacy.mode") == 1);
    CHECK(
        plugins.at("com.test.legacy.generated.").meta().menu
        == std::vector<std::string>{"Test", "Dotted"}
    );
    const PluginParamDefs& params{plugins.at("com.test.legacy.unnamed").meta().params};
    REQUIRE(params.size() == 1);
    CHECK(params.front().name.empty());
    CHECK(params.front().label == "Count");
    CHECK(params.front().type == "int");
    const PluginMeta& mode{plugins.at("com.test.legacy.mode").meta()};
    CHECK(mode.type == PluginType::PrintMode);
    // Thumbnails are read for post-processors only.
    CHECK(mode.thumbnails.empty());

    RenderRequestScope render_requests;
    const auto run = [&](const std::string& id, const PluginParamValueMap& opts = {})
    {
        Slic3r::Biz::Lua::LuaEngine lua;
        const sol::object result{plugins.at(id).execute(lua, opts)};
        return result.is<std::string>() ? result.as<std::string>() : std::string{};
    };
    CHECK(run("com.test.legacy.generated.") == "dotted");
    CHECK(run("com.test.legacy.unnamed", {{"", 3}}) == "unnamed 3");
    CHECK(run("com.test.legacy.callable") == "callable");
    {
        Slic3r::Biz::Lua::LuaEngine lua;
        const sol::object result = plugins.at("com.test.legacy.mode").execute(lua, {});
        REQUIRE(result.is<sol::table>());
        CHECK(result.as<sol::table>().get<double>("layer_height") == 0.1);
    }

    boost::system::error_code cleanup;
    fs::remove_all(root, cleanup);
}

// A post-processor in a bundle whose manifest does not require its API is dropped unread, as
// before the post-processors: fields that the parsers cannot read do not stop the scan.
TEST_CASE("A post-processor of a bundle without its API is dropped unread", "[plugin][lua]")
{
    const fs::path root =
        fs::temp_directory_path() / fs::unique_path("slic3r-plugin-types-%%%%-%%%%");
    const fs::path bundle_dir = root / "com.test.noapi";
    fs::create_directories(bundle_dir);
    write_file(
        bundle_dir / "manifest.json",
        R"({"id":"com.test.noapi","version":"1.0.0","author":"tester","name":"No API",)"
        R"("license":"MIT","min_slicer_version":"3.0.0-alpha0","plugin_api_version":"1.0.0",)"
        R"("required_apis":{"project.plugin":"1.0.0"}})"
    );
    const std::string process{"\nfunction process(gcode, ctx) end\n"};
    const auto post_processor = [&](const std::string& file, const std::string& fields)
    {
        write_file(
            bundle_dir / file,
            "info = {id = '"
                + fs::path{file}.stem().string()
                + "', type = 'gcode.post_processor', "
                + fields
                + "}"
                + process
        );
    };
    post_processor("table_default.lua", "params = {{name = 'p', type = 'string', default = {}}}");
    post_processor(
        "number_allowed.lua",
        "params = {{name = 'p', type = 'string', allowed_values = 5}}"
    );
    post_processor("table_menu.lua", "menu = {}");
    post_processor("valid.lua", "title = 'Valid'");
    // Any field it does not have raises.
    write_file(
        bundle_dir / "raising.lua",
        "info = setmetatable({id = 'raising', type = 'gcode.post_processor'},\n"
        "    {__index = function(_, key) error('no field ' .. key) end})"
            + process
    );
    write_file(
        bundle_dir / "project.lua",
        R"(info = {id = "project", type = "project.plugin", menu = "Test/Project"}
function execute(opts) return "project" end
)"
    );

    PluginRegistry registry;
    registry.scan(root.string(), false);

    // Only the project plugin is registered, and the bundle loads.
    CHECK(registry.load_errors().empty());
    REQUIRE(registry.plugins().size() == 1);
    CHECK(registry.plugins().contains("com.test.noapi.project"));
    REQUIRE(registry.plugin_bundles().size() == 1);
    CHECK(registry.plugin_bundles().front().load_error().empty());

    boost::system::error_code cleanup;
    fs::remove_all(root, cleanup);
}
