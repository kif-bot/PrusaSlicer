#include "Slic3r/Biz/libpgcode/LineContextCollector.hpp"

#include "Slic3r/Biz/libpgcode/ContextMarker.hpp"
#include "Slic3r/Biz/libpgcode/LineView.hpp"
#include "Slic3r/Biz/libpgcode/Utils.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstring>
#include <limits>
#include <optional>

#include <fast_float.h>

namespace Slic3r::Biz::libpgcode {

namespace {

constexpr uint32_t INVALID_ID = std::numeric_limits<uint32_t>::max();

bool is_blank(const char c)
{
    return c == ' ' || c == '\t';
}

char to_upper(const char c)
{
    return char(std::toupper(static_cast<unsigned char>(c)));
}

// Returns the end of the number at the start of [ptr, end) (sign, digits, decimal point, digits),
// `ptr` if there is none. An exponent is not a part of a G-code number, `G1X10E1` is X10 E1.
const char* number_end(const char* ptr, const char* const end)
{
    const char* const begin = ptr;
    if (ptr < end && (*ptr == '+' || *ptr == '-'))
        ++ptr;
    bool digits = false;
    for (; ptr < end && std::isdigit(static_cast<unsigned char>(*ptr)); ++ptr)
        digits = true;
    if (ptr < end && *ptr == '.')
        for (++ptr; ptr < end && std::isdigit(static_cast<unsigned char>(*ptr)); ++ptr)
            digits = true;
    return digits ? ptr : begin;
}

// A word of a G-code line: an upper case letter and its number, empty if the letter is not
// followed by a number.
struct Word
{
    char letter{0};
    std::string_view number;
};

// Reads the words of a G-code line. The words are separated by blanks or written without them
// (`G1X10E1`). A parenthesized comment is skipped, a semicolon starts a comment and an asterisk
// the checksum, both up to the end of the line.
class WordReader
{
public:
    explicit WordReader(const std::string_view line) :
        m_ptr(line.data()),
        m_end(line.data() + line.size())
    {}

