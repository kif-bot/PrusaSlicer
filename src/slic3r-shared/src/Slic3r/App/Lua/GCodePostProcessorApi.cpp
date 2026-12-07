#include "GCodePostProcessorApi.hpp"

#include "Slic3r/App/Lua/ConfigValueToLua.hpp"
#include "Slic3r/Biz/Lua/LuaException.hpp"
#include "Slic3r/Biz/libpgcode/Types.hpp"
#include "Slic3r/Biz/libpgcode/Utils.hpp"
#include "Slic3r/Log.hpp"
#include "Slic3r/Version.hpp"

#include <boost/filesystem/path.hpp>
#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cmath>
#include <ctime>
#include <limits>
#include <map>
#include <utility>

namespace Slic3r::App::Lua {

namespace fs = boost::filesystem;
using Biz::libpgcode::GCodeWords;
using Biz::libpgcode::LineContext;
using Biz::libpgcode::LineContextTable;
using Biz::libpgcode::LineSource;
using Biz::libpgcode::LineView;
using Biz::libpgcode::LoopKind;
using Biz::libpgcode::MoveKind;
using Biz::Lua::LuaException;

namespace {

constexpr size_t NO_INDEX{std::numeric_limits<size_t>::max()};
// Lines read between two progress reports.
constexpr size_t PROGRESS_STEP{1 << 16};
// Warnings of a run reported one by one, the others are summarised.
constexpr size_t MAX_WARNINGS{20};

// ---- Names of the enums of the line contexts ------------------------------------------------

constexpr std::array<std::string_view, size_t(MoveKind::Count)> KIND_NAMES{
    "other",
    "extrude",
    "travel",
    "retract",
    "unretract",
    "wipe",
    "zhop",
};

constexpr std::array<std::string_view, size_t(LineSource::Count)> SOURCE_NAMES{
    "prologue",
    "epilogue",
    "generated",
    "start_gcode",
    "end_gcode",
    "before_layer_gcode",
    "layer_gcode",
    "tool_change_gcode",
    "filament_start_gcode",
    "filament_end_gcode",
    "color_change",
    "pause",
    "template",
    "custom_gcode",
    "between_objects",
    "wipe_tower",
    "post_processor",
};

constexpr std::array<std::string_view, size_t(LoopKind::Count)> LOOP_NAMES{
    "none",
    "contour",
    "hole",
};

// The ;TYPE: names of the roles the G-code generator writes, empty for None.
constexpr std::array<std::string_view, size_t(Domain::GCodeExtrusionRole::Count)> ROLE_NAMES{
    "",
    "Perimeter",
    "External perimeter",
    "Overhang perimeter",
    "Internal infill",
    "Solid infill",
    "Top solid infill",
    "Ironing",
    "Bridge infill",
    "Gap fill",
    "Skirt/Brim",
    "Support material",
    "Support material interface",
    "Wipe tower",
    "Custom",
};

std::string_view role_name(const Domain::GCodeExtrusionRole role)
{
    return ROLE_NAMES[size_t(role)];
}

std::optional<Domain::GCodeExtrusionRole> role_from_name(const std::string_view name)
{
    const auto it{std::ranges::find(ROLE_NAMES, name)};
    if (name.empty() || it == ROLE_NAMES.end()) {
        return std::nullopt;
    }
    return static_cast<Domain::GCodeExtrusionRole>(it - ROLE_NAMES.begin());
}

// ---- Argument checks --------------------------------------------------------------------------

bool is_nil(const sol::object& object)
{
    return !object.valid()
        || object.get_type() == sol::type::lua_nil
        || object.get_type() == sol::type::none;
}

std::string string_arg(const sol::object& object, const std::string_view what)
{
    if (object.get_type() != sol::type::string) {
        throw LuaException{fmt::format("{} must be a string", what)};
    }
    return object.as<std::string>();
}

double number_arg(const sol::object& object, const std::string_view what)
{
    if (object.get_type() != sol::type::number) {
        throw LuaException{fmt::format("{} must be a number", what)};
    }
    return object.as<double>();
}

int64_t integer_arg(const sol::object& object, const std::string_view what)
{
    const double value{number_arg(object, what)};
    if (std::floor(value) != value || std::abs(value) > 9.0e15) {
        throw LuaException{fmt::format("{} must be an integer", what)};
    }
    return static_cast<int64_t>(value);
}

sol::table table_arg(const sol::object& object, const std::string_view what)
{
    if (object.get_type() != sol::type::table) {
        throw LuaException{fmt::format("{} must be a table", what)};
    }
    return object.as<sol::table>();
}

// ---- A G-code line as seen by Lua -------------------------------------------------------------

/**
 * @brief The Lua `Line`: a line of the input (by index), or a line parsed from text.
 */
struct LuaLine
{
    // 0-based index in the input, NO_INDEX for gcode.parse_line().
    size_t index{NO_INDEX};
    // The text of a parsed line, `raw` points into it.
    std::shared_ptr<const std::string> owned;
    // Without the line end.
    std::string_view raw;
    std::optional<GCodeWords> words;

