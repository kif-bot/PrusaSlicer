#include "Slic3r/App/Lua/Plugin.hpp"

#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Biz/Lua/LuaException.hpp"
#include "Slic3r/Biz/Expr/Parser.hpp"
#include "Slic3r/Log.hpp"

#include <fmt/format.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <ranges>
#include <boost/filesystem/path.hpp>
#include <boost/filesystem/operations.hpp>

namespace Slic3r::App::Lua {

namespace fs = boost::filesystem;

namespace {
const std::unordered_map<PluginType, std::string> PLUGIN_TYPE_NAMES = {
    {PluginType::ProjectPlugin, "project.plugin"},
    {PluginType::PrintMode, "print.print_mode"},
    {PluginType::GCodePostProcessor, "gcode.post_processor"}
};

// The largest width or height of a thumbnail, as the `thumbnails` config allows (below 1000).
constexpr int max_thumbnail_size{999};

std::string type_name(const sol::object& value)
{
    return lua_typename(value.lua_state(), static_cast<int>(value.get_type()));
}

// The path of the item `key` of the table at `path`, e.g. `info.params[1]`.
std::string item_path(const std::string& path, const sol::object& key)
{
    if (key.get_type() == sol::type::number) {
        return fmt::format("{}[{}]", path, key.as<double>());
    }
    if (key.get_type() == sol::type::string) {
        return fmt::format("{}.{}", path, key.as<std::string>());
    }
    return path + "[?]";
}

// The field `name` of `table` at `path` that the parser requires: a string that is not empty.
tl::expected<std::string, std::string>
required_string(const sol::table& table, const char* name, const std::string& path)
{
    const sol::object value{table[name]};
    const std::string field{path + "." + name};
    if (value.get_type() == sol::type::lua_nil) {
        return tl::unexpected{fmt::format("{} is missing", field)};
    }
    if (value.get_type() != sol::type::string) {
        return tl::unexpected{
            fmt::format("{} must be a string, not a {}", field, type_name(value))
        };
    }
    std::string text{value.as<std::string>()};
    if (text.empty()) {
        return tl::unexpected{fmt::format("{} is empty", field)};
    }
    return text;
}

// The width or height `name` of the thumbnail at `path`: an integer from 1 to
// max_thumbnail_size, checked before it is converted.
tl::expected<int, std::string>
thumbnail_size(const sol::table& size, const char* name, const std::string& path)
{
    const sol::object value{size[name]};
    const std::string field{path + "." + name};
    if (value.get_type() == sol::type::lua_nil) {
        return tl::unexpected{fmt::format("{} is missing", field)};
    }
    if (value.get_type() != sol::type::number) {
        return tl::unexpected{
            fmt::format("{} must be a number, not a {}", field, type_name(value))
        };
    }
    const double number{value.as<double>()};
    if (!(number >= 1 && number <= max_thumbnail_size) || std::floor(number) != number) {
        return tl::unexpected{fmt::format(
            "{} must be an integer from 1 to {}, not {}",
            field,
            max_thumbnail_size,
            number
        )};
    }
    return static_cast<int>(number);
}
} // namespace

tl::expected<PluginType, std::string> parse_plugin_type(std::string_view s)
{
    auto r = PLUGIN_TYPE_NAMES | std::views::values;
    const auto it = std::ranges::find(r, s);
    if (it == r.end()) {
        return tl::unexpected{fmt::format("Unknown plugin type: {}", s)};
    }
    return it.base()->first;
}

bool is_path_in_sandbox(
    const boost::filesystem::path& sandbox_path,
    const boost::filesystem::path& tested_path
)
{
    boost::system::error_code ec;

    // 1. Canonicalize the root
    fs::path canonical_root = fs::weakly_canonical(sandbox_path, ec);
    if (ec) {
        return false; // Root directory must exist and be accessible
    }

    // 2. Canonicalize the user-provided path
    // Use weakly_canonical to support paths to files that don't exist yet
    fs::path canonical_user = fs::weakly_canonical(tested_path, ec);
    if (ec) {
        return false;
    }

    // 3. Calculate relative path lexically
    // Note: lexically_relative does not touch the disk, so it doesn't take error_code
    fs::path relative = canonical_user.lexically_relative(canonical_root);

    // 4. Validate the result
    // An empty path or one starting with ".." indicates an escape
    if (relative.empty() || *relative.begin() == "..") {
        return false;
    }

    return true;
}

bool is_safe_path_component(std::string_view token)
{
    constexpr std::size_t max_len = 128;
    if (token.empty() || token.size() > max_len) {
        return false;
    }
    const auto is_alnum = [](unsigned char c) { return std::isalnum(c) != 0; };
    // Windows strips a trailing dot, so "foo." and "foo" would share one folder.
    if (!is_alnum(token.front()) || token.back() == '.') {
        return false;
    }
    return std::ranges::all_of(token, [&](unsigned char c) {
        return is_alnum(c) || c == '.' || c == '_' || c == '-' || c == '+';
    });
}

struct SafeFileResolver
{
    fs::path plugin_path;
    std::string operator()(const std::string& path) const
    {
        auto p = plugin_path.parent_path() / path;
        if (!is_secure_path(p)) {
            throw Biz::Lua::LuaException{
                fmt::format(
                    "Plugin '{}' uses insecure path {}",
                    plugin_path.string(),
                    path.c_str()
                ),
                plugin_path.string()
            };
        }
        return p.string();
    }

private:
    bool is_secure_path(const fs::path& user_path) const {
        const fs::path root = plugin_path.parent_path();
        return is_path_in_sandbox(root, user_path);
    }
};

Plugin::ParseResult
Plugin::parse(Biz::Lua::LuaEngine& lua, const std::string& bundle_id, const std::string& path)
{
    auto& state = lua.state();
    if (!state["info"].is<sol::table>()) {
        return tl::unexpected{"Missing info table"};
    }

    sol::table info = state["info"];
    PluginMeta meta;
    meta.id          = bundle_id + "." + info["id"].get<std::string>();
    auto type_result = parse_plugin_type(info["type"].get<std::string>());
    if (!type_result.has_value()) {
        return tl::unexpected{type_result.error()};
    }
    meta.type = type_result.value();
    if (meta.type == PluginType::GCodePostProcessor) {
        // Only the bundles that require the API have post-processors, and their entries are
        // parsed by parse_post_processor() from a plain copy of the metadata. Here, in a bundle
        // without the API, the entry is dropped unread, as before the post-processors.
        return tl::unexpected{"The manifest does not require the API gcode.post_processor"};
    }
    meta.title = info.get<std::optional<std::string>>("title");

    if (info["menu"].valid()) {
        std::vector<std::string> menu_items;
        std::string menu = info["menu"];
        for (const auto menu_item : std::views::split(menu, '/')) {
            menu_items.emplace_back(menu_item.begin(), menu_item.end());
        }
        meta.menu = std::move(menu_items);
    }

    if (info["params"].valid()) {
        sol::table args = info["params"];
        args.for_each(
            [&meta](const sol::object&, const sol::table& p)
            {
                auto name  = p.get<std::string>("name");
                auto label = p.get_or<std::string>("label", name);
                auto type  = p.get<std::string>("type");
                std::optional<PluginParamValue> value;
                if (p["default"].valid()) {
                    value = p.get<PluginParamValue>("default");
                }
                std::vector<std::string> allowed_values;
                if (auto in_vals = p["allowed_values"]; in_vals.valid()) {
                    allowed_values = in_vals.get<std::vector<std::string>>();
                }
                meta.params.emplace_back(name, label, type, value, allowed_values);
            }
        );
    }

    if (info["condition"].valid()) {
        if (!info["condition"].is<std::string>()) {
            return tl::unexpected{"The condition must be a string"};
        }
        try {
            meta.condition = Biz::Expr::Parser().parse(info["condition"].get<std::string>());
        } catch (const Biz::Expr::ParseError& e) {
            return tl::unexpected{fmt::format("Invalid condition: {}", e.what())};
        }
    }

    if (!state["execute"].is<sol::function>()) {
        return tl::unexpected{"Missing execute() function"};
    }

    return Plugin{path, bundle_id, meta};
}

Plugin::ParseResult Plugin::parse_post_processor(
    Biz::Lua::LuaEngine& lua,
    const std::string& bundle_id,
    const std::string& path
)
{
    auto& state = lua.state();
    if (const sol::object info{state["info"]}; info.get_type() != sol::type::table) {
        return tl::unexpected{fmt::format("info must be a table, not a {}", type_name(info))};
    }

    // The fields the parser requires are checked with their path: `id`, `type`, `process`, and
    // the `name` and `type` of each parameter.
    sol::table info = state["info"];
    PluginMeta meta;
    const auto id = required_string(info, "id", "info");
    if (!id) {
        return tl::unexpected{id.error()};
    }
    if (id->front() == '.' || id->back() == '.') {
        return tl::unexpected{fmt::format("info.id '{}' must not start or end with a dot", *id)};
    }
    meta.id         = bundle_id + "." + *id;
    const auto type = required_string(info, "type", "info");
    if (!type) {
        return tl::unexpected{type.error()};
    }
    if (*type != "gcode.post_processor") {
        return tl::unexpected{fmt::format("info.type '{}' is not gcode.post_processor", *type)};
    }
    meta.type  = PluginType::GCodePostProcessor;
    meta.title = info.get<std::optional<std::string>>("title");

    if (info["menu"].valid()) {
        std::vector<std::string> menu_items;
        std::string menu = info["menu"];
        for (const auto menu_item : std::views::split(menu, '/')) {
            menu_items.emplace_back(menu_item.begin(), menu_item.end());
        }
        meta.menu = std::move(menu_items);
    }

    if (const sol::object params{info["params"]}; params.valid()) {
        if (params.get_type() != sol::type::table) {
            return tl::unexpected{
                fmt::format("info.params must be a table, not a {}", type_name(params))
            };
        }
        for (const auto& [key, value] : params.as<sol::table>()) {
            const std::string path{item_path("info.params", key)};
            if (value.get_type() != sol::type::table) {
                return tl::unexpected{
                    fmt::format("{} must be a table, not a {}", path, type_name(value))
                };
            }
            const sol::table p{value.as<sol::table>()};
            const auto name = required_string(p, "name", path);
            if (!name) {
                return tl::unexpected{name.error()};
            }
            const auto param_type = required_string(p, "type", path);
            if (!param_type) {
                return tl::unexpected{param_type.error()};
            }
            auto label = p.get_or<std::string>("label", *name);
            std::optional<PluginParamValue> default_value;
            if (p["default"].valid()) {
                default_value = p.get<PluginParamValue>("default");
            }
            std::vector<std::string> allowed_values;
            if (auto in_vals = p["allowed_values"]; in_vals.valid()) {
                allowed_values = in_vals.get<std::vector<std::string>>();
            }
            meta.params.emplace_back(
                *name,
                label,
                *param_type,
                default_value,
                allowed_values,
                p.get_or<std::string>("unit", {})
            );
        }
    }

    if (const sol::object thumbnails{info["thumbnails"]}; thumbnails.valid()) {
        if (thumbnails.get_type() != sol::type::table) {
            return tl::unexpected{
                fmt::format("info.thumbnails must be a table, not a {}", type_name(thumbnails))
            };
        }
        for (const auto& [key, value] : thumbnails.as<sol::table>()) {
            const std::string path{item_path("info.thumbnails", key)};
            if (value.get_type() != sol::type::table) {
                return tl::unexpected{
                    fmt::format("{} must be a table, not a {}", path, type_name(value))
                };
            }
            const sol::table size{value.as<sol::table>()};
            const auto width = thumbnail_size(size, "w", path);
            if (!width) {
                return tl::unexpected{width.error()};
            }
            const auto height = thumbnail_size(size, "h", path);
            if (!height) {
                return tl::unexpected{height.error()};
            }
            meta.thumbnails.emplace_back(*width, *height);
        }
    }

    if (info["condition"].valid()) {
        if (!info["condition"].is<std::string>()) {
            return tl::unexpected{"The condition must be a string"};
        }
        try {
            meta.condition = Biz::Expr::Parser().parse(info["condition"].get<std::string>());
        } catch (const Biz::Expr::ParseError& e) {
            return tl::unexpected{fmt::format("Invalid condition: {}", e.what())};
        }
    }

    if (const sol::object entry{state["process"]}; entry.get_type() != sol::type::function) {
        return tl::unexpected{
            fmt::format("process must be a function, not a {}", type_name(entry))
        };
    }

    return Plugin{path, bundle_id, meta};
}

Plugin::Plugin(std::string path, std::string bundle_id, PluginMeta meta) :
    m_path(std::move(path)),
    m_bundle_id(std::move(bundle_id)),
    m_meta(std::move(meta))
{}

sol::object Plugin::execute(Biz::Lua::LuaEngine& lua, const PluginParamValueMap& params) const
{
    SafeFileResolver resolver{m_path};
    lua.set_path_resolver(resolver);

    try {
        lua.run_file(m_path);
    } catch (Biz::Lua::LuaException& e) {
        throw;
    } catch (std::exception& e) {
        throw Biz::Lua::LuaException{e.what(), m_path};
    }

    sol::table opts = lua.state().create_table();
    for (const auto& [name, value] : params) {
        opts[name] = value;
    }
    sol::protected_function fn = lua.state()["execute"];
    sol::object result;
    const sol::protected_function_result ret = fn(opts);
    lua.set_path_resolver(nullptr);
    if (!ret.valid()) {
        const sol::error err = ret;
        throw Biz::Lua::LuaException{err.what(), m_path};
    }
    result = ret;

    Biz::Platform::PlatformServices::instance().render_request_handler().request_render();

    return result;
}

}
