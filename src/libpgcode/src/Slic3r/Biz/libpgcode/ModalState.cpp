#include "Slic3r/Biz/libpgcode/ModalState.hpp"

#include "Slic3r/Biz/libpgcode/LineView.hpp"
#include "Slic3r/Biz/libpgcode/Types.hpp"
#include "Slic3r/Biz/libpgcode/Utils.hpp"

#include <fast_float.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>

namespace Slic3r::Biz::libpgcode {

namespace {

bool is_space(const char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

int letter_index(const char c)
{
    const char upper{static_cast<char>(std::toupper(static_cast<unsigned char>(c)))};
    return upper >= 'A' && upper <= 'Z' ? upper - 'A' : -1;
}

// The line without its comment and its line end.
std::string_view code_part(std::string_view line, GCodeWords& words)
{
    if (const size_t pos{line.find(';')}; pos != std::string_view::npos) {
        words.has_comment = true;
        words.comment     = line.substr(pos + 1);
        line              = line.substr(0, pos);
    }
    return line;
}

std::string_view comment_tag(std::string_view comment)
{
    while (!comment.empty() && is_space(comment.front()))
        comment.remove_prefix(1);
    while (!comment.empty() && is_space(comment.back()))
        comment.remove_suffix(1);
    return comment;
}

} // namespace

bool GCodeWords::has(const char letter) const
{
    const int index{letter_index(letter)};
    return index >= 0 && (present & (1u << index)) != 0;
}

std::optional<double> GCodeWords::get(const char letter) const
{
    const int index{letter_index(letter)};
    if (index < 0 || (numeric & (1u << index)) == 0)
        return std::nullopt;
    return values[index];
}

bool GCodeWords::is(const std::string_view other) const
{
    return command.size() == other.size()
        && std::equal(
               command.begin(),
               command.end(),
               other.begin(),
               [](const char a, const char b)
               {
                   return std::toupper(static_cast<unsigned char>(a))
                       == std::toupper(static_cast<unsigned char>(b));
               }
        );
}

GCodeWords parse_gcode_words(std::string_view line)
{
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
        line.remove_suffix(1);
    GCodeWords words;
    const std::string_view code{code_part(line, words)};
    const char* it{code.data()};
    const char* const end{code.data() + code.size()};

    while (it != end && is_space(*it))
        ++it;
    const char* command_end{it};
    while (command_end != end && !is_space(*command_end))
        ++command_end;
    words.command = std::string_view(it, size_t(command_end - it));
    it            = command_end;

    while (it != end) {
        while (it != end && is_space(*it))
            ++it;
        if (it == end)
            break;
        const int index{letter_index(*it)};
        const char* word_end{it + 1};
        while (word_end != end && !is_space(*word_end))
            ++word_end;
        if (index >= 0 && (words.present & (1u << index)) == 0) {
            words.present |= 1u << index;
            const char* number{it + 1};
            if (number != word_end && *number == '+')
                ++number;
            double value{0.};
            const auto [number_end, error]{fast_float::from_chars(number, word_end, value)};
            if (error == std::errc() && number_end == word_end && std::isfinite(value)) {
                words.numeric |= 1u << index;
                words.values[size_t(index)] = value;
            }
        }
        it = word_end;
    }
    return words;
}

void ModalStateScanner::apply(const std::string_view line)
{
    apply(parse_gcode_words(line));
}

void ModalStateScanner::apply(const GCodeWords& words)
{
    if (words.command.empty()) {
        if (words.has_comment) {
            const std::string_view tag{comment_tag(words.comment)};
            if (tag == reserved_tag(Tags::Wipe_Start))
                m_in_wipe = true;
            else if (tag == reserved_tag(Tags::Wipe_End))
                m_in_wipe = false;
        }
        return;
    }

    const auto axis = [&words](const char letter, double& position, const bool absolute)
    {
        if (const std::optional<double> value{words.get(letter)})
            position = absolute ? *value : position + *value;
    };
    const char kind{
        static_cast<char>(std::toupper(static_cast<unsigned char>(words.command.front())))
    };
    if (words.is("G0") || words.is("G1") || words.is("G2") || words.is("G3")) {
        axis('X', m_state.x, m_state.absolute_xyz);
        axis('Y', m_state.y, m_state.absolute_xyz);
        axis('Z', m_state.z, m_state.absolute_xyz);
        axis('E', m_state.e, m_state.absolute_e);
        if (const std::optional<double> f{words.get('F')})
            m_state.f = *f;
    } else if (words.is("G90")) {
        m_state.absolute_xyz = true;
        m_state.absolute_e   = true;
    } else if (words.is("G91")) {
        m_state.absolute_xyz = false;
        m_state.absolute_e   = false;
    } else if (words.is("M82")) {
        m_state.absolute_e = true;
    } else if (words.is("M83")) {
        m_state.absolute_e = false;
    } else if (words.is("G92")) {
        axis('X', m_state.x, true);
        axis('Y', m_state.y, true);
        axis('Z', m_state.z, true);
        axis('E', m_state.e, true);
    } else if (words.is("M106")) {
        if (words.get('P').value_or(0.) == 0.)
            m_state.fan = words.get('S').value_or(255.);
    } else if (words.is("M107")) {
        if (words.get('P').value_or(0.) == 0.)
            m_state.fan = 0.;
    } else if (kind == 'T' && words.command.size() > 1) {
        int tool{0};
        const char* const end{words.command.data() + words.command.size()};
        const auto [tool_end, error]{std::from_chars(words.command.data() + 1, end, tool)};
        if (error == std::errc() && tool_end == end && tool >= 0)
            m_state.tool = tool;
    }
}

MoveKind derive_move_kind(const GCodeWords& words, const ModalState& before, const bool in_wipe)
{
    if (words.is("G10"))
        return MoveKind::Retract;
    if (words.is("G11"))
        return MoveKind::Unretract;
    if (!(words.is("G0") || words.is("G1") || words.is("G2") || words.is("G3")))
        return MoveKind::Other;

    const auto delta = [&words](const char letter, const double position, const bool absolute)
    {
        const std::optional<double> value{words.get(letter)};
        return !value ? 0. : (absolute ? *value - position : *value);
    };
    const double dx{delta('X', before.x, before.absolute_xyz)};
    const double dy{delta('Y', before.y, before.absolute_xyz)};
    const double dz{delta('Z', before.z, before.absolute_xyz)};
    const double de{delta('E', before.e, before.absolute_e)};
    const bool xy_move{dx != 0. || dy != 0. || words.is("G2") || words.is("G3")};

    if (xy_move) {
        if (in_wipe)
            return MoveKind::Wipe;
        return de > 0. ? MoveKind::Extrude : MoveKind::Travel;
    }
    if (de < 0.)
        return MoveKind::Retract;
    if (de > 0.)
        return MoveKind::Unretract;
    if (dz > 0.)
        return MoveKind::ZHop;
    return MoveKind::Other;
}

ModalStateIndex::ModalStateIndex(const LineView& gcode, const size_t interval) :
    m_gcode(gcode),
    m_interval(std::max<size_t>(interval, 1))
{
    m_checkpoints.emplace_back();
}

void ModalStateIndex::advance_cursor_to(const size_t index)
{
    while (m_cursor_index < index) {
        m_cursor.apply(m_gcode[m_cursor_index]);
        ++m_cursor_index;
        if (m_cursor_index % m_interval == 0 && m_cursor_index / m_interval == m_checkpoints.size())
            m_checkpoints.push_back(m_cursor);
    }
}

const ModalStateScanner& ModalStateIndex::before(const size_t index)
{
    const size_t target{std::min(index, m_gcode.size())};
    if (target < m_cursor_index || target - m_cursor_index >= m_interval) {
        // The nearest recorded checkpoint at or before the line, or the last one recorded.
        const size_t checkpoint{std::min(target / m_interval, m_checkpoints.size() - 1)};
        if (target < m_cursor_index || checkpoint * m_interval > m_cursor_index) {
            m_cursor       = m_checkpoints[checkpoint];
            m_cursor_index = checkpoint * m_interval;
        }
    }
    advance_cursor_to(target);
    return m_cursor;
}

} // namespace Slic3r::Biz::libpgcode