    const GCodeWords& parsed()
    {
        if (!words) {
            words = Biz::libpgcode::parse_gcode_words(raw);
        }
        return *words;
    }
};

std::string_view without_line_end(std::string_view line)
{
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) {
        line.remove_suffix(1);
    }
    return line;
}

LuaLine& line_arg(const sol::object& object)
{
    if (!object.is<LuaLine>()) {
        throw LuaException{"Expected a Line (use line:method(...))"};
    }
    return object.as<LuaLine&>();
}

int letter_arg(const sol::object& object)
{
    const std::string letter{string_arg(object, "The parameter")};
    if (letter.size() != 1 || !std::isalpha(static_cast<unsigned char>(letter.front()))) {
        throw LuaException{fmt::format("Invalid parameter name '{}', expected a letter", letter)};
    }
    return std::toupper(static_cast<unsigned char>(letter.front()));
}

// The text of a line with the parameters and the comment replaced (line:with{}).
std::string line_with(LuaLine& line, const sol::table& changes)
{
    std::map<char, std::optional<double>> parameters;
    std::optional<std::optional<std::string>> comment;
    for (const auto& [key, value] : changes) {
        const std::string name{string_arg(key, "A key of line:with")};
        if (name == "comment") {
            if (value.get_type() == sol::type::boolean && !value.as<bool>()) {
                comment = std::optional<std::string>{};
            } else {
                comment = string_arg(value, "comment");
            }
            continue;
        }
        const char letter{static_cast<char>(letter_arg(key))};
        if (value.get_type() == sol::type::boolean && !value.as<bool>()) {
            parameters[letter] = std::nullopt;
        } else {
            parameters[letter] = number_arg(value, fmt::format("Parameter {}", letter));
        }
    }

    const GCodeWords& words{line.parsed()};
    const std::string_view code{line.raw.substr(0, line.raw.find(';'))};
    // The words of the line: the command, then its parameters in their order.
    std::vector<std::string> pieces;
    if (!words.command.empty()) {
        pieces.emplace_back(words.command);
    }
    size_t pos{code.find(words.command)};
    pos = pos == std::string_view::npos ? code.size() : pos + words.command.size();
    const auto format_parameter = [](const char letter, const double value)
    { return letter + format_gcode_number(value, gcode_parameter_decimals(letter)); };
    std::map<char, std::optional<double>> remaining{parameters};
    while (pos < code.size()) {
        while (pos < code.size() && std::isspace(static_cast<unsigned char>(code[pos]))) {
            ++pos;
        }
        const size_t end{std::min(code.find_first_of(" \t", pos), code.size())};
        if (pos >= end) {
            break;
        }
        const std::string_view word{code.substr(pos, end - pos)};
        pos = end;
        const char letter{
            static_cast<char>(std::toupper(static_cast<unsigned char>(word.front())))
        };
        if (const auto change{remaining.find(letter)}; change == remaining.end()) {
            pieces.emplace_back(word);
        } else {
            if (change->second) {
                pieces.push_back(format_parameter(letter, *change->second));
            }
            remaining.erase(change);
        }
    }
    for (const auto& [letter, value] : remaining) {
        if (value) {
            pieces.push_back(format_parameter(letter, *value));
        }
    }
    const std::optional<std::string> new_comment{
        comment ? *comment :
                  (words.has_comment ? std::optional{std::string{words.comment}} : std::nullopt)
    };
    if (new_comment) {
        pieces.push_back(";" + *new_comment);
    }
    std::string text;
    for (const std::string& piece : pieces) {
        if (!text.empty()) {
            text += ' ';
        }
        text += piece;
    }
    return text;
}

// ---- Time ------------------------------------------------------------------------------------

std::tm local_time(const std::time_t time)
{
    std::tm result{};
#ifdef _WIN32
    localtime_s(&result, &time);
#else
    localtime_r(&time, &result);
#endif
    return result;
}

// The time variables of the placeholder parser for a fixed time, like
// PlaceholderParser::update_timestamp().
void set_timestamp(Biz::Parser::IO::Config& config, const std::time_t time)
{
    const std::tm t{local_time(time)};
    config.set(
        "timestamp",
        fmt::format(
            "{:04}{:02}{:02}-{:02}{:02}{:02}",
            1900 + t.tm_year,
            1 + t.tm_mon,
            t.tm_mday,
            t.tm_hour,
            t.tm_min,
            t.tm_sec
        )
    );
    config.set("year", int(1900 + t.tm_year));
    config.set("month", int(1 + t.tm_mon));
    config.set("day", int(t.tm_mday));
    config.set("hour", int(t.tm_hour));
    config.set("minute", int(t.tm_min));
    config.set("second", int(t.tm_sec));
}

void fnv1a(std::uint64_t& hash, const std::string_view bytes)
{
    for (const char c : bytes) {
        hash ^= static_cast<unsigned char>(c);
        hash *= 0x100000001b3ull;
    }
    // Separates consecutive fields.
    hash ^= 0xff;
    hash *= 0x100000001b3ull;
}

} // namespace

// ---- Public helpers ---------------------------------------------------------------------------

std::string format_gcode_number(const double value, const int decimals)
{
    if (!std::isfinite(value)) {
        throw LuaException{"A G-code number must be finite"};
    }
    if (decimals < 0 || decimals > 9) {
        throw LuaException{"The number of decimals must be 0 to 9"};
    }
    double scale{1.};
    for (int i = 0; i < decimals; ++i) {
        scale *= 10.;
    }
    const double scaled{std::round(value * scale)};
    if (std::abs(scaled) > 9.0e18) {
        throw LuaException{"The number is too large for G-code"};
    }
    const int64_t integer{static_cast<int64_t>(scaled)};
    std::string digits{std::to_string(integer < 0 ? -integer : integer)};
    if (digits.size() <= size_t(decimals)) {
        digits.insert(0, size_t(decimals) + 1 - digits.size(), '0');
    }
    std::string fraction{digits.substr(digits.size() - size_t(decimals))};
    while (!fraction.empty() && fraction.back() == '0') {
        fraction.pop_back();
    }
    std::string text{digits.substr(0, digits.size() - size_t(decimals))};
    if (!fraction.empty()) {
        text += '.' + fraction;
    }
    if (integer < 0) {
        text.insert(0, 1, '-');
    }
    return text;
}

int gcode_parameter_decimals(const char letter)
{
    return std::toupper(static_cast<unsigned char>(letter)) == 'E' ? 5 : 3;
}

std::uint64_t post_processor_seed(
    const std::string& plugin_id,
    const Domain::PostProcessorParams& params,
    std::uint64_t hash
)
{
    fnv1a(hash, plugin_id);
    for (const auto& [name, value] : params) {
        fnv1a(hash, name);
        fnv1a(
            hash,
            std::visit(
                []<typename T>(const T& v) -> std::string
                {
                    if constexpr (std::is_same_v<T, bool>) {
                        return v ? "b:true" : "b:false";
                    } else if constexpr (std::is_same_v<T, int>) {
                        return "i:" + std::to_string(v);
                    } else if constexpr (std::is_same_v<T, double>) {
                        // The bits, the same on every platform.
                        return "d:" + std::to_string(std::bit_cast<std::uint64_t>(v));
                    } else {
                        return "s:" + v;
                    }
                },
                value
            )
        );
    }
    return hash;
}

std::uint64_t post_process_plan_seed(const Domain::PostProcessPlan& plan)
{
    std::uint64_t hash{0xcbf29ce484222325ull};
    for (const Domain::PostProcessPlanEntry& entry : plan.entries) {
        fnv1a(hash, entry.content_hash);
        hash = post_processor_seed(entry.plugin_id, entry.params, hash);
    }
    return hash;
}

