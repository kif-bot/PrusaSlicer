#pragma once

#include "Slic3r/Biz/libpgcode/LineContext.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Slic3r::Biz::libpgcode {

class LineView;

/**
 * @brief True if the line is a move command (G0, G1, G2 or G3, with an optional line number).
 */
bool is_move_command(std::string_view line);

/**
 * @brief The tool selected by a line of G-code.
 *
 * The command starts with `prefix`, the tool change prefix of the flavor ("T", "M135 T" or
 * "M108 T"), followed by an integer which is the whole argument (`T1`, `T1 X10`, `T1 ; comment`,
 * not `T1.5`). Returns the tool if it is lower than `tool_count`, -1 for `T-1` if `deselection` is
 * allowed (RepRap firmwares deselect all tools with it), std::nullopt otherwise.
 */
std::optional<int>
tool_selection(std::string_view line, std::string_view prefix, size_t tool_count, bool deselection);

/**
 * @brief Derives LineContext::kind of G-code lines from the parsed commands.
 *
 * G0/G1/G2/G3 with XY and positive E: Extrude; with XY and no E movement: Travel; E only, negative:
 * Retract; E only, positive: Unretract; Z only, upwards: ZHop; any move between ";WIPE_START" and
 * ";WIPE_END": Wipe; anything else: Other. Tracks G90/G91, M82/M83 and G92.
 *
 * The words of a command may be separated by blanks or written without them (`G1X10E1`). E stands
 * for the configured extrusion axis.
 */
class MoveKindClassifier
{
public:
    /**
     * @brief Classifies one line (without or with its trailing newline) and updates the tracked state.
     */
    MoveKind classify(std::string_view line);

    /**
     * @brief Sets the letter of the extrusion axis (case-insensitive), '\0' if the G-code does not
     * extrude.
     */
    void set_extrusion_axis(char axis);

private:
    char m_extrusion_axis{'E'};
    bool m_absolute_xyz{true};
    bool m_absolute_e{true};
    bool m_wiping{false};
    double m_z{0.};
    double m_e{0.};
};

/**
 * @brief Strips the context markers from the generated G-code and stamps every remaining line
 * with the running context.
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
     * @brief See MoveKindClassifier::set_extrusion_axis().
     */
    void set_extrusion_axis(const char axis)
    {
        m_kinds.set_extrusion_axis(axis);
    }

    /**
     * @brief Number of lines recorded so far.
     */
    size_t size() const
    {
        return m_ids.size();
    }

    /**
     * @brief Moves the recorded contexts and the object table into `gcode`.
     *
     * Returns false and leaves `gcode` without contexts if the number of recorded lines does not
     * match the number of lines of `gcode`.
     */
    bool attach_to(LineView& gcode, ObjectTable objects);

private:
    LineContext m_state;
    MoveKindClassifier m_kinds;
    std::shared_ptr<LineContextTable> m_table;
    std::vector<uint32_t> m_ids;
    // Interned ids of m_state combined with each MoveKind, invalidated when m_state changes.
    std::array<uint32_t, size_t(MoveKind::Count)> m_kind_ids;

    uint32_t context_id(MoveKind kind);
};

} // namespace Slic3r::Biz::libpgcode
