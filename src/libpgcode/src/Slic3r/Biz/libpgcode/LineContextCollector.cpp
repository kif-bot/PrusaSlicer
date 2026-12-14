#include "Slic3r/Biz/libpgcode/LineContextCollector.hpp"

#include "Slic3r/Biz/libpgcode/ContextMarker.hpp"
#include "Slic3r/Biz/libpgcode/LineView.hpp"
#include "Slic3r/Biz/libpgcode/Utils.hpp"
#include "Slic3r/Biz/GCodeReader/GCodeReader.hpp"

#include <fast_float.h>

#include <array>
#include <charconv>
#include <cstring>
#include <limits>
#include <optional>
#include <string_view>

namespace Slic3r::Biz::libpgcode {

namespace {

constexpr uint32_t INVALID_ID = std::numeric_limits<uint32_t>::max();

// The line without its line terminator and the white space around it.
std::string_view trimmed(std::string_view line)
{
    while (
        !line.empty()
        && (line.back() == '\n' || line.back() == '\r' || line.back() == ' ' || line.back() == '\t')
    )
        line.remove_suffix(1);
    while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
        line.remove_prefix(1);
    return line;
}

// The text of a comment line after ";<tag>", nothing if the line is not that tag.
std::optional<std::string_view> tag_value(const std::string_view line, const std::string_view tag)
{
    if (line.size() < tag.size() + 1 || line.front() != ';' || line.substr(1, tag.size()) != tag)
        return std::nullopt;
    return line.substr(tag.size() + 1);
}

// The tool selected by a tool change line "T<n>" (optionally followed by a comment or words).
std::optional<int> tool_change(const std::string_view line)
{
    if (line.size() < 2 || (line.front() != 'T' && line.front() != 't'))
        return std::nullopt;
    int tool{0};
    const auto [end, error] = std::from_chars(line.data() + 1, line.data() + line.size(), tool);
    if (error != std::errc{} || end == line.data() + 1)
        return std::nullopt;
    if (end != line.data() + line.size() && *end != ' ' && *end != '\t' && *end != ';')
        return std::nullopt;
    return tool;
}

std::optional<float> parse_float(const std::string_view text)
{
    float value{0.f};
    const std::string_view value_text{trimmed(text)};
    const auto [end, error] =
        fast_float::from_chars(value_text.data(), value_text.data() + value_text.size(), value);
    if (error != std::errc{} || end != value_text.data() + value_text.size())
        return std::nullopt;
    return value;
}

} // namespace

bool is_move_command(std::string_view line)
{
    // The raw line of the G-code reader ends before the first line terminator.
    line                  = line.substr(0, line.find_first_of(std::string_view{"\r\n\0", 3}));
    const std::string cmd = GCodeReader::GCodeReader::GCodeLine::extract_cmd(std::string{line});
    return cmd.size() == 2 && (cmd[0] == 'G' || cmd[0] == 'g') && cmd[1] >= '0' && cmd[1] <= '3';
}

LineContextCollector::LineContextCollector() :
    m_table(std::make_shared<LineContextTable>()),
    m_state_id(INVALID_ID)
{}

uint32_t LineContextCollector::context_id()
{
    if (m_state_id == INVALID_ID)
        m_state_id = m_table->intern(m_state);
    return m_state_id;
}

void LineContextCollector::process(std::string& gcode)
{
    const bool has_markers = gcode.find(CONTEXT_MARKER) != std::string::npos;
    size_t write_pos       = 0;
    for (size_t line_begin = 0; line_begin < gcode.size();) {
        const size_t newline  = gcode.find('\n', line_begin);
        const size_t line_end = newline == std::string::npos ? gcode.size() : newline + 1;
        const std::string_view line(gcode.data() + line_begin, line_end - line_begin);
        if (has_markers && is_context_marker(line)) {
            LineContext next = m_state;
            decode_context_marker(line, next);
            if (next != m_state) {
                m_state    = next;
                m_state_id = INVALID_ID;
            }
        } else {
            m_ids.emplace_back(this->context_id());
            if (write_pos != line_begin)
                std::memmove(
                    gcode.data() + write_pos,
                    gcode.data() + line_begin,
                    line_end - line_begin
                );
            write_pos += line_end - line_begin;
        }
        line_begin = line_end;
    }
    gcode.resize(write_pos);
}

bool
LineContextCollector::attach_to(LineView& gcode, ObjectTable objects, std::vector<MoveKind> kinds)
{
    if (m_ids.size() != gcode.size() || kinds.size() != m_ids.size()) {
        gcode.clear_contexts();
        return false;
    }
    // The recorded contexts are of the kind Other, each of them combined with each kind is interned once.
    std::vector<std::array<uint32_t, size_t(MoveKind::Count)>> kind_ids(m_table->size());
    for (auto& ids : kind_ids)
        ids.fill(INVALID_ID);
    for (size_t i = 0; i < m_ids.size(); ++i) {
        if (kinds[i] == MoveKind::Other)
            continue;
        uint32_t& id = kind_ids[m_ids[i]][size_t(kinds[i])];
        if (id == INVALID_ID) {
            LineContext context = (*m_table)[m_ids[i]];
            context.kind        = kinds[i];
            id                  = m_table->intern(context);
        }
        m_ids[i] = id;
    }
    gcode.set_contexts(std::move(m_table), std::move(m_ids));
    gcode.set_objects(std::move(objects));
    m_table    = std::make_shared<LineContextTable>();
    m_state_id = INVALID_ID;
    m_ids.clear();
    return true;
}

bool attach_contexts(LineView& gcode, const LineView& source, const std::vector<MoveKind>& kinds)
{
    if (!source.has_contexts() || source.size() != gcode.size() || kinds.size() != gcode.size()) {
        gcode.clear_contexts();
        return false;
    }
    const LineContextTable& source_table = *source.context_table();
    auto table                           = std::make_shared<LineContextTable>();
    // Each context of the source combined with each kind is interned once.
    std::vector<std::array<uint32_t, size_t(MoveKind::Count)>> kind_ids(source_table.size());
    for (auto& ids : kind_ids)
        ids.fill(INVALID_ID);
    std::vector<uint32_t> ids(gcode.size());
    for (size_t i = 0; i < ids.size(); ++i) {
        const uint32_t source_id = source.context_id(i);
        uint32_t& id             = kind_ids[source_id][size_t(kinds[i])];
        if (id == INVALID_ID) {
            LineContext context = source_table[source_id];
            context.kind        = kinds[i];
            id                  = table->intern(context);
        }
        ids[i] = id;
    }
    gcode.set_contexts(std::move(table), std::move(ids));
    gcode.set_objects(source.objects());
    return true;
}

bool set_tag_contexts(LineView& gcode, const std::vector<MoveKind>& kinds)
{
    gcode.clear_contexts();
    gcode.set_objects({});
    if (!kinds.empty() && kinds.size() != gcode.size())
        return false;

    // How many lines after ;LAYER_CHANGE its ;Z: tag is looked for.
    constexpr size_t Z_TAG_LOOKAHEAD = 4;
    const std::string_view layer_change_tag{reserved_tag(Tags::Layer_Change)};
    const std::string_view role_tag{reserved_tag(Tags::Role)};

    auto table = std::make_shared<LineContextTable>();
    std::vector<uint32_t> ids;
    ids.reserve(gcode.size());
    LineContext state;
    state.source = LineSource::Generated;
    for (size_t index = 0; index < gcode.size(); ++index) {
        const std::string_view line{trimmed(gcode[index])};
        if (tag_value(line, layer_change_tag) == std::string_view{}) {
            ++state.layer;
            for (size_t next = index + 1; next < gcode.size() && next <= index + Z_TAG_LOOKAHEAD;
                 ++next)
            {
                if (const std::optional<std::string_view> z = tag_value(trimmed(gcode[next]), "Z:"))
                {
                    if (const std::optional<float> value = parse_float(*z))
                        state.z = *value;
                    break;
                }
            }
        } else if (const std::optional<std::string_view> role = tag_value(line, role_tag)) {
            state.role = string_to_gcode_extrusion_role(trimmed(*role));
        } else if (const std::optional<int> tool = tool_change(line)) {
            state.tool = static_cast<int16_t>(*tool);
        }
        LineContext context = state;
        context.kind        = kinds.empty() ? MoveKind::Other : kinds[index];
        ids.push_back(table->intern(context));
    }
    gcode.set_contexts(std::move(table), std::move(ids));
    return true;
}

} // namespace Slic3r::Biz::libpgcode
