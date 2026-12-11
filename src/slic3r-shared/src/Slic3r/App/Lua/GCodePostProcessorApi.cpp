#include "GCodePostProcessorApi.hpp"

#include "GCodePostProcessorModules.hpp"
#include "LuaArguments.hpp"

#include "Slic3r/App/Lua/ConfigValueToLua.hpp"
#include "Slic3r/Biz/Lua/LuaException.hpp"
#include "Slic3r/Biz/libpgcode/Types.hpp"
#include "Slic3r/Biz/libpgcode/Utils.hpp"
#include "Slic3r/Domain/FullConfigFDM.hpp"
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
#include <memory>
#include <optional>
#include <stdexcept>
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

// The text of a line with the parameters and the comment replaced (line:with{}). The words of
// the line are found with the grammar of the G-code reader (GCodeParameterReader); a changed
// parameter replaces the first word of its letter and removes the others, the other text is
// kept, words are joined by one space.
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
    const std::string_view code{Biz::libpgcode::gcode_code_part(line.raw)};
    std::vector<std::string> pieces;
    // Text between the parameter words, e.g. the command or a checksum.
    const auto add_text = [&pieces](std::string_view text)
    {
        while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
            text.remove_prefix(1);
        }
        while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
            text.remove_suffix(1);
        }
        if (!text.empty()) {
            pieces.emplace_back(text);
        }
    };
    const auto format_parameter = [](const char letter, const double value)
    { return letter + format_gcode_number(value, gcode_parameter_decimals(letter)); };
    std::map<char, std::optional<double>> remaining{parameters};
    Biz::libpgcode::GCodeParameterReader reader{code};
    size_t text_start{0};
    while (const std::optional<Biz::libpgcode::GCodeParameter> parameter{reader.next()}) {
        add_text(code.substr(text_start, parameter->begin - text_start));
        text_start = parameter->end;
        if (!parameters.contains(parameter->letter)) {
            pieces.emplace_back(code.substr(parameter->begin, parameter->end - parameter->begin));
        } else if (const auto change{remaining.find(parameter->letter)}; change != remaining.end())
        {
            if (change->second) {
                pieces.push_back(format_parameter(parameter->letter, *change->second));
            }
            remaining.erase(change);
        }
    }
    add_text(code.substr(std::min(text_start, code.size())));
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

// ---- Read-only views of tables --------------------------------------------------------------
//
// The line contexts (`line.ctx`), the objects (the items of `ctx.objects` and `line.ctx.object`),
// their bounding boxes and the vectors of those are read-only views (spec E06 7.3, D24): a
// userdata whose metatable indexes a private table. Indexing, `pairs` and `#` work like on a
// table, `type()` is "userdata", an assignment raises and `getmetatable` returns false. A view
// cannot be a table: a table proxy can be changed with rawset() and its __pairs would have to
// hand out the private table, so a plugin could change a context that other lines share. The
// `ctx` argument of process() and the `ctx.objects` list are plain tables. These C functions
// keep no C++ objects.

int read_only_newindex(lua_State* L)
{
    return luaL_error(L, "The table is read-only");
}

// The iterator of pairs(): upvalue 1 is the private table; arguments: the view, the key.
int read_only_next(lua_State* L)
{
    lua_settop(L, 2);
    if (lua_next(L, lua_upvalueindex(1)) != 0) {
        return 2;
    }
    lua_pushnil(L);
    return 1;
}

// __pairs: upvalue 1 is the iterator.
int read_only_pairs(lua_State* L)
{
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_pushvalue(L, 1);
    lua_pushnil(L);
    return 3;
}

int read_only_len(lua_State* L)
{
    lua_pushinteger(L, lua_Integer(lua_rawlen(L, lua_upvalueindex(1))));
    return 1;
}

// A read-only view of `data`, which must not be reachable otherwise. Native code only.
sol::object read_only_view(lua_State* L, const sol::table& data)
{
    if (lua_checkstack(L, 4) == 0) {
        throw LuaException{"The Lua stack is full"};
    }
    lua_newuserdatauv(L, 0, 0);
    lua_createtable(L, 0, 5);
    data.push(L);
    lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, &read_only_newindex);
    lua_setfield(L, -2, "__newindex");
    data.push(L);
    lua_pushcclosure(L, &read_only_next, 1);
    lua_pushcclosure(L, &read_only_pairs, 1);
    lua_setfield(L, -2, "__pairs");
    data.push(L);
    lua_pushcclosure(L, &read_only_len, 1);
    lua_setfield(L, -2, "__len");
    lua_pushboolean(L, 0);
    lua_setfield(L, -2, "__metatable");
    lua_setmetatable(L, -2);
    sol::object view{L, -1};
    lua_pop(L, 1);
    return view;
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

