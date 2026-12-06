#include "Slic3r/Biz/libpgcode/ContextMarker.hpp"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <system_error>

namespace Slic3r::Biz::libpgcode {

namespace {

constexpr std::string_view KEY_LAYER   = "layer";
constexpr std::string_view KEY_Z       = "z";
constexpr std::string_view KEY_ROLE    = "role";
constexpr std::string_view KEY_OBJECT  = "object";
constexpr std::string_view KEY_TOOL    = "tool";
constexpr std::string_view KEY_SOURCE  = "source";
constexpr std::string_view KEY_PLUGIN  = "plugin";
constexpr std::string_view KEY_LOOP    = "loop";
constexpr std::string_view KEY_DEPTH   = "depth";
constexpr std::string_view KEY_ORDINAL = "ordinal";
constexpr std::string_view KEY_ISLAND  = "island";

// Number of decimals of z in a marker.
constexpr int Z_DECIMALS  = 6;
constexpr int64_t Z_SCALE = 1000000;

void append_int(std::string& out, const std::string_view key, const int64_t value)
{
    char buffer[24];
    const std::to_chars_result result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    out += ' ';
    out += key;
    out += '=';
    out.append(buffer, result.ptr);
}

// Locale independent fixed point formatting of z with trailing zeros removed.
void append_z(std::string& out, const float z)
{
    const int64_t scaled     = std::llround(double(z) * double(Z_SCALE));
    const uint64_t magnitude = uint64_t(scaled < 0 ? -scaled : scaled);
    char buffer[24];
    std::to_chars_result result =
        std::to_chars(buffer, buffer + sizeof(buffer), magnitude / Z_SCALE);
    out += ' ';
    out += KEY_Z;
    out += '=';
    if (scaled < 0)
        out += '-';
    out.append(buffer, result.ptr);
    uint64_t fraction = magnitude % Z_SCALE;
    if (fraction == 0)
        return;
    int digits = Z_DECIMALS;
    while (fraction % 10 == 0) {
        fraction /= 10;
        --digits;
    }
    result = std::to_chars(buffer, buffer + sizeof(buffer), fraction);
    out += '.';
    out.append(size_t(digits - (result.ptr - buffer)), '0');
    out.append(buffer, result.ptr);
}

template <typename T>
bool parse_int(const std::string_view value, T& out)
{
    T parsed{};
    const std::from_chars_result result =
        std::from_chars(value.data(), value.data() + value.size(), parsed);
    if (result.ec != std::errc{} || result.ptr != value.data() + value.size())
        return false;
    out = parsed;
    return true;
}

template <typename Enum>
bool parse_enum(const std::string_view value, Enum& out)
{
    unsigned parsed = 0;
    if (!parse_int(value, parsed) || parsed >= unsigned(Enum::Count))
        return false;
    out = Enum(parsed);
    return true;
}

bool parse_z(std::string_view value, float& out)
{
    bool negative = false;
    if (!value.empty() && value.front() == '-') {
        negative = true;
        value.remove_prefix(1);
    }
    const size_t dot             = value.find('.');
    const std::string_view whole = value.substr(0, dot);
    uint64_t whole_value         = 0;
    if (whole.empty() || !parse_int(whole, whole_value))
        return false;
    double result = double(whole_value);
    if (dot != std::string_view::npos) {
        const std::string_view fraction = value.substr(dot + 1);
        uint64_t fraction_value         = 0;
        if (fraction.empty() || fraction.size() > 18 || !parse_int(fraction, fraction_value))
            return false;
        result += double(fraction_value) / std::pow(10., double(fraction.size()));
    }
    out = float(negative ? -result : result);
    return true;
}

bool is_line_end(const char c)
{
    return c == '\n' || c == '\r';
}

} // namespace

bool is_context_marker(const std::string_view line)
{
    return line.substr(0, CONTEXT_MARKER.size()) == CONTEXT_MARKER
        && (line.size() == CONTEXT_MARKER.size()
            || line[CONTEXT_MARKER.size()] == ' '
            || is_line_end(line[CONTEXT_MARKER.size()]));
}

std::string encode_context_marker(const LineContext& from, const LineContext& to, const bool full)
{
    std::string out;
    if (full || from.layer != to.layer)
        append_int(out, KEY_LAYER, to.layer);
    if (full || std::memcmp(&from.z, &to.z, sizeof(float)) != 0)
        append_z(out, to.z);
    if (full || from.role != to.role)
        append_int(out, KEY_ROLE, int64_t(to.role));
    if (full || from.object != to.object)
        append_int(out, KEY_OBJECT, to.object);
    if (full || from.tool != to.tool)
        append_int(out, KEY_TOOL, to.tool);
    if (full || from.source != to.source)
        append_int(out, KEY_SOURCE, int64_t(to.source));
    if (full || from.source_plugin != to.source_plugin)
        append_int(out, KEY_PLUGIN, to.source_plugin);
    if (full || from.loop != to.loop)
        append_int(out, KEY_LOOP, int64_t(to.loop));
    if (full || from.perimeter_depth != to.perimeter_depth)
        append_int(out, KEY_DEPTH, to.perimeter_depth);
    if (full || from.perimeter_ordinal != to.perimeter_ordinal)
        append_int(out, KEY_ORDINAL, to.perimeter_ordinal);
    if (full || from.island != to.island)
        append_int(out, KEY_ISLAND, to.island);

    if (out.empty())
        return out;
    return std::string(CONTEXT_MARKER) + out + '\n';
}

bool decode_context_marker(std::string_view line, LineContext& context)
{
    if (!is_context_marker(line))
        return false;
    line.remove_prefix(CONTEXT_MARKER.size());
    while (!line.empty() && is_line_end(line.back()))
        line.remove_suffix(1);

    while (!line.empty()) {
        const size_t token_begin = line.find_first_not_of(' ');
        if (token_begin == std::string_view::npos)
            break;
        line.remove_prefix(token_begin);
        const size_t token_end       = line.find(' ');
        const std::string_view token = line.substr(0, token_end);
        line.remove_prefix(token_end == std::string_view::npos ? line.size() : token_end);

        const size_t eq = token.find('=');
        if (eq == std::string_view::npos)
            continue;
        const std::string_view key   = token.substr(0, eq);
        const std::string_view value = token.substr(eq + 1);
        if (key == KEY_LAYER)
            parse_int(value, context.layer);
        else if (key == KEY_Z)
            parse_z(value, context.z);
        else if (key == KEY_ROLE)
            parse_enum(value, context.role);
        else if (key == KEY_OBJECT)
            parse_int(value, context.object);
        else if (key == KEY_TOOL)
            parse_int(value, context.tool);
        else if (key == KEY_SOURCE)
            parse_enum(value, context.source);
        else if (key == KEY_PLUGIN)
            parse_int(value, context.source_plugin);
        else if (key == KEY_LOOP)
            parse_enum(value, context.loop);
        else if (key == KEY_DEPTH)
            parse_int(value, context.perimeter_depth);
        else if (key == KEY_ORDINAL)
            parse_int(value, context.perimeter_ordinal);
        else if (key == KEY_ISLAND)
            parse_int(value, context.island);
    }
    return true;
}

bool escape_context_markers(std::string& text)
{
    bool escaped = false;
    for (size_t line_begin = 0; line_begin < text.size();) {
        if (is_context_marker(std::string_view(text).substr(line_begin))) {
            // ";@ctx" -> "; @ctx", which is an ordinary comment.
            text.insert(line_begin + 1, 1, ' ');
            escaped = true;
        }
        const size_t line_end = text.find('\n', line_begin);
        if (line_end == std::string::npos)
            break;
        line_begin = line_end + 1;
    }
    return escaped;
}

MaskedContextMarkers mask_context_markers(const std::string& gcode)
{
    MaskedContextMarkers out;
    size_t text_lines = 0;
    for (size_t line_begin = 0; line_begin < gcode.size();) {
        const size_t newline  = gcode.find('\n', line_begin);
        const size_t line_end = newline == std::string::npos ? gcode.size() : newline + 1;
        const std::string_view line =
            std::string_view(gcode).substr(line_begin, line_end - line_begin);
        if (is_context_marker(line)) {
            out.markers.emplace_back(text_lines, std::string(line));
        } else {
            out.text += line;
            ++text_lines;
        }
        line_begin = line_end;
    }
    return out;
}

std::string unmask_context_markers(const std::string& text, const MaskedContextMarkers& masked)
{
    if (masked.markers.empty())
        return text;

    std::string out;
    out.reserve(text.size() + masked.markers.size() * 32);
    auto marker_it  = masked.markers.begin();
    size_t line_idx = 0;
    for (size_t line_begin = 0; line_begin < text.size(); ++line_idx) {
        const size_t newline  = text.find('\n', line_begin);
        const bool complete   = newline != std::string::npos;
        const size_t line_end = complete ? newline + 1 : text.size();
        // A trailing incomplete line gets all the remaining markers in front of it,
        // a marker must never be appended to an unterminated line.
        for (; marker_it != masked.markers.end() && (marker_it->first <= line_idx || !complete);
             ++marker_it)
            out += marker_it->second;
        out.append(text, line_begin, line_end - line_begin);
        line_begin = line_end;
    }
    for (; marker_it != masked.markers.end(); ++marker_it)
        out += marker_it->second;
    return out;
}

} // namespace Slic3r::Biz::libpgcode
