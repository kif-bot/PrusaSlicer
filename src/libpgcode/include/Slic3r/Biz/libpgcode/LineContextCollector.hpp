#pragma once

#include "Slic3r/Biz/libpgcode/LineContext.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Slic3r::Biz::libpgcode {

class LineView;

/**
 * @brief True if the line is a move command the G-code processor processes: its first word is G0, G1, G2
 * or G3 (or the same in lower case).
 */
bool is_move_command(std::string_view line);

/**
 * @brief Strips the context markers from the generated G-code and stamps every remaining line
 * with the running context. The move kinds of the lines come from the G-code processor (see
 * attach_to()).
 */
class LineContextCollector
{
public:
    LineContextCollector();

    /**
     * @brief Processes a chunk of complete lines: removes the marker lines from `gcode` in place,
     * applies them to the running context and records one context per remaining line.
     */
    void process(std::string& gcode);

    /**
     * @brief Number of lines recorded so far.
     */
    size_t size() const
    {
        return m_ids.size();
    }

    /**
     * @brief Moves the recorded contexts with the move kinds of the lines and the object table into
     * `gcode`. The kinds are the ones the G-code processor detects on the lines (see
     * ProcessorResult::line_kinds).
     *
     * Returns false and leaves `gcode` without contexts if the number of recorded lines does not
     * match the number of lines of `gcode` or the number of kinds.
     */
    bool attach_to(LineView& gcode, ObjectTable objects, std::vector<MoveKind> kinds);

private:
    LineContext m_state;
    std::shared_ptr<LineContextTable> m_table;
    // Interned id of m_state, invalidated when m_state changes.
    uint32_t m_state_id;
    std::vector<uint32_t> m_ids;

    uint32_t context_id();
};

} // namespace Slic3r::Biz::libpgcode