// ---- The run ----------------------------------------------------------------------------------

struct PostProcessorRun::Impl
{
    Impl(PostProcessorRun& owner, PostProcessorRunSetup setup) :
        owner(owner),
        setup(std::move(setup)),
        body(this->setup.body),
        entry(this->setup.plan.entries.at(this->setup.entry_index)),
        contexts(body.has_contexts())
    {
        if (contexts) {
            out_table = std::make_shared<LineContextTable>(*body.context_table());
        }
        progress_step = std::max<size_t>(PROGRESS_STEP, body.size() / 100);
        next_progress = progress_step;
    }

    PostProcessorRun& owner;
    PostProcessorRunSetup setup;
    const LineView& body;
    const Domain::PostProcessPlanEntry& entry;
    const bool contexts;
    std::optional<sol::state_view> lua;

    // Lua tables of the contexts and the objects, created on first use.
    std::unordered_map<uint32_t, sol::table> context_tables;
    std::vector<sol::object> object_tables;
    sol::object read_only_newindex;
    sol::object next_function;
    sol::object line_get;
    sol::object line_has;
    sol::object line_with;
    sol::table modules;
    sol::object input;
    sol::table ctx;

    std::optional<Biz::libpgcode::ModalStateIndex> state_index;

    struct LayerRange
    {
        int32_t index;
        float z;
        int32_t object;
        // 0-based, inclusive.
        size_t first;
        size_t last;
    };

    std::optional<std::vector<LayerRange>> layer_ranges;

    // The output.
    std::string out_text;
    std::vector<uint32_t> out_ids;
    std::shared_ptr<LineContextTable> out_table;
    // Context of the last line passed to keep / keep_range.
    std::optional<uint32_t> last_kept;
    // Output lines written by write(), their kinds are derived from their text at the end.
    std::vector<size_t> written;
    size_t out_lines{0};

    std::vector<std::string> warnings;
    std::set<std::string> warning_set;
    size_t suppressed_warnings{0};

    std::optional<Biz::Parser::PlaceholderParser::ContextData> render_context;

    size_t read_until{0};
    size_t progress_step{PROGRESS_STEP};
    size_t next_progress{PROGRESS_STEP};

    sol::state_view state() const
    {
        return *lua;
    }

    void read(const size_t index)
    {
        if (index + 1 > read_until) {
            read_until = index + 1;
            if (read_until >= next_progress && setup.progress) {
                next_progress = read_until + progress_step;
                setup.progress(float(read_until) / float(std::max<size_t>(body.size(), 1)));
            }
        }
    }

    // The 0-based index of a 1-based line number of the input.
    size_t line_index(const sol::object& object, const std::string_view what) const
    {
        const int64_t number{integer_arg(object, what)};
        if (number < 1 || size_t(number) > body.size()) {
            throw LuaException{fmt::format(
                "{} {} is out of range, the input has {} lines",
                what,
                number,
                body.size()
            )};
        }
        return size_t(number - 1);
    }

    sol::object make_line(const size_t index)
    {
        read(index);
        return sol::
            make_object(state(), LuaLine{.index = index, .raw = without_line_end(body[index])});
    }

    sol::object read_only(const sol::table& data)
    {
        sol::table proxy{state().create_table()};
        sol::table meta{state().create_table()};
        meta["__index"]     = data;
        meta["__newindex"]  = read_only_newindex;
        meta["__metatable"] = false;
        meta["__pairs"]     = [next = next_function, data](const sol::object&)
        { return std::make_tuple(next, data, sol::lua_nil); };
        proxy[sol::metatable_key] = meta;
        return proxy;
    }

    sol::object object_table(const int32_t object)
    {
        if (object < 0 || size_t(object) >= body.objects().size()) {
            return sol::make_object(state(), sol::lua_nil);
        }
        if (object_tables.empty()) {
            for (const Biz::libpgcode::ObjectInfo& info : body.objects()) {
                sol::table data{state().create_table()};
                data["id"]       = info.id;
                data["name"]     = info.name;
                data["instance"] = info.instance;
                data["bbox"]     = state().create_table_with(
                    "min",
                    state().create_table_with(
                        "x",
                        info.bbox.min.x(),
                        "y",
                        info.bbox.min.y(),
                        "z",
                        info.bbox.min.z()
                    ),
                    "max",
                    state().create_table_with(
                        "x",
                        info.bbox.max.x(),
                        "y",
                        info.bbox.max.y(),
                        "z",
                        info.bbox.max.z()
                    )
                );
                object_tables.push_back(read_only(data));
            }
        }
        return object_tables[size_t(object)];
    }

    sol::object context_table(const size_t index)
    {
        if (!contexts) {
            return read_only(state().create_table());
        }
        const uint32_t id{body.context_id(index)};
        if (const auto it{context_tables.find(id)}; it != context_tables.end()) {
            return it->second;
        }
        const LineContext& c{body.context(index)};
        sol::table data{state().create_table()};
        if (c.layer >= 0) {
            data["layer"] = c.layer;
            data["z"]     = c.z;
        }
        if (const std::string_view role{role_name(c.role)}; !role.empty()) {
            data["role"] = role;
        }
        data["kind"]   = KIND_NAMES[size_t(c.kind)];
        data["object"] = object_table(c.object);
        if (c.tool >= 0) {
            data["tool"] = c.tool;
        }
        data["source"] = SOURCE_NAMES[size_t(c.source)];
        if (c.source_plugin > 0) {
            data["source_plugin"] = c.source_plugin;
        }
        if (c.loop != LoopKind::None) {
            data["loop"] = LOOP_NAMES[size_t(c.loop)];
        }
        if (c.perimeter_depth >= 0) {
            data["perimeter_depth"] = c.perimeter_depth;
        }
        if (c.perimeter_ordinal >= 0) {
            data["perimeter_ordinal"] = c.perimeter_ordinal;
        }
        if (c.island >= 0) {
            data["island"] = c.island;
        }
        sol::table proxy{read_only(data).as<sol::table>()};
        context_tables.emplace(id, proxy);
        return proxy;
    }

    sol::object state_table(const size_t index)
    {
        if (!state_index) {
            state_index.emplace(body);
        }
        const Biz::libpgcode::ModalState& s{state_index->before(index).state()};
        sol::table table{state().create_table()};
        table["x"]            = s.x;
        table["y"]            = s.y;
        table["z"]            = s.z;
        table["e"]            = s.e;
        table["f"]            = s.f;
        table["absolute_xyz"] = s.absolute_xyz;
        table["absolute_e"]   = s.absolute_e;
        table["fan"]          = s.fan;
        if (s.tool >= 0) {
            table["tool"] = s.tool;
        }
        return table;
    }