    bool next(Word& word)
    {
        while (m_ptr < m_end) {
            const char c = *m_ptr;
            if (is_blank(c)) {
                ++m_ptr;
            } else if (c == '(') {
                const char* const close = std::find(m_ptr, m_end, ')');
                m_ptr                   = close == m_end ? m_end : close + 1;
            } else if (c == ';' || c == '*') {
                m_ptr = m_end;
            } else {
                word.letter = to_upper(c);
                ++m_ptr;
                const char* const end = number_end(m_ptr, m_end);
                word.number           = std::string_view(m_ptr, size_t(end - m_ptr));
                m_ptr                 = end;
                return true;
            }
        }
        return false;
    }

private:
    const char* m_ptr;
    const char* const m_end;
};

std::optional<double> parse_number(const std::string_view number)
{
    if (number.empty())
        return std::nullopt;
    // fast_float does not accept a leading plus sign.
    const char* const begin = number.front() == '+' ? number.data() + 1 : number.data();
    const char* const end   = number.data() + number.size();
    double value            = 0.;
    const fast_float::from_chars_result result = fast_float::from_chars(begin, end, value);
    if (result.ec != std::errc{} || result.ptr != end)
        return std::nullopt;
    return value;
}

struct MoveParams
{
    bool has_xy{false};
    std::optional<double> z;
    std::optional<double> e;
};

// Parses the words of a move command following the command word.
// `extrusion_axis` is the upper case letter of the extrusion axis, '\0' for none.
MoveParams parse_move_params(WordReader& words, const char extrusion_axis)
{
    MoveParams params;
    Word word;
    while (words.next(word)) {
        if (word.letter == 'X' || word.letter == 'Y')
            params.has_xy = true;
        else if (word.letter == 'Z')
            params.z = parse_number(word.number);
        else if (word.letter == extrusion_axis)
            params.e = parse_number(word.number);
    }
    return params;
}

} // namespace

bool is_move_command(const std::string_view line)
{
    WordReader words(line);
    Word command;
    if (!words.next(command))
        return false;
    if (command.letter == 'N' && !words.next(command))
        return false;
    unsigned code        = 0;
    const char* end      = command.number.data() + command.number.size();
    const auto [ptr, ec] = std::from_chars(command.number.data(), end, code);
    return command.letter == 'G'
        && !command.number.empty()
        && ec == std::errc{}
    && ptr == end
        && code <= 3;
}

std::optional<int> tool_selection(
    std::string_view line,
    const std::string_view prefix,
    const size_t tool_count,
    const bool deselection
)
{
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
        line.remove_suffix(1);
    while (!line.empty() && is_blank(line.front()))
        line.remove_prefix(1);
    if (prefix.empty() || line.substr(0, prefix.size()) != prefix)
        return std::nullopt;
    const char* const begin = line.data() + prefix.size();
    const char* const end   = line.data() + line.size();
    int tool                = 0;
    const auto [ptr, ec]    = std::from_chars(begin, end, tool);
    // The number has to be the whole argument.
    if (ec != std::errc{} || ptr == begin || (ptr != end && !is_blank(*ptr) && *ptr != ';'))
        return std::nullopt;
    if (tool >= 0 && size_t(tool) < tool_count)
        return tool;
    if (tool == -1 && deselection)
        return -1;
    return std::nullopt;
}

void MoveKindClassifier::set_extrusion_axis(const char axis)
{
    m_extrusion_axis = to_upper(axis);
}

MoveKind MoveKindClassifier::classify(std::string_view line)
{
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
        line.remove_suffix(1);
    size_t pos = 0;
    while (pos < line.size() && is_blank(line[pos]))
        ++pos;
    if (pos == line.size())
        return MoveKind::Other;

    if (line[pos] == ';') {
        const std::string_view comment = line.substr(pos + 1);
        if (comment.substr(0, reserved_tag(Tags::Wipe_Start).size())
            == reserved_tag(Tags::Wipe_Start))
            m_wiping = true;
        else if (comment.substr(0, reserved_tag(Tags::Wipe_End).size())
                 == reserved_tag(Tags::Wipe_End))
            m_wiping = false;
        return MoveKind::Other;
    }

    WordReader words(line.substr(pos));
    Word command;
    if (!words.next(command))
        return MoveKind::Other;
    // An optional line number.
    if (command.letter == 'N' && !words.next(command))
        return MoveKind::Other;
    const char letter = command.letter;
    // The code is an unsigned integer, a dot would make it a sub-code (e.g. G29.1), which is not a move.
    unsigned code = 0;
    const std::from_chars_result code_result =
        std::from_chars(command.number.data(), command.number.data() + command.number.size(), code);
    if ((letter != 'G' && letter != 'M')
        || command.number.empty()
        || code_result.ec != std::errc{}
        || code_result.ptr != command.number.data() + command.number.size())
        return MoveKind::Other;

    if (letter == 'M') {
        if (code == 82)
            m_absolute_e = true;
        else if (code == 83)
            m_absolute_e = false;
        return MoveKind::Other;
    }

    switch (code) {
    case 0:
    case 1:
    case 2:
    case 3:
        break;
    case 90:
        m_absolute_xyz = true;
        m_absolute_e   = true;
        return MoveKind::Other;
    case 91:
        m_absolute_xyz = false;
        m_absolute_e   = false;
        return MoveKind::Other;
    case 92: {
        const MoveParams params = parse_move_params(words, m_extrusion_axis);
        if (params.z)
            m_z = *params.z;
        if (params.e)
            m_e = *params.e;
        return MoveKind::Other;
    }
    default:
        return MoveKind::Other;
    }

    const MoveParams params = parse_move_params(words, m_extrusion_axis);
    double de               = 0.;
    if (params.e) {
        de = m_absolute_e ? *params.e - m_e : *params.e;
        m_e += de;
    }
    double dz = 0.;
    if (params.z) {
        dz = m_absolute_xyz ? *params.z - m_z : *params.z;
        m_z += dz;
    }

    if (m_wiping)
        return MoveKind::Wipe;
    // Arcs always move in XY.
    if (params.has_xy || code == 2 || code == 3) {
        if (de > 0.)
            return MoveKind::Extrude;
        return de == 0. ? MoveKind::Travel : MoveKind::Other;
    }
    if (params.e && !params.z) {
        if (de < 0.)
            return MoveKind::Retract;
        if (de > 0.)
            return MoveKind::Unretract;
        return MoveKind::Other;
    }
    if (params.z && !params.e && dz > 0.)
        return MoveKind::ZHop;
    return MoveKind::Other;
}

LineContextCollector::LineContextCollector() : m_table(std::make_shared<LineContextTable>())
{
    m_kind_ids.fill(INVALID_ID);
}

uint32_t LineContextCollector::context_id(const MoveKind kind)
{
    uint32_t& id = m_kind_ids[size_t(kind)];
    if (id == INVALID_ID) {
        LineContext context = m_state;
        context.kind        = kind;
        id                  = m_table->intern(context);
    }
    return id;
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
                m_state = next;
                m_kind_ids.fill(INVALID_ID);
            }
        } else {
            m_ids.emplace_back(this->context_id(m_kinds.classify(line)));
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

bool LineContextCollector::attach_to(LineView& gcode, ObjectTable objects)
{
    if (m_ids.size() != gcode.size()) {
        gcode.clear_contexts();
        return false;
    }
    gcode.set_contexts(std::move(m_table), std::move(m_ids));
    gcode.set_objects(std::move(objects));
    m_table = std::make_shared<LineContextTable>();
    m_ids.clear();
    m_kind_ids.fill(INVALID_ID);
    return true;
}

} // namespace Slic3r::Biz::libpgcode
