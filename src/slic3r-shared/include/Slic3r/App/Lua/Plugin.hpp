#pragma once

#include <variant>
#include <string>
#include <string_view>
#include <map>

#include <boost/filesystem/path.hpp>
#include <tl/expected.hpp>

#include "Slic3r/Biz/Lua/LuaEngine.hpp"
#include "Slic3r/Domain/Expr/ExprAst.hpp"
#include "Slic3r/Domain/Size.hpp"
#include "Slic3r/Domain/TextConfiguration.hpp"

namespace Slic3r::App::Lua {

enum class PluginType
{
    ProjectPlugin,
    PrintMode,
    /// `gcode.post_processor`: rewrites the G-code of a plate in its `process(gcode, ctx)` function.
    GCodePostProcessor
};

tl::expected<PluginType, std::string> parse_plugin_type(std::string_view s);

using PluginParamValue = std::variant<bool, int, double, std::string, Domain::FontDescriptor>;
using PluginParamValueMap = std::map<std::string, PluginParamValue>;

struct PluginParamDef
{
    std::string name;
    std::string label;
    std::string type;
    std::optional<PluginParamValue> default_value;
    std::vector<std::string> allowed_values;
    /// Unit shown next to the value, e.g. "mm" (display only).
    std::string unit;
};

using PluginParamDefs = std::vector<PluginParamDef>;

struct PluginMeta
{
    std::string id;
    PluginType type;
    std::optional<std::string> title;
    std::vector<std::string> menu;
    PluginParamDefs params;
    /// Printer compatibility, in the preset condition language over `printer.*`, `feeder.*` and
    /// `sheet.*` variables. No condition means compatible with every printer.
    std::optional<Domain::Expr::ExprAst> condition;
    /// Thumbnail sizes a G-code post-processor requests in addition to the configured ones.
    Domain::Sizes thumbnails;
};


class Plugin
{
public:
    const PluginMeta& meta() const { return m_meta; }
    PluginMeta& meta() { return m_meta; }
    const std::string& path() const { return m_path; }
    const std::string& bundle_id() const { return m_bundle_id; }

    sol::object execute(Biz::Lua::LuaEngine& lua, const PluginParamValueMap& params) const;

    using ParseResult = tl::expected<Plugin, std::string>;
    static ParseResult
    parse(Biz::Lua::LuaEngine& lua, const std::string& bundle_id, const std::string& path);

    /**
     * @brief Parses a `gcode.post_processor` of a bundle that requires its API, from the plain
     * copy of the metadata made by the discovery of that bundle; parse() drops this type.
     *
     * Unlike the other types, whose parsing is unchanged, every field it requires is checked,
     * with its path in the error: a non-empty `info.id` that does not start or end with a dot,
     * `info.type`, a `process` function, a non-empty `name` and `type` of each parameter, and
     * thumbnail sizes that are integers from 1 to 999.
     */
    static ParseResult parse_post_processor(
        Biz::Lua::LuaEngine& lua,
        const std::string& bundle_id,
        const std::string& path
    );

private:
    Plugin(std::string  path, std::string bundle_id, PluginMeta  meta);

private:
    std::string m_path;
    std::string m_bundle_id;
    PluginMeta m_meta;
};

bool is_path_in_sandbox(
    const boost::filesystem::path& sandbox_path,
    const boost::filesystem::path& tested_path
);

/**
 * @brief True if `token` can be used as a single path component without changing the
 * directory it is joined to: non-empty, starts with an alphanumeric character, does not
 * end with a dot and consists only of `[A-Za-z0-9._+-]`.
 */
bool is_safe_path_component(std::string_view token);

}