    sol::object line_field(LuaLine& line, const sol::object& key)
    {
        sol::state_view lua{state()};
        if (key.get_type() != sol::type::string) {
            return sol::make_object(lua, sol::lua_nil);
        }
        const std::string name{key.as<std::string>()};
        if (name.size() == 1 && std::isalpha(static_cast<unsigned char>(name.front()))) {
            if (const std::optional<double> value{line.parsed().get(name.front())}) {
                return sol::make_object(lua, *value);
            }
            return sol::make_object(lua, sol::lua_nil);
        }
        if (name == "index") {
            return line.index == NO_INDEX ?
                sol::make_object(lua, sol::lua_nil) :
                sol::make_object(lua, line.index + 1);
        }
        if (name == "raw") {
            return sol::make_object(lua, line.raw);
        }
        if (name == "cmd") {
            const GCodeWords& words{line.parsed()};
            return words.command.empty() ?
                sol::make_object(lua, sol::lua_nil) :
                sol::make_object(lua, words.command);
        }
        if (name == "comment") {
            const GCodeWords& words{line.parsed()};
            return words.has_comment ?
                sol::make_object(lua, words.comment) :
                sol::make_object(lua, sol::lua_nil);
        }
        if (name == "ctx") {
            return line.index == NO_INDEX ?
                sol::make_object(lua, sol::lua_nil) :
                context_table(line.index);
        }
        if (name == "state") {
            return line.index == NO_INDEX ?
                sol::make_object(lua, sol::lua_nil) :
                state_table(line.index);
        }
        if (name == "get") {
            return line_get;
        }
        if (name == "has") {
            return line_has;
        }
        if (name == "with") {
            return line_with;
        }
        return sol::make_object(lua, sol::lua_nil);
    }

    const std::vector<LayerRange>& layers()
    {
        if (layer_ranges) {
            return *layer_ranges;
        }
        layer_ranges.emplace();
        if (!contexts) {
            return *layer_ranges;
        }
        const auto sequential_value{setup.input.config.values().find("complete_objects")};
        const bool sequential{
            sequential_value != setup.input.config.values().end()
            && sequential_value->second.get<bool>()
        };
        std::optional<uint32_t> previous_id;
        for (size_t i = 0; i < body.size(); ++i) {
            const uint32_t id{body.context_id(i)};
            if (id == previous_id) {
                continue;
            }
            previous_id = id;
            const LineContext& c{body.context(i)};
            if (!layer_ranges->empty() && layer_ranges->back().index == c.layer) {
                if (sequential && layer_ranges->back().object < 0) {
                    layer_ranges->back().object = c.object;
                }
                continue;
            }
            if (!layer_ranges->empty()) {
                layer_ranges->back().last = i - 1;
            }
            if (c.layer >= 0) {
                layer_ranges->push_back(
                    LayerRange{
                        .index  = c.layer,
                        .z      = c.z,
                        .object = sequential ? c.object : -1,
                        .first  = i,
                        .last   = body.size() - 1,
                    }
                );
            } else if (!layer_ranges->empty()) {
                // Lines before the first layer or between the objects of a sequential print.
                layer_ranges->push_back(LayerRange{.index = c.layer, .first = i});
            }
        }
        if (!layer_ranges->empty()) {
            layer_ranges->back().last = body.size() - 1;
        }
        std::erase_if(*layer_ranges, [](const LayerRange& range) { return range.index < 0; });
        return *layer_ranges;
    }

    sol::table layer_table(const LayerRange& range)
    {
        sol::table table{state().create_table()};
        table["index"]  = range.index;
        table["z"]      = range.z;
        table["object"] = object_table(range.object);
        table["first"]  = range.first + 1;
        table["last"]   = range.last + 1;
        return table;
    }

    // ---- Output ----

    void check_output_limit()
    {
        if (setup.output_limit > 0 && out_text.size() > setup.output_limit) {
            fail(
                fmt::format(
                    "The output exceeded the limit of {} MiB. The limit can be raised in the "
                    "preferences (0 means unlimited).",
                    (setup.output_limit + (1 << 20) - 1) >> 20
                ),
                {}
            );
        }
    }

    void keep(const size_t first, const size_t last)
    {
        const std::string_view first_line{body[first]};
        const std::string_view last_line{body[last]};
        out_text.append(
            first_line.data(),
            size_t(last_line.data() + last_line.size() - first_line.data())
        );
        if (contexts) {
            const std::vector<uint32_t>& ids{body.context_ids()};
            out_ids.insert(out_ids.end(), ids.begin() + first, ids.begin() + last + 1);
            last_kept = ids[last];
        }
        out_lines += last - first + 1;
        read(last);
        check_output_limit();
    }

    LineContext written_context(const sol::object& overrides)
    {
        LineContext c{
            last_kept ? (*out_table)[*last_kept] : (body.empty() ? LineContext{} : body.context(0))
        };
        c.source        = LineSource::PostProcessor;
        c.source_plugin = static_cast<uint16_t>(setup.entry_index + 1);
        c.kind          = MoveKind::Other;
        if (is_nil(overrides)) {
            return c;
        }
        for (const auto& [key, value] : table_arg(overrides, "The context overrides")) {
            const std::string name{string_arg(key, "A context field")};
            const bool none{value.get_type() == sol::type::boolean && !value.as<bool>()};
            const auto int_value = [&](const int64_t lowest, const int64_t highest) -> int64_t
            {
                if (none) {
                    return -1;
                }
                const int64_t v{integer_arg(value, name)};
                if (v < lowest || v > highest) {
                    throw LuaException{fmt::format("{} {} is out of range", name, v)};
                }
                return v;
            };
            if (name == "role") {
                if (none) {
                    c.role = Domain::GCodeExtrusionRole::None;
                } else {
                    const std::string role{string_arg(value, "role")};
                    const std::optional<Domain::GCodeExtrusionRole> parsed{role_from_name(role)};
                    if (!parsed) {
                        throw LuaException{fmt::format("Unknown role '{}'", role)};
                    }
                    c.role = *parsed;
                }
            } else if (name == "layer") {
                c.layer = int32_t(int_value(-1, std::numeric_limits<int32_t>::max()));
            } else if (name == "z") {
                c.z = float(number_arg(value, "z"));
            } else if (name == "object") {
                c.object = object_index(value, none);
            } else if (name == "tool") {
                c.tool = int16_t(int_value(-1, std::numeric_limits<int16_t>::max()));
            } else if (name == "loop") {
                if (none) {
                    c.loop = LoopKind::None;
                } else {
                    const std::string loop{string_arg(value, "loop")};
                    const auto it{std::ranges::find(LOOP_NAMES, loop)};
                    if (it == LOOP_NAMES.end()) {
                        throw LuaException{fmt::format("Unknown loop '{}'", loop)};
                    }
                    c.loop = static_cast<LoopKind>(it - LOOP_NAMES.begin());
                }
            } else if (name == "perimeter_depth") {
                c.perimeter_depth = int16_t(int_value(-1, std::numeric_limits<int16_t>::max()));
            } else if (name == "perimeter_ordinal") {
                c.perimeter_ordinal = int16_t(int_value(-1, std::numeric_limits<int16_t>::max()));
            } else if (name == "island") {
                c.island = int32_t(int_value(-1, std::numeric_limits<int32_t>::max()));
            } else {
                throw LuaException{fmt::format("The context field '{}' cannot be set", name)};
            }
        }
        return c;
    }

