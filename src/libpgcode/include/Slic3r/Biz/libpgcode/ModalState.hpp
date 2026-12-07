#pragma once

#include "Slic3r/Biz/libpgcode/LineContext.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace Slic3r::Biz::libpgcode {

class LineView;

/**
 * @brief The words of a G-code line: the command, its parameters and the comment.
 *
 * A parameter is a letter followed by a number, e.g. `X10.5`; letters are case-insensitive.
 * A letter without a number (e.g. `G28 X`) is present but has no value. The text after the
 * first ';' is the comment. Only the first occurrence of a letter counts.
 */
struct GCodeWords
{
    // The first word, e.g. "G1", "M104" or "T0", as written; empty for a comment-only or empty
    // line.
    std::string_view command;
    // The text after the first ';', without it; empty if `has_comment` is false.
    std::string_view comment;
    bool has_comment{false};
    // Bit `i` is set if the letter 'A' + i is present.
    uint32_t present{0};
    // Bit `i` is set if the letter 'A' + i has a number.
    uint32_t numeric{0};
    std::array<double, 26> values{};

    bool has(char letter) const;
    std::optional<double> get(char letter) const;
    // True if the command is the given one, ignoring the case, e.g. is("G1") for "g1".
    bool is(std::string_view other) const;
};

/**
 * @brief Splits a G-code line (without the line end) into its words.
 */
GCodeWords parse_gcode_words(std::string_view line);

/**
 * @brief The modal state of a G-code: the position and the modes that commands change.
 *
 * Positions are logical coordinates in mm. `e` is the extruder position, it accumulates relative
 * extrusions. G90 / G91 set the mode of all axes including E (as Marlin and the Prusa firmware
 * do), M82 / M83 then set the mode of E alone.
 */
struct ModalState
{
    double x{0.};
    double y{0.};
    double z{0.};
    double e{0.};
    double f{0.};
    // -1 until the first tool change command.
    int tool{-1};
    bool absolute_xyz{true};
    bool absolute_e{true};
    // The speed of the part cooling fan, 0-255 (M106 S, M107).
    double fan{0.};

    bool operator==(const ModalState&) const = default;
};

/**
 * @brief Tracks the modal state over consecutive G-code lines.
 *
 * Handles G0-G3 (positions and feed rate), G90 / G91, M82 / M83, G92, T<n>, M106 / M107 (fan 0
 * only) and the wipe tags.
 */
class ModalStateScanner
{
public:
    /**
     * @brief Applies a line to the state.
     */
    void apply(const GCodeWords& words);
    void apply(std::string_view line);

    const ModalState& state() const
    {
        return m_state;
    }

    // True between the ;WIPE_START and the ;WIPE_END tags.
    bool in_wipe() const
    {
        return m_in_wipe;
    }

private:
    ModalState m_state;
    bool m_in_wipe{false};
};

/**
 * @brief The move kind of a line (see MoveKind), derived from its words and the state before it.
 *
 * G0-G3 with an XY move: Wipe between the wipe tags, Extrude with a positive extrusion, Travel
 * otherwise. G0-G3 without an XY move: Retract with a negative extrusion, Unretract with a
 * positive one, ZHop for a move upwards in Z alone. G10 / G11 are Retract / Unretract. Anything
 * else is Other.
 */
MoveKind derive_move_kind(const GCodeWords& words, const ModalState& before, bool in_wipe);

/**
 * @brief The modal state before any line of a G-code, with sequential and random access.
 *
 * Sequential access (each line after the previous one) updates the state incrementally. Random
 * access restores the state from the nearest checkpoint (one every `interval` lines, recorded on
 * the way) and scans from there.
 */
class ModalStateIndex
{
public:
    explicit ModalStateIndex(const LineView& gcode, size_t interval = 4096);

    /**
     * @brief The state before line `index` (0-based), and whether the line is between the wipe
     * tags. `index` may be the number of lines (the state at the end).
     */
    const ModalStateScanner& before(size_t index);

private:
    const LineView& m_gcode;
    size_t m_interval;
    // m_checkpoints[i]: the state before line i * m_interval.
    std::vector<ModalStateScanner> m_checkpoints;
    ModalStateScanner m_cursor;
    // The cursor holds the state before this line.
    size_t m_cursor_index{0};

    void advance_cursor_to(size_t index);
};

} // namespace Slic3r::Biz::libpgcode