namespace {

// Strict UTF-8: no overlong forms, no surrogates, nothing above U+10FFFF.
bool is_valid_utf8(const std::string_view text)
{
    size_t i{0};
    while (i < text.size()) {
        const auto byte{static_cast<unsigned char>(text[i])};
        size_t length{0};
        uint32_t code{0};
        uint32_t minimum{0};
        if (byte < 0x80) {
            ++i;
            continue;
        } else if ((byte & 0xe0) == 0xc0) {
            length  = 2;
            code    = byte & 0x1f;
            minimum = 0x80;
        } else if ((byte & 0xf0) == 0xe0) {
            length  = 3;
            code    = byte & 0x0f;
            minimum = 0x800;
        } else if ((byte & 0xf8) == 0xf0) {
            length  = 4;
            code    = byte & 0x07;
            minimum = 0x10000;
        } else {
            return false;
        }
        if (text.size() - i < length) {
            return false;
        }
        for (size_t k = 1; k < length; ++k) {
            const auto next{static_cast<unsigned char>(text[i + k])};
            if ((next & 0xc0) != 0x80) {
                return false;
            }
            code = (code << 6) | (next & 0x3f);
        }
        if (code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)) {
            return false;
        }
        i += length;
    }
    return true;
}

std::string ascii_lower(const std::string_view text)
{
    std::string lower{text};
    for (char& c : lower) {
        if (c >= 'A' && c <= 'Z') {
            c = char(c - 'A' + 'a');
        }
    }
    return lower;
}

bool is_reserved_device_name(const std::string_view name)
{
    // Windows ignores the extension and trailing spaces of a device name.
    std::string base{ascii_lower(name.substr(0, name.find('.')))};
    while (!base.empty() && base.back() == ' ') {
        base.pop_back();
    }
    static const std::array<std::string_view, 4> devices{"con", "prn", "aux", "nul"};
    if (std::ranges::find(devices, base) != devices.end()) {
        return true;
    }
    return base.size() == 4
        && (base.starts_with("com") || base.starts_with("lpt"))
        && base[3] >= '0'
        && base[3] <= '9';
}

} // namespace