    // The index into the object table of an object given as an index of ctx.objects (1-based) or
    // as a table with its id and instance.
    int32_t object_index(const sol::object& value, const bool none) const
    {
        if (none) {
            return -1;
        }
        const Biz::libpgcode::ObjectTable& objects{body.objects()};
        if (value.get_type() == sol::type::number) {
            const int64_t index{integer_arg(value, "object")};
            if (index < 1 || size_t(index) > objects.size()) {
                throw LuaException{fmt::format("object {} is out of range", index)};
            }
            return int32_t(index - 1);
        }
        const sol::table object{table_arg(value, "object")};
        const sol::object id{object["id"]};
        const sol::object instance{object["instance"]};
        const int64_t object_id{integer_arg(id, "object.id")};
        const int64_t instance_id{integer_arg(instance, "object.instance")};
        for (size_t i = 0; i < objects.size(); ++i) {
            if (objects[i].id == object_id && objects[i].instance == instance_id) {
                return int32_t(i);
            }
        }
        throw LuaException{"Unknown object"};
    }

    void write(const sol::object& text_or_line, const sol::object& overrides)
    {
        std::string text;
        if (text_or_line.is<LuaLine>()) {
            text = std::string{text_or_line.as<LuaLine&>().raw};
        } else {
            text = string_arg(text_or_line, "out:write() text");
        }
        if (!text.empty() && text.back() == '\n') {
            text.pop_back();
        }
        std::optional<uint32_t> id;
        if (contexts) {
            id = out_table->intern(written_context(overrides));
        } else if (!is_nil(overrides)) {
            written_context(overrides);
        }
        size_t begin{0};
        while (true) {
            const size_t end{text.find('\n', begin)};
            std::string_view line{std::string_view{text}.substr(
                begin,
                end == std::string::npos ? std::string::npos : end - begin
            )};
            if (!line.empty() && line.back() == '\r') {
                line.remove_suffix(1);
            }
            out_text.append(line);
            out_text += '\n';
            if (id) {
                out_ids.push_back(*id);
            }
            written.push_back(out_lines);
            ++out_lines;
            if (end == std::string::npos) {
                break;
            }
            begin = end + 1;
        }
        check_output_limit();
    }

    LineView take_output()
    {
        if (out_text.empty()) {
            return LineView{};
        }
        LineView output{std::move(out_text)};
        if (contexts && out_ids.size() == output.size()) {
            // The move kinds of the written lines, from their text and the state before them.
            Biz::libpgcode::ModalStateScanner scanner;
            size_t next_written{0};
            const size_t until{written.empty() ? 0 : written.back() + 1};
            for (size_t i = 0; i < until; ++i) {
                const GCodeWords words{Biz::libpgcode::parse_gcode_words(output[i])};
                if (next_written < written.size() && written[next_written] == i) {
                    ++next_written;
                    LineContext c{(*out_table)[out_ids[i]]};
                    c.kind =
                        Biz::libpgcode::derive_move_kind(words, scanner.state(), scanner.in_wipe());
                    out_ids[i] = out_table->intern(c);
                }
                scanner.apply(words);
            }
            output.set_contexts(std::move(out_table), std::move(out_ids));
        }
        output.set_objects(body.objects());
        return output;
    }

    // ---- ctx ----

    void fail(std::string message, std::string location)
    {
        if (!owner.m_failure) {
            owner.m_failure = Failure{std::move(message), std::move(location)};
        }
        throw LuaException{owner.m_failure->message};
    }

    void warn(std::string message)
    {
        if (warning_set.contains(message)) {
            return;
        }
        if (warnings.size() >= MAX_WARNINGS) {
            ++suppressed_warnings;
            return;
        }
        warning_set.insert(message);
        warnings.push_back(std::move(message));
    }

    std::string render(const std::string& templ, const sol::object& vars, const unsigned tool)
    {
        const Biz::Parser::PlaceholderParser* parser{setup.input.placeholder_parser};
        if (parser == nullptr) {
            throw LuaException{"ctx.render() is not available"};
        }
        if (!render_context) {
            render_context.emplace();
            render_context->rng = std::mt19937{
                static_cast<std::mt19937::result_type>(post_process_plan_seed(setup.plan))
            };
            render_context->global_config = std::make_unique<Biz::Parser::IO::Config>();
        }
        Biz::Parser::IO::Config overrides;
        set_timestamp(overrides, setup.input.slicing_time);
        if (!is_nil(vars)) {
            for (const auto& [key, value] : table_arg(vars, "The variables")) {
                const std::string name{string_arg(key, "A variable name")};
                switch (value.get_type()) {
                case sol::type::boolean:
                    overrides.set(name, value.as<bool>());
                    break;
                case sol::type::string:
                    overrides.set(name, value.as<std::string>());
                    break;
                case sol::type::number: {
                    const double number{value.as<double>()};
                    if (std::floor(number) == number && std::abs(number) < 2.0e9) {
                        overrides.set(name, int(number));
                    } else {
                        overrides.set(name, number);
                    }
                    break;
                }
                default:
                    throw LuaException{
                        fmt::format("The variable {} must be a boolean, a number or a string", name)
                    };
                }
            }
        }
        try {
            return parser->process(templ, tool, &overrides, nullptr, &*render_context);
        } catch (const std::exception& e) {
            throw LuaException{fmt::format("ctx.render() failed: {}", e.what())};
        }
    }

