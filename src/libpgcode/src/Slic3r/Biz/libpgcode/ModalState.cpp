#include "Slic3r/Biz/libpgcode/ModalState.hpp"

#include "Slic3r/Biz/libpgcode/LineView.hpp"
#include "Slic3r/Biz/libpgcode/Types.hpp"
#include "Slic3r/Biz/libpgcode/Utils.hpp"

#include <fast_float.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <utility>

namespace Slic3r::Biz::libpgcode {

namespace {

bool is_space(const char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

// GCodeReader::is_whitespace().
bool is_blank(const char c)
{
    return c == ' ' || c == '\t';
}

int letter_index(const char c)
{
    const char upper{static_cast<char>(std::toupper(static_cast<unsigned char>(c)))};
    return upper >= 'A' && upper <= 'Z' ? upper - 'A' : -1;
}

std::string_view without_line_end(std::string_view line)
{
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
        line.remove_suffix(1);
    return line;
}

size_t skip_blanks(const std::string_view code, size_t pos)
{
    while (pos < code.size() && is_blank(code[pos]))
        ++pos;
    return pos;
}

size_t skip_word(const std::string_view code, size_t pos)
{
    while (pos < code.size() && !is_blank(code[pos]))
        ++pos;
    return pos;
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

std::string_view gcode_code_part(const std::string_view line)
{
    const std::string_view code{without_line_end(line)};
    return code.substr(0, code.find(';'));
}

namespace {

// The value of the number word at `pos` and its end, if the whole word is a number.
std::optional<std::pair<double, size_t>> number_word(const std::string_view code, const size_t pos)
{
    double value{0.};
    const char* const first{code.data() + pos};
    const char* const last{code.data() + code.size()};
    const auto [number_end, error]{fast_float::from_chars(first, last, value)};
    if (error != std::errc()
        || number_end == first
        || (number_end != last && !is_blank(*number_end)))
    {
        return std::nullopt;
    }
    return std::pair{value, size_t(number_end - code.data())};
}

} // namespace

GCodeParameterReader::GCodeParameterReader(const std::string_view code) :
    m_code(code),
    m_command_end(skip_word(code, skip_blanks(code, 0))),
    m_pos(m_command_end)
{}

std::optional<GCodeParameter> GCodeParameterReader::next()
{
    while (true) {
        m_pos = skip_blanks(m_code, m_pos);
        if (m_pos >= m_code.size()) {
            return std::nullopt;
        }
        const bool skip_value{std::exchange(m_skip_value, false)};
        const char c{m_code[m_pos]};
        const size_t word_end{skip_word(m_code, m_pos)};
        if (c < 'A' || c > 'Z') {
            m_pos = word_end;
            continue;
        }
        GCodeParameter parameter{.letter = c, .begin = m_pos, .end = word_end};
        m_pos = word_end;
        if (skip_value) {
            // The reader skipped this word looking for the value of the bare letter before it.
            return parameter;
        }
        if (parameter.begin + 1 < word_end) {
            // The value in the word of the letter.
            if (const auto number{number_word(m_code, parameter.begin + 1)};
                number && number->second == word_end && std::isfinite(number->first))
            {
                parameter.value = number->first;
            }
            return parameter;
        }
        // A bare letter: the next word is its value if it is a number, the reader skips it
        // otherwise.
        const size_t next_word{skip_blanks(m_code, word_end)};
        if (next_word >= m_code.size()) {
            return parameter;
        }
        if (const auto number{number_word(m_code, next_word)}) {
            if (std::isfinite(number->first)) {
                parameter.value = number->first;
            }
            parameter.end = number->second;
            m_pos         = number->second;
        } else {
            m_skip_value = true;
        }
        return parameter;
    }
}

GCodeWords parse_gcode_words(std::string_view line)
{
    line = without_line_end(line);
    GCodeWords words;
    std::string_view code{line};
    if (const size_t pos{line.find(';')}; pos != std::string_view::npos) {
        words.has_comment = true;
        words.comment     = line.substr(pos + 1);
        code              = line.substr(0, pos);
    }
    const size_t command_start{skip_blanks(code, 0)};
    GCodeParameterReader reader{code};
    words.command = code.substr(command_start, reader.command_end() - command_start);
    while (const std::optional<GCodeParameter> parameter{reader.next()}) {
        const int index{parameter->letter - 'A'};
        words.present |= 1u << index;
        if (parameter->value) {
            words.numeric |= 1u << index;
            words.values[size_t(index)] = *parameter->value;
        }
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
    } else if (words.is("G91")) {
        m_state.absolute_xyz = false;
    } else if (words.is("M82")) {
        m_state.absolute_e_local = true;
    } else if (words.is("M83")) {
        m_state.absolute_e_local = false;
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
    m_state.absolute_e = m_state.absolute_xyz && m_state.absolute_e_local;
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
