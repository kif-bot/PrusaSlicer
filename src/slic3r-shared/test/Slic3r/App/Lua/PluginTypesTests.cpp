#include "Slic3r/App/Lua/Plugin.hpp"
#include "Slic3r/App/Lua/PluginRegistry.hpp"
#include "Slic3r/Biz/Lua/LuaEngine.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"

#include <catch2/catch_test_macros.hpp>

#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/nowide/fstream.hpp>

#include <string>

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