    std::string config_string(const std::string& key) const
    {
        const auto it{setup.input.config.values().find(key)};
        return it == setup.input.config.values().end() ?
            std::string{} :
            it->second.get<std::string>();
    }

    std::string pause_block(const sol::object& text_object)
    {
        const std::string text{
            is_nil(text_object) ? std::string{} : string_arg(text_object, "text")
        };
        using Biz::libpgcode::CustomTags;
        using Biz::libpgcode::Tags;
        std::string block{";" + std::string{Biz::libpgcode::reserved_tag(Tags::Pause_Print)}};
        if (!text.empty()) {
            block += "\n;"
                + std::string{Biz::libpgcode::custom_tag(CustomTags::Pause_Print_Message)}
                + text
                + "\nM117 "
                + text;
        }
        block += custom_block("pause_print_gcode", 0);
        return block;
    }

    std::string color_change_block(
        const sol::object& text_object,
        const sol::object& tool_object,
        const sol::object& color_object
    )
    {
        const std::string text{
            is_nil(text_object) ? std::string{} : string_arg(text_object, "text")
        };
        const int64_t tool{is_nil(tool_object) ? 0 : integer_arg(tool_object, "tool")};
        if (tool < 0 || tool > 255) {
            throw LuaException{"tool must be 0 to 255"};
        }
        std::string block{
            ";"
            + std::string{Biz::libpgcode::reserved_tag(Biz::libpgcode::Tags::Color_Change)}
            + ",T"
            + std::to_string(tool)
        };
        if (!is_nil(color_object)) {
            const std::string color{string_arg(color_object, "color")};
            if (!Biz::libpgcode::is_valid_color(color)) {
                throw LuaException{"color must be #RRGGBB"};
            }
            block += "," + color;
        }
        if (!text.empty()) {
            block += "\nM117 " + text;
        }
        block += custom_block("color_change_gcode", unsigned(tool));
        return block;
    }

    // A custom G-code of the config rendered for a tool, with a leading line break; empty if
    // the config has none.
    std::string custom_block(const std::string& key, const unsigned tool)
    {
        const std::string templ{config_string(key)};
        if (templ.empty()) {
            return {};
        }
        std::string text{templ};
        if (setup.input.placeholder_parser != nullptr) {
            sol::table vars{state().create_table()};
            vars["color_change_extruder"] = int(tool);
            text                          = render(templ, vars, tool);
        }
        while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
            text.pop_back();
        }
        return text.empty() ? std::string{} : "\n" + text;
    }

    sol::table stats_table()
    {
        sol::state_view lua{state()};
        sol::table stats{lua.create_table()};
        const auto add_times =
            [&](const Domain::TimeStatistics& normal,
                const std::optional<Domain::TimeStatistics>& silent)
        {
            stats["time_normal"] = normal.time;
            if (silent) {
                stats["time_stealth"] = silent->time;
            }
        };
        std::visit(
            [&]<typename T>(const T& s)
            {
                if constexpr (std::is_same_v<T, Domain::FullPrintStatistics>) {
                    add_times(s.normal_mode_time, s.silent_mode_time);
                    stats["filament_used_mm"] = sol::as_table(s.used_filament_per_extruder_mm);
                    stats["filament_used_g"]  = sol::as_table(s.used_filament_per_extruder_g);
                } else {
                    add_times(s.normal_mode_time, s.silent_mode_time);
                    stats["filament_used_mm"] = lua.create_table();
                    stats["filament_used_g"]  = lua.create_table();
                }
            },
            setup.input.stats
        );
        stats["layer_times"] = sol::as_table(setup.input.layer_times);
        std::vector<float> layer_z;
        for (const LayerRange& range : layers()) {
            layer_z.push_back(range.z);
        }
        stats["layer_count"] = layer_z.size();
        stats["layer_z"]     = sol::as_table(std::move(layer_z));
        return stats;
    }

    void register_require(Biz::Lua::LuaEngine& engine)
    {
        modules = state().create_table();
        const fs::path script_dir{fs::path{entry.script}.parent_path()};
        const sol::reference handler{engine.message_handler()};
        state()["require"] = [this, script_dir, handler](const sol::object& name_object)
        {
            const std::string name{string_arg(name_object, "The module name")};
            if (const sol::object cached{modules[name]}; !is_nil(cached)) {
                return cached;
            }
            std::string relative{name};
            if (!relative.ends_with(".lua")) {
                std::ranges::replace(relative, '.', '/');
                relative += ".lua";
            }
            const std::string path{(script_dir / relative).lexically_normal().generic_string()};
            const Domain::PostProcessBundleFiles& files{*entry.bundle_files};
            const auto file{files.find(path)};
            if (path.starts_with("..") || fs::path{relative}.is_absolute() || file == files.end()) {
                throw LuaException{fmt::format("Module '{}' not found", name)};
            }
            sol::load_result loaded{state().load(file->second, "@" + path)};
            if (!loaded.valid()) {
                const sol::error error = loaded;
                throw LuaException{error.what()};
            }
            const sol::protected_function chunk{loaded.get<sol::function>(), handler};
            const sol::protected_function_result result{chunk(name)};
            if (!result.valid()) {
                const sol::error error = result;
                throw LuaException{error.what()};
            }
            sol::object value{result.get<sol::object>()};
            if (is_nil(value)) {
                value = sol::make_object(state(), true);
            }
            modules[name] = value;
            return value;
        };
    }

    // The functions of the `gcode` module, also members of the input object.
    void set_module_functions(sol::table module)
    {
        module.set_function(
            "parse_line",
            [this](const sol::object& text) -> sol::object
            {
                std::string line{string_arg(text, "The line")};
                line.resize(std::min(line.size(), line.find('\n')));
                auto owned = std::make_shared<const std::string>(std::move(line));
                const std::string_view raw{without_line_end(*owned)};
                return sol::make_object(state(), LuaLine{.owned = std::move(owned), .raw = raw});
            }
        );
        module.set_function(
            "format_number",
            [](const sol::object& value, const sol::object& decimals)
            {
                return format_gcode_number(
                    number_arg(value, "The number"),
                    int(integer_arg(decimals, "The number of decimals"))
                );
            }
        );
        module.set_function(
            "pause_block",
            [this](const sol::object& text) { return pause_block(text); }
        );
        module.set_function(
            "color_change_block",
            [this](const sol::object& text, const sol::object& tool, const sol::object& color)
            { return color_change_block(text, tool, color); }
        );
    }
};