std::string
post_processor_output_name(const std::string_view name, const std::string_view extension)
{
    constexpr size_t max_size{255};
    if (name.empty()) {
        throw std::invalid_argument("The output name is empty");
    }
    // Checked first, before anything is copied: with the extension the name only gets longer.
    if (name.size() > max_size) {
        throw std::invalid_argument(
            fmt::format("The output name is longer than {} bytes", max_size)
        );
    }
    if (!is_valid_utf8(name)) {
        throw std::invalid_argument("The output name is not valid UTF-8");
    }
    for (const char c : name) {
        const auto byte{static_cast<unsigned char>(c)};
        if (byte < 0x20 || byte == 0x7f) {
            throw std::invalid_argument("The output name contains a control character");
        }
        if (std::string_view{"/\\<>:\"|?*"}.find(c) != std::string_view::npos) {
            throw std::invalid_argument(
                fmt::format("The output name contains the character '{}'", c)
            );
        }
    }
    if (name.find("..") != std::string_view::npos) {
        throw std::invalid_argument("The output name contains '..'");
    }
    if (name.front() == '.' || name.front() == ' ') {
        throw std::invalid_argument("The output name starts with a dot or a space");
    }
    std::string result{name};
    if (!ascii_lower(name).ends_with(ascii_lower(extension))) {
        result += extension;
    } else if (name.size() == extension.size()) {
        throw std::invalid_argument("The output name has nothing before the extension");
    }
    const std::string_view stem{
        std::string_view{result}.substr(0, result.size() - extension.size())
    };
    if (stem.empty() || stem.back() == '.' || stem.back() == ' ') {
        throw std::invalid_argument(
            "The output name ends with a dot or a space before the extension"
        );
    }
    if (is_reserved_device_name(result)) {
        throw std::invalid_argument("The output name is a reserved device name");
    }
    if (result.size() > max_size) {
        throw std::invalid_argument(
            fmt::format("The output name is longer than {} bytes", max_size)
        );
    }
    return result;
}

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
    Biz::Lua::LuaEngine* engine{nullptr};

    // Lua tables of the contexts and the objects, created on first use.
    std::unordered_map<uint32_t, sol::object> context_tables;
    std::vector<sol::object> object_tables;
    sol::object line_get;
    sol::object line_has;
    sol::object line_with;
    sol::table methods;
    sol::object input;
    sol::table ctx;
    // The `info` argument of on_export().
    sol::table info;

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
    // Bytes of the output and the header lines, charged before they are added.
    size_t output_bytes{0};
    std::vector<uint32_t> out_ids;
    std::shared_ptr<LineContextTable> out_table;
    // Context of the last line passed to keep / keep_range.
    std::optional<uint32_t> last_kept;
    // Output lines written by write(), their kinds are derived from their text at the end.
    std::vector<size_t> written;
    size_t out_lines{0};

    std::vector<std::string> warnings;
    std::set<std::string> warning_set;
    // Calls of ctx.log.warn / error not reported (repeats included).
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
            if (read_until >= next_progress) {
                next_progress = read_until + progress_step;
                if (setup.progress) {
                    setup.progress(float(read_until) / float(std::max<size_t>(body.size(), 1)));
                }
                throw_if_aborted();
            }
        }
    }

    // Polls cancellation and deadline from native code; throws LuaException if the run is
    // aborted (the bindings turn it into a Lua error, the abort is sticky).
    void throw_if_aborted()
    {
        if (engine != nullptr) {
            engine->throw_if_aborted();
        }
    }

    // A Lua function of a binding, safe to call from Lua (LuaEngine::guard()).
    template <typename Function>
    sol::object function(Function&& f)
    {
        return engine->guard(
            sol::make_object(state(), sol::as_function(std::forward<Function>(f)))
        );
    }

    template <typename Function>
    void set_function(sol::table& table, const char* name, Function&& f)
    {
        table.raw_set(name, function(std::forward<Function>(f)));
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
        return read_only_view(state().lua_state(), data);
    }

    sol::object object_table(const int32_t object)
    {
        if (object < 0 || size_t(object) >= body.objects().size()) {
            return sol::make_object(state(), sol::lua_nil);
        }
        if (object_tables.empty()) {
            const auto point = [this](const auto& p)
            { return read_only(state().create_table_with("x", p.x(), "y", p.y(), "z", p.z())); };
            for (const Biz::libpgcode::ObjectInfo& info : body.objects()) {
                sol::table data{state().create_table()};
                data["id"]       = info.id;
                data["name"]     = info.name;
                data["instance"] = info.instance;
                data["bbox"]     = read_only(
                    state()
                        .create_table_with("min", point(info.bbox.min), "max", point(info.bbox.max))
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
        sol::object view{read_only(data)};
        context_tables.emplace(id, view);
        return view;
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

    bool sequential() const
    {
        const auto value{setup.input.config.values().find("complete_objects")};
        return value != setup.input.config.values().end() && value->second.get<bool>();
    }

    /**
     * The layer ranges of a G-code: consecutive lines with the same layer number. In a
     * sequential print a range has one object: a change between two known objects starts a new
     * range, lines without an object (travels, custom G-code) belong to the range they are in.
     */
    std::vector<LayerRange> compute_layers(const LineView& gcode)
    {
        std::vector<LayerRange> ranges;
        if (!gcode.has_contexts()) {
            return ranges;
        }
        const bool by_object{sequential()};
        std::optional<uint32_t> previous_id;
        for (size_t i = 0; i < gcode.size(); ++i) {
            if (i % PROGRESS_STEP == PROGRESS_STEP - 1) {
                throw_if_aborted();
            }
            const uint32_t id{gcode.context_id(i)};
            if (id == previous_id) {
                continue;
            }
            previous_id = id;
            const LineContext& c{gcode.context(i)};
            if (!ranges.empty() && ranges.back().index == c.layer) {
                LayerRange& range{ranges.back()};
                if (!by_object || c.object < 0 || range.object == c.object) {
                    continue;
                }
                if (range.object < 0) {
                    range.object = c.object;
                    continue;
                }
            }
            if (!ranges.empty()) {
                ranges.back().last = i - 1;
            }
            if (c.layer >= 0) {
                ranges.push_back(
                    LayerRange{
                        .index  = c.layer,
                        .z      = c.z,
                        .object = by_object ? c.object : -1,
                        .first  = i,
                        .last   = gcode.size() - 1,
                    }
                );
            } else if (!ranges.empty()) {
                // Lines before the first layer or between the objects of a sequential print.
                ranges.push_back(LayerRange{.index = c.layer, .first = i});
            }
        }
        if (!ranges.empty()) {
            ranges.back().last = gcode.size() - 1;
        }
        std::erase_if(ranges, [](const LayerRange& range) { return range.index < 0; });
        return ranges;
    }

    // The layers of the input of this post-processor.
    const std::vector<LayerRange>& layers()
    {
        if (!layer_ranges) {
            layer_ranges = compute_layers(body);
        }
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

    // Charges `bytes` of output (body or header) to the output limit before they are added.
    void charge_output(const size_t bytes)
    {
        if (setup.output_limit > 0
            && bytes > setup.output_limit - std::min(setup.output_limit, output_bytes))
        {
            fail(
                fmt::format(
                    "The output exceeded the limit of {} MiB. The limit can be raised in the "
                    "preferences or by an option of the command line (0 means unlimited).",
                    (setup.output_limit + (1 << 20) - 1) >> 20
                ),
                {}
            );
        }
        output_bytes += bytes;
    }

    void keep(const size_t first, const size_t last)
    {
        const std::string_view first_line{body[first]};
        const std::string_view last_line{body[last]};
        const size_t size{size_t(last_line.data() + last_line.size() - first_line.data())};
        charge_output(size);
        out_text.append(first_line.data(), size);
        if (contexts) {
            const std::vector<uint32_t>& ids{body.context_ids()};
            out_ids.insert(out_ids.end(), ids.begin() + first, ids.begin() + last + 1);
            last_kept = ids[last];
        }
        out_lines += last - first + 1;
        read(last);
    }

    // The lines of a header text, charged to the output limit (with their line ends).
    std::vector<std::string> header_lines(const sol::object& text)
    {
        std::vector<std::string> lines;
        const std::string value{string_arg(text, "The header text")};
        charge_output(value.size() + 1);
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
        // A view of ctx.objects, or a plain table of the plugin (raw access: no metamethods of the
        // plugin run in native code).
        sol::object id;
        sol::object instance;
        if (value.get_type() == sol::type::userdata) {
            for (size_t i = 0; i < object_tables.size(); ++i) {
                if (object_tables[i] == value) {
                    return int32_t(i);
                }
            }
            throw LuaException{"Unknown object"};
        }
        const sol::table object{table_arg(value, "object")};
        id       = object.raw_get<sol::object>("id");
        instance = object.raw_get<sol::object>("instance");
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
        charge_output(text.size() + 1);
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
                if (i % PROGRESS_STEP == PROGRESS_STEP - 1
                    && engine != nullptr
                    && engine->poll() != Biz::Lua::AbortReason::None)
                {
                    // The runner reports the abort, the output is not used.
                    return LineView{};
                }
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
            // Not stored: a plugin can log a different message for every line.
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
        // The layers of the chain input R0, as all statistics; gcode:layers() is the input of
        // this post-processor. A layer is a layer change of the G-code, as the analyser that
        // measured layer_times counts them: in a sequential print, each layer of each object.
        const std::vector<LayerRange> input_layers{
            &setup.input.body == &body ? layers() : compute_layers(setup.input.body)
        };
        std::vector<float> layer_z;
        layer_z.reserve(input_layers.size());
        for (const LayerRange& range : input_layers) {
            layer_z.push_back(range.z);
        }
        stats["layer_count"] = layer_z.size();
        stats["layer_z"]     = sol::as_table(std::move(layer_z));
        return stats;
    }

    // The functions of the `gcode` module that need no input.
    void set_module_functions(sol::table& module)
    {
        set_function(
            module,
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
        set_function(
            module,
            "format_number",
            [](const sol::object& value, const sol::object& decimals)
            {
                return format_gcode_number(
                    number_arg(value, "The number"),
                    int(integer_arg(decimals, "The number of decimals"))
                );
            }
        );
        set_function(
            module,
            "pause_block",
            [this](const sol::object& text) { return pause_block(text); }
        );
        set_function(
            module,
            "color_change_block",
            [this](const sol::object& text, const sol::object& tool, const sol::object& color)
            { return color_change_block(text, tool, color); }
        );
    }

    // The location ("file.lua:12") of the innermost Lua function on the stack, e.g. the caller
    // of ctx.fail(), also through pcall().
    static std::string lua_location(lua_State* L)
    {
        lua_Debug debug{};
        for (int level = 1; lua_getstack(L, level, &debug) != 0; ++level) {
            if (lua_getinfo(L, "Sl", &debug) != 0 && debug.currentline > 0) {
                return fmt::format("{}:{}", debug.short_src, debug.currentline);
            }
        }
        return {};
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

namespace {

// Wraps every function of a metatable (except __gc) with LuaEngine::guard(): the metamethods of
// the usertypes are sol2 bindings too.
void guard_metatable(Biz::Lua::LuaEngine& engine, const sol::object& value)
{
    lua_State* L{engine.state().lua_state()};
    if (lua_checkstack(L, 4) == 0) {
        throw LuaException{"The Lua stack is full"};
    }
    value.push(L);
    if (lua_getmetatable(L, -1) == 0) {
        lua_pop(L, 1);
        throw LuaException{"A usertype has no metatable"};
    }
    std::vector<std::string> names;
    lua_pushnil(L);
    while (lua_next(L, -2) != 0) {
        if (lua_type(L, -2) == LUA_TSTRING && lua_type(L, -1) == LUA_TFUNCTION) {
            const char* name{lua_tostring(L, -2)};
            if (std::string_view{name} != "__gc") {
                names.emplace_back(name);
            }
        }
        lua_pop(L, 1);
    }
    sol::table metatable{L, -1};
    lua_pop(L, 2);
    for (const std::string& name : names) {
        metatable.raw_set(name, engine.guard(metatable.raw_get<sol::object>(name)));
    }
}

} // namespace

void register_bundle_require(
    Biz::Lua::LuaEngine& engine,
    std::shared_ptr<const Domain::PostProcessBundleFiles> files,
    const std::string& script
)
{
    sol::state_view lua{engine.state()};
    const fs::path script_dir{fs::path{script}.parent_path()};
    sol::table modules{lua.create_table()};
    // The modules that are loading (no error yet) or failed (their error), by file.
    const auto unfinished = std::make_shared<std::map<std::string, std::optional<std::string>>>();
    const auto require =
        [&engine, files, script_dir, modules, unfinished](const sol::object& name_object) mutable
        -> sol::object
    {
        sol::state_view lua{engine.state()};
        const std::string name{string_arg(name_object, "The module name")};
        std::string relative{name};
        if (!relative.ends_with(".lua")) {
            std::ranges::replace(relative, '.', '/');
            relative += ".lua";
        }
        const std::string path{(script_dir / relative).lexically_normal().generic_string()};
        const auto file{files->find(path)};
        if (path.starts_with("..") || fs::path{relative}.is_absolute() || file == files->end()) {
            throw LuaException{fmt::format("Module '{}' not found", name)};
        }
        if (path.find('/') == std::string::npos) {
            throw LuaException{fmt::format(
                "Module '{}' is an entry of the bundle; its modules are in its subdirectories",
                name
            )};
        }
        if (const sol::object cached{modules.raw_get<sol::object>(path)}; !is_nil(cached)) {
            return cached;
        }
        if (const auto it{unfinished->find(path)}; it != unfinished->end()) {
            // A module runs at most once: a failed one raises its error again.
            throw LuaException{
                it->second ? *it->second : fmt::format("circular require of '{}'", name)
            };
        }
        unfinished->emplace(path, std::nullopt);
        sol::object value;
        try {
            const Biz::Lua::LuaEngine::LoadResult loaded{engine.load(file->second, "@" + path)};
            if (!loaded.error.empty()) {
                throw LuaException{loaded.error};
            }
            if (const std::optional<std::string>
                    error{engine.call(loaded.function, {sol::make_object(lua, name)}, &value)})
            {
                throw LuaException{*error};
            }
        } catch (const std::exception& e) {
            (*unfinished)[path] = e.what();
            throw;
        }
        unfinished->erase(path);
        if (is_nil(value)) {
            value = sol::make_object(lua, true);
        }
        modules.raw_set(path, value);
        return value;
    };
    sol::object function{sol::make_object(lua, sol::as_function(require))};
    if (engine.message_handler().valid()) {
        // The pipeline profile.
        function = engine.guard(function);
    }
    engine.globals().raw_set("require", function);
}

namespace {

// The configuration of a plate at discovery: the defaults, shared by every discovery.
const Domain::ConfigView& discovery_config()
{
    static const Domain::ConfigView config{
        []
        {
            Domain::ConfigView view{
                std::make_shared<const Domain::FullConfigFDM>(Domain::FullConfigFDM::defaults()),
                {}
            };
            view.finalize();
            return view;
        }()
    };
    return config;
}

} // namespace

struct PostProcessorDiscoveryApi::Data
{
    Domain::PostProcessPlan plan;
    LineView body;
    Domain::PrintStatistics stats;
    std::vector<GCode::PostProcessThumbnail> thumbnails;
    GCode::PostProcessInput input{
        .body       = body,
        .config     = discovery_config(),
        .stats      = stats,
        .thumbnails = thumbnails,
    };
    std::optional<PostProcessorRun> run;
};

PostProcessorDiscoveryApi::PostProcessorDiscoveryApi(
    std::shared_ptr<const Domain::PostProcessBundleFiles> files,
    const std::string& script
) :
    m_data(std::make_unique<Data>())
{
    Domain::PostProcessPlanEntry entry;
    entry.script       = script;
    entry.bundle_files = std::move(files);
    m_data->plan.entries.push_back(std::move(entry));
    m_data->run.emplace(
        PostProcessorRunSetup{
            .plan  = m_data->plan,
            .body  = m_data->body,
            .input = m_data->input,
        }
    );
}

PostProcessorDiscoveryApi::~PostProcessorDiscoveryApi() = default;

void PostProcessorDiscoveryApi::register_api(Biz::Lua::LuaEngine& engine)
{
    m_data->run->register_api(engine);
}

PostProcessorRun::PostProcessorRun(PostProcessorRunSetup setup) :
    m_impl(std::make_unique<Impl>(*this, std::move(setup)))
{}

PostProcessorRun::~PostProcessorRun() = default;

void PostProcessorRun::register_api(Biz::Lua::LuaEngine& engine)
{
    engine.run_native([this, &engine] { register_api_native(engine); });
}

namespace {

using Biz::ResultExport::PluginStoreTransaction;
using Biz::ResultExport::PluginStoreValue;

sol::object store_value_to_lua(sol::state_view lua, const std::optional<PluginStoreValue>& value)
{
    if (!value) {
        return sol::make_object(lua, sol::lua_nil);
    }
    return std::visit([&lua](const auto& v) { return sol::make_object(lua, v); }, *value);
}

std::optional<PluginStoreValue> store_value_from_lua(const sol::object& value)
{
    switch (value.get_type()) {
    case sol::type::lua_nil:
        return std::nullopt;
    case sol::type::boolean:
        return PluginStoreValue{value.as<bool>()};
    case sol::type::string: {
        // Checked before the copy: a larger string can never fit.
        const std::string_view text{value.as<std::string_view>()};
        if (text.size() > PluginStoreTransaction::QUOTA) {
            throw LuaException{"The store of the plugin bundle would exceed its limit of 64 KiB."};
        }
        return PluginStoreValue{std::string{text}};
    }
    case sol::type::number: {
        lua_State* L{value.lua_state()};
        if (lua_checkstack(L, 1) == 0) {
            throw LuaException{"The Lua stack is full"};
        }
        value.push(L);
        const bool integer{lua_isinteger(L, -1) != 0};
        const lua_Integer i{lua_tointeger(L, -1)};
        const lua_Number n{lua_tonumber(L, -1)};
        lua_pop(L, 1);
        if (integer) {
            return PluginStoreValue{std::int64_t{i}};
        }
        return PluginStoreValue{double{n}};
    }
    default:
        throw LuaException{"A store value must be a string, a number, a boolean or nil"};
    }
}

/**
 * @brief The `info` argument of on_export() and `ctx.store` (spec E06, 7.6).
 */
void register_export_api(
    PostProcessorRun::Impl& impl,
    const PostProcessorExportSetup& setup,
    sol::table& ctx
)
{
    sol::state_view lua{impl.state()};
    sol::table store{lua.create_table()};
    impl.set_function(
        store,
        "get",
        [&impl, &setup](const sol::object&, const sol::object& key) -> sol::object
        {
            std::optional<PluginStoreValue> value;
            try {
                const std::string_view key_view{string_view_arg(key, "The key")};
                if (key_view.size() > PluginStoreTransaction::MAX_KEY_SIZE) {
                    return store_value_to_lua(impl.state(), std::nullopt);
                }
                value = setup.store.get(impl.entry.bundle_id, std::string{key_view});
            } catch (const LuaException&) {
                throw;
            } catch (const std::exception& e) {
                throw LuaException{e.what()};
            }
            return store_value_to_lua(impl.state(), value);
        }
    );
    impl.set_function(
        store,
        "set",
        [&impl, &setup](const sol::object&, const sol::object& key, const sol::object& value)
        {
            const std::string_view key_view{string_view_arg(key, "The key")};
            if (key_view.size() > PluginStoreTransaction::MAX_KEY_SIZE) {
                throw LuaException{fmt::format(
                    "A store key must be a non-empty string of at most {} bytes.",
                    PluginStoreTransaction::MAX_KEY_SIZE
                )};
            }
            const std::string name{key_view};
            const std::optional<PluginStoreValue> converted{store_value_from_lua(value)};
            try {
                setup.store.set(impl.entry.bundle_id, name, converted);
            } catch (const std::exception& e) {
                throw LuaException{e.what()};
            }
        }
    );
    ctx["store"] = store;

    sol::table info{lua.create_table()};
    info.raw_set("target", setup.target);
    info.raw_set("output_name", setup.output_name);
    info.raw_set("binary", setup.binary);
    info.raw_set("gcode", impl.input);
    info.raw_set("timestamp", setup.timestamp);
    impl.set_function(
        info,
        "set_output_name",
        [&impl, &setup](const sol::object&, const sol::object& name_object)
        {
            // Not copied: the checks refuse a long name.
            const std::string_view name{string_view_arg(name_object, "The output name")};
            try {
                setup.output_name = post_processor_output_name(name, setup.output_extension);
            } catch (const std::invalid_argument& e) {
                throw LuaException{fmt::format("info:set_output_name(): {}", e.what())};
            }
            impl.info.raw_set("output_name", setup.output_name);
            return setup.output_name;
        }
    );
    impl.info = info;
}

} // namespace

void PostProcessorRun::register_api_native(Biz::Lua::LuaEngine& engine)
{
    Impl& impl{*m_impl};
    impl.engine = &engine;
    impl.lua.emplace(engine.state().lua_state());
    sol::state_view lua{impl.state()};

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
    guard_metatable(engine, sol::make_object(lua, LuaLine{}));
    impl.line_get = impl.function(
        [&impl](const sol::object& self, const sol::object& letter) -> sol::object
        {
            const std::optional<double> value{
                line_arg(self).parsed().get(char(letter_arg(letter)))
            };
            return value ?
                sol::make_object(impl.state(), *value) :
                sol::make_object(impl.state(), sol::lua_nil);
        }
    );
    impl.line_has = impl.function(
        [](const sol::object& self, const sol::object& letter)
        { return line_arg(self).parsed().has(char(letter_arg(letter))); }
    );
    impl.line_with = impl.function(
        [](const sol::object& self, const sol::object& changes)
        { return line_with(line_arg(self), table_arg(changes, "The changes")); }
    );

    // The functions of the input, in a private table; the global `gcode` module has the same
    // functions, a plugin may change that table.
    sol::table methods{lua.create_table()};
    impl.set_module_functions(methods);
    impl.set_function(
        methods,
        "count",
        [](const sol::object& self) { return input_arg(self).body.size(); }
    );
    impl.set_function(
        methods,
        "line",
        [](const sol::object& self, const sol::object& index)
        {
            Impl& impl{input_arg(self)};
            return impl.make_line(impl.line_index(index, "Line"));
        }
    );
    impl.set_function(
        methods,
        "lines",
        [](const sol::object& self, const sol::object& first_object, const sol::object& last_object)
        {
            Impl& impl{input_arg(self)};
            const size_t first{is_nil(first_object) ? 0 : impl.line_index(first_object, "Line")};
            const size_t end{
                is_nil(last_object) ? impl.body.size() : impl.line_index(last_object, "Line") + 1
            };
            auto next = std::make_shared<size_t>(first);
            return impl.function(
                std::function<sol::object()>{
                    [&impl, next, end]() -> sol::object
                    {
                        if (*next >= end) {
                            return sol::make_object(impl.state(), sol::lua_nil);
                        }
                        return impl.make_line((*next)++);
                    }
                }
            );
        }
    );
    impl.set_function(
        methods,
        "layers",
        [](const sol::object& self)
        {
            Impl& impl{input_arg(self)};
            auto next = std::make_shared<size_t>(0);
            return impl.function(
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
            );
        }
    );
    impl.set_function(
        methods,
        "layer",
        [](const sol::object& self, const sol::object& index_object)
        {
            Impl& impl{input_arg(self)};
            const int64_t index{integer_arg(index_object, "The layer index")};
            sol::table result{impl.state().create_table()};
            lua_Integer n{0};
            for (const Impl::LayerRange& range : impl.layers()) {
                if (range.index == index) {
                    result.raw_set(++n, impl.layer_table(range));
                }
            }
            return result;
        }
    );
    impl.methods = methods;

    sol::table module{lua.create_table()};
    for (const auto& [key, value] : methods) {
        module.raw_set(key, value);
    }
    engine.globals().raw_set("gcode", module);
    register_geom_module(engine);
    register_image_module(engine);

    // The input: its methods and the functions of the module.
    sol::usertype<LuaInput> input_type{types.new_usertype<LuaInput>("GCode", sol::no_constructor)};
    input_type[sol::meta_function::index] =
        [methods](const sol::object& self, const sol::object& key) -> sol::object
    {
        input_arg(self);
        return methods.raw_get<sol::object>(key);
    };
    input_type[sol::meta_function::new_index] =
        [](const sol::object&, const sol::object&, const sol::object&)
    { throw LuaException{"The G-code input is read-only"}; };
    impl.input = sol::make_object(lua, LuaInput{&impl});
    guard_metatable(engine, impl.input);

    // ctx
    sol::table ctx{lua.create_table()};
    const GCode::PostProcessInput& input{impl.setup.input};
    sol::table params{lua.create_table()};
    for (const auto& [name, value] : impl.entry.params) {
        std::visit([&params, &name](const auto& v) { params.raw_set(name, v); }, value);
    }
    ctx["params"] = params;

    sol::table config{lua.create_table()};
    impl.set_function(
        config,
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
            // A table of to_lua(), without a metatable.
            const sol::table slots{value.as<sol::table>()};
            if (slot < 0 || size_t(slot) >= slots.size()) {
                throw LuaException{fmt::format("Slot {} of '{}' is out of range", slot, key)};
            }
            return slots.raw_get<sol::object>(slot + 1);
        }
    );
    ctx["config"] = config;
    sol::table plate{lua.create_table()};
    if (impl.setup.plan.plate_index > 0) {
        plate["index"] = impl.setup.plan.plate_index;
    }
    plate["id"]   = input.slicing_id.bed_instance_id;
    plate["name"] = input.plate_name;
    ctx["plate"]  = plate;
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
        objects.raw_set(i + 1, impl.object_table(int32_t(i)));
    }
    ctx["objects"] = objects;
    ctx["stats"]   = impl.stats_table();
    impl.set_function(
        ctx,
        "render",
        [&impl](const sol::object& templ, const sol::object& vars)
        { return impl.render(string_arg(templ, "The template"), vars, 0); }
    );
    impl.set_function(
        ctx,
        "thumbnails",
        [&impl]()
        {
            sol::table result{impl.state().create_table()};
            lua_Integer n{0};
            for (const GCode::PostProcessThumbnail& thumbnail : impl.setup.input.thumbnails) {
                result.raw_set(
                    ++n,
                    impl.state().create_table_with(
                        "width",
                        thumbnail.image.width(),
                        "height",
                        thumbnail.image.height(),
                        "image",
                        make_lua_image(*impl.engine, thumbnail.image),
                        "in_gcode",
                        thumbnail.in_gcode
                    )
                );
            }
            return result;
        }
    );

    const PostProcessorExportSetup* export_setup{impl.setup.export_setup};
    sol::table header{lua.create_table()};
    impl.set_function(
        header,
        "prepend",
        [this, &impl](const sol::object&, const sol::object& text)
        {
            std::vector<std::string> lines{impl.header_lines(text)};
            m_header_prepend.insert(m_header_prepend.end(), lines.begin(), lines.end());
        }
    );
    impl.set_function(
        header,
        "append",
        [this, &impl](const sol::object&, const sol::object& text)
        {
            std::vector<std::string> lines{impl.header_lines(text)};
            m_header_append.insert(m_header_append.end(), lines.begin(), lines.end());
        }
    );
    if (export_setup == nullptr) {
        ctx["header"] = header;
    }

    sol::table log{lua.create_table()};
    impl.set_function(
        log,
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
    impl.set_function(
        log,
        "warn",
        [&impl](const sol::object& message) { impl.warn(string_arg(message, "The message")); }
    );
    impl.set_function(
        log,
        "error",
        [&impl](const sol::object& message) { impl.warn(string_arg(message, "The message")); }
    );
    ctx["log"] = log;

    impl.set_function(
        ctx,
        "fail",
        [&impl](const sol::object& message, sol::this_state state)
        {
            impl.fail(
                is_nil(message) ?
                    std::string{"The post-processor failed"} :
                    string_arg(message, "The message"),
                Impl::lua_location(state)
            );
        }
    );

    // The output.
    sol::table output{lua.create_table()};
    impl.set_function(
        output,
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
    impl.set_function(
        output,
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
    impl.set_function(
        output,
        "write",
        [&impl](const sol::object&, const sol::object& text, const sol::object& overrides)
        { impl.write(text, overrides); }
    );
    impl.set_function(output, "count", [&impl](const sol::object&) { return impl.out_lines; });
    if (export_setup == nullptr) {
        ctx["output"] = output;
    } else {
        register_export_api(impl, *export_setup, ctx);
    }

    impl.ctx = ctx;
    register_bundle_require(engine, impl.entry.bundle_files, impl.entry.script);
}

std::optional<std::string> PostProcessorRun::call_on_export(Biz::Lua::LuaEngine& engine)
{
    sol::object on_export;
    engine.run_native(
        [&engine, &on_export] { on_export = engine.globals().raw_get<sol::object>("on_export"); }
    );
    if (on_export.get_type() == sol::type::nil) {
        return std::nullopt;
    }
    if (on_export.get_type() != sol::type::function) {
        return "on_export is not a function.";
    }
    std::optional<std::string> error{engine.call(on_export, {m_impl->info, m_impl->ctx})};
    engine.poll();
    return error;
}

std::optional<std::string> PostProcessorRun::call_process(Biz::Lua::LuaEngine& engine)
{
    sol::object process;
    engine.run_native(
        [&engine, &process] { process = engine.globals().raw_get<sol::object>("process"); }
    );
    if (process.get_type() != sol::type::function) {
        return "The plugin has no process() function.";
    }
    std::optional<std::string> error{engine.call(process, {m_impl->input, m_impl->ctx})};
    // A cancellation or a deadline that a native function crossed without another poll.
    engine.poll();
    return error;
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
            fmt::format(
                "{} more warning message(s) not shown, repeats included.",
                m_impl->suppressed_warnings
            )
        );
    }
    return warnings;
}

} // namespace Slic3r::App::Lua
