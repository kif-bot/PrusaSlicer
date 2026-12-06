#include "Slic3r/Biz/libpgcode/LineContextCollector.hpp"

#include "Slic3r/Biz/libpgcode/ContextMarker.hpp"
#include "Slic3r/Biz/libpgcode/LineView.hpp"
#include "Slic3r/Biz/GCodeReader/GCodeReader.hpp"

#include <array>
#include <cstring>
#include <limits>

namespace Slic3r::Biz::libpgcode {

namespace {

constexpr uint32_t INVALID_ID = std::numeric_limits<uint32_t>::max();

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

} // namespace Slic3r::Biz::libpgcode