namespace {

// The input `gcode` of process().
struct LuaInput
{
    PostProcessorRun::Impl* impl;
};

PostProcessorRun::Impl& input_arg(const sol::object& object)
{
    if (!object.is<LuaInput>()) {
        throw LuaException{"Expected the G-code input (use gcode:method(...))"};
    }
    return *object.as<LuaInput&>().impl;
}

} // namespace

PostProcessorRun::PostProcessorRun(PostProcessorRunSetup setup) :
    m_impl(std::make_unique<Impl>(*this, std::move(setup)))
{}

PostProcessorRun::~PostProcessorRun() = default;

void PostProcessorRun::register_api(Biz::Lua::LuaEngine& engine)
{
    Impl& impl{*m_impl};
    impl.lua.emplace(engine.state().lua_state());
    sol::state_view lua{impl.state()};
    impl.next_function      = lua["next"];
    impl.read_only_newindex = sol::make_object(
        lua,
        sol::as_function(
            [](const sol::object&, const sol::object&, const sol::object&)
            { throw LuaException{"The table is read-only"}; }
        )
    );

    // The usertypes live in a private table, not in the globals.
    sol::table types{lua.create_table()};

    sol::usertype<LuaLine> line_type{types.new_usertype<LuaLine>("Line", sol::no_constructor)};
    line_type[sol::meta_function::index] = [&impl](const sol::object& self, const sol::object& key)
    { return impl.line_field(line_arg(self), key); };
    line_type[sol::meta_function::new_index] =
        [](const sol::object&, const sol::object&, const sol::object&)
    { throw LuaException{"A Line is read-only, use line:with{...}"}; };
    line_type[sol::meta_function::to_string] = [](const sol::object& self)
    { return std::string{line_arg(self).raw}; };
    impl.line_get = sol::make_object(
        lua,
        sol::as_function(
            [&impl](const sol::object& self, const sol::object& letter) -> sol::object
            {
                const std::optional<double> value{
                    line_arg(self).parsed().get(char(letter_arg(letter)))
                };
                return value ?
                    sol::make_object(impl.state(), *value) :
                    sol::make_object(impl.state(), sol::lua_nil);
            }
        )
    );
    impl.line_has = sol::make_object(
        lua,
        sol::as_function(
            [](const sol::object& self, const sol::object& letter)
            { return line_arg(self).parsed().has(char(letter_arg(letter))); }
        )
    );
    impl.line_with = sol::make_object(
        lua,
        sol::as_function(
            [](const sol::object& self, const sol::object& changes)
            { return line_with(line_arg(self), table_arg(changes, "The changes")); }
        )
    );

    // The `gcode` module.
    sol::table module{lua.create_table()};
    impl.set_module_functions(module);
    lua["gcode"] = module;

    // The input: its methods and the functions of the module.
    sol::usertype<LuaInput> input_type{types.new_usertype<LuaInput>("GCode", sol::no_constructor)};
    input_type[sol::meta_function::index] =
        [module](const sol::object& self, const sol::object& key) -> sol::object
    {
        input_arg(self);
        return module[key];
    };
    input_type[sol::meta_function::new_index] =
        [](const sol::object&, const sol::object&, const sol::object&)
    { throw LuaException{"The G-code input is read-only"}; };
    module
        .set_function("count", [](const sol::object& self) { return input_arg(self).body.size(); });
    module.set_function(
        "line",
        [](const sol::object& self, const sol::object& index)
        {
            Impl& impl{input_arg(self)};
            return impl.make_line(impl.line_index(index, "Line"));
        }
    );
    module.set_function(
        "lines",
        [](const sol::object& self, const sol::object& first_object, const sol::object& last_object)
        {
            Impl& impl{input_arg(self)};
            const size_t first{is_nil(first_object) ? 0 : impl.line_index(first_object, "Line")};
            const size_t end{
                is_nil(last_object) ? impl.body.size() : impl.line_index(last_object, "Line") + 1
            };
            auto next = std::make_shared<size_t>(first);
            return sol::make_object(
                impl.state(),
                sol::as_function(
                    std::function<sol::object()>{
                        [&impl, next, end]() -> sol::object
                        {
                            if (*next >= end) {
                                return sol::make_object(impl.state(), sol::lua_nil);
                            }
                            return impl.make_line((*next)++);
                        }
                    }
                )
            );
        }
    );
    module.set_function(
        "layers",
        [](const sol::object& self)
        {
            Impl& impl{input_arg(self)};
            auto next = std::make_shared<size_t>(0);
            return sol::make_object(
                impl.state(),
                sol::as_function(
                    std::function<sol::object()>{
                        [&impl, next]() -> sol::object
                        {
                            const auto& ranges{impl.layers()};
                            if (*next >= ranges.size()) {
                                return sol::make_object(impl.state(), sol::lua_nil);
                            }
                            return impl.layer_table(ranges[(*next)++]);
                        }
                    }
                )
            );
        }
    );
    module.set_function(
        "layer",
        [](const sol::object& self, const sol::object& index_object)
        {
            Impl& impl{input_arg(self)};
            const int64_t index{integer_arg(index_object, "The layer index")};
            sol::table result{impl.state().create_table()};
            for (const Impl::LayerRange& range : impl.layers()) {
                if (range.index == index) {
                    result.add(impl.layer_table(range));
                }
            }
            return result;
        }
    );
    impl.input = sol::make_object(lua, LuaInput{&impl});

    // ctx
    sol::table ctx{lua.create_table()};
    const GCode::PostProcessInput& input{impl.setup.input};
    sol::table params{lua.create_table()};
    for (const auto& [name, value] : impl.entry.params) {
        std::visit([&params, &name](const auto& v) { params[name] = v; }, value);
    }
    ctx["params"] = params;

    sol::table config{lua.create_table()};
    config.set_function(
        "get",
        [&impl](const sol::object&, const sol::object& key_object, const sol::object& slot_object)
        {
            const std::string key{string_arg(key_object, "The config key")};
            const auto& values{impl.setup.input.config.values()};
            const auto it{values.find(key)};
            if (it == values.end()) {
                throw LuaException{fmt::format("Unknown config key '{}'", key)};
            }
            sol::object value{to_lua(impl.state(), it->second)};
            if (is_nil(slot_object) || value.get_type() != sol::type::table) {
                return value;
            }
            const int64_t slot{integer_arg(slot_object, "The slot")};
            const sol::table slots{value.as<sol::table>()};
            if (slot < 0 || size_t(slot) >= slots.size()) {
                throw LuaException{fmt::format("Slot {} of '{}' is out of range", slot, key)};
            }
            return slots.get<sol::object>(slot + 1);
        }
    );
    ctx["config"] = config;
    ctx["plate"] =
        lua.create_table_with("index", input.slicing_id.bed_instance_id, "name", input.plate_name);
    ctx["slicer"] = lua.create_table_with("version", std::string{SLIC3R_VERSION});
    ctx["plugin"] = lua.create_table_with(
        "id",
        impl.entry.plugin_id,
        "version",
        impl.entry.bundle_version,
        "title",
        impl.entry.title
    );
    sol::table objects{lua.create_table()};
    for (size_t i = 0; i < impl.body.objects().size(); ++i) {
        objects.add(impl.object_table(int32_t(i)));
    }
    ctx["objects"] = objects;
    ctx["stats"]   = impl.stats_table();
    ctx.set_function(
        "render",
        [&impl](const sol::object& templ, const sol::object& vars)
        { return impl.render(string_arg(templ, "The template"), vars, 0); }
    );
    ctx.set_function(
        "thumbnails",
        [&impl]()
        {
            sol::table result{impl.state().create_table()};
            for (const GCode::PostProcessThumbnail& thumbnail : impl.setup.input.thumbnails) {
                result.add(impl.state().create_table_with(
                    "width",
                    thumbnail.image.width(),
                    "height",
                    thumbnail.image.height(),
                    "in_gcode",
                    thumbnail.in_gcode
                ));
            }
            return result;
        }
    );

    sol::table header{lua.create_table()};
    const auto header_lines = [](const sol::object& text) -> std::vector<std::string>
    {
        std::vector<std::string> lines;
        const std::string value{string_arg(text, "The header text")};
        size_t begin{0};
        while (true) {
            const size_t end{value.find('\n', begin)};
            std::string line{
                value.substr(begin, end == std::string::npos ? std::string::npos : end - begin)
            };
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            lines.push_back(std::move(line));
            if (end == std::string::npos) {
                break;
            }
            begin = end + 1;
        }
        return lines;
    };
    header.set_function(
        "prepend",
        [this, header_lines](const sol::object&, const sol::object& text)
        {
            std::vector<std::string> lines{header_lines(text)};
            m_header_prepend.insert(m_header_prepend.end(), lines.begin(), lines.end());
        }
    );
    header.set_function(
        "append",
        [this, header_lines](const sol::object&, const sol::object& text)
        {
            std::vector<std::string> lines{header_lines(text)};
            m_header_append.insert(m_header_append.end(), lines.begin(), lines.end());
        }
    );
    ctx["header"] = header;

    sol::table log{lua.create_table()};
    log.set_function(
        "info",
        [&impl](const sol::object& message)
        {
            SPDLOG_INFO(
                "Post-processor {}: {}",
                impl.entry.plugin_id,
                string_arg(message, "The message")
            );
        }
    );
    log.set_function(
        "warn",
        [&impl](const sol::object& message) { impl.warn(string_arg(message, "The message")); }
    );
    log.set_function(
        "error",
        [&impl](const sol::object& message) { impl.warn(string_arg(message, "The message")); }
    );
    ctx["log"] = log;

    ctx.set_function(
        "fail",
        [&impl](const sol::object& message, sol::this_state state)
        {
            std::string location;
            lua_Debug debug{};
            if (lua_getstack(state, 1, &debug) != 0
                && lua_getinfo(state, "Sl", &debug) != 0
                && debug.currentline > 0)
            {
                location = fmt::format("{}:{}", debug.short_src, debug.currentline);
            }
            impl.fail(
                is_nil(message) ?
                    std::string{"The post-processor failed"} :
                    string_arg(message, "The message"),
                std::move(location)
            );
        }
    );

    // The output.
    sol::table output{lua.create_table()};
    output.set_function(
        "keep",
        [&impl](const sol::object&, const sol::object& line)
        {
            const LuaLine& kept{line_arg(line)};
            if (kept.index == NO_INDEX) {
                throw LuaException{"out:keep() takes a line of the input, use out:write()"};
            }
            impl.keep(kept.index, kept.index);
        }
    );
    output.set_function(
        "keep_range",
        [&impl](const sol::object&, const sol::object& first_object, const sol::object& last_object)
        {
            const size_t first{impl.line_index(first_object, "Line")};
            const size_t last{impl.line_index(last_object, "Line")};
            if (last < first) {
                throw LuaException{"out:keep_range(): the last line is before the first one"};
            }
            impl.keep(first, last);
        }
    );
    output.set_function(
        "write",
        [&impl](const sol::object&, const sol::object& text, const sol::object& overrides)
        { impl.write(text, overrides); }
    );
    output.set_function("count", [&impl](const sol::object&) { return impl.out_lines; });
    ctx["output"] = output;

    impl.ctx = ctx;
    impl.register_require(engine);
}

std::optional<std::string> PostProcessorRun::call_process(Biz::Lua::LuaEngine& engine)
{
    const sol::object process{engine.state()["process"]};
    if (process.get_type() != sol::type::function) {
        return "The plugin has no process() function.";
    }
    const sol::protected_function function{process, engine.message_handler()};
    const sol::protected_function_result result{function(m_impl->input, m_impl->ctx)};
    if (!result.valid()) {
        const sol::error error = result;
        return std::string{error.what()};
    }
    return std::nullopt;
}

Biz::libpgcode::LineView PostProcessorRun::take_output()
{
    return m_impl->take_output();
}

std::vector<std::string> PostProcessorRun::warnings() const
{
    std::vector<std::string> warnings{m_impl->warnings};
    if (m_impl->suppressed_warnings > 0) {
        warnings.push_back(
            fmt::format("{} more warning(s) not shown.", m_impl->suppressed_warnings)
        );
    }
    return warnings;
}

} // namespace Slic3r::App::Lua
