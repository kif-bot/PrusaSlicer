#include "Slic3r/Biz/libpgcode/LineContextCollector.hpp"

#include "Slic3r/Biz/libpgcode/ContextMarker.hpp"
#include "Slic3r/Biz/libpgcode/LineView.hpp"
#include "Slic3r/Biz/libpgcode/Utils.hpp"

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

struct MoveParams
{
    bool has_xy{false};
    std::optional<double> z;
    std::optional<double> e;
};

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

// Parses the words of a move command, `body` is the text after the command up to the comment.
// `extrusion_axis` is the upper case letter of the extrusion axis, '\0' for none.
MoveParams parse_move_params(const std::string_view body, const char extrusion_axis)
{
    MoveParams params;
    const char* ptr       = body.data();
    const char* const end = body.data() + body.size();
    while (ptr < end) {
        if (is_blank(*ptr)) {
            ++ptr;
            continue;
        }
        const char axis = char(std::toupper(static_cast<unsigned char>(*ptr++)));
        const char* const value_end = number_end(ptr, end);
        double value                = 0.;
        bool parsed                 = false;
        if (value_end != ptr) {
            // fast_float does not accept a leading plus sign.
            const char* const value_begin = *ptr == '+' ? ptr + 1 : ptr;
            const fast_float::from_chars_result result =
                fast_float::from_chars(value_begin, value_end, value);
            parsed = result.ec == std::errc{} && result.ptr == value_end;
            ptr    = value_end;
        } else {
            // Not a word, skip up to the next blank.
            while (ptr < end && !is_blank(*ptr))
                ++ptr;
        }
        if (axis == 'X' || axis == 'Y')
            params.has_xy = true;
        else if (axis == 'Z' && parsed)
            params.z = value;
        else if (axis == extrusion_axis && parsed)
            params.e = value;
    }
    return params;
}

} // namespace

void MoveKindClassifier::set_extrusion_axis(const char axis)
{
    m_extrusion_axis = char(std::toupper(static_cast<unsigned char>(axis)));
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

    const char letter = char(std::toupper(static_cast<unsigned char>(line[pos++])));
    unsigned code     = 0;
    const std::from_chars_result code_result =
        std::from_chars(line.data() + pos, line.data() + line.size(), code);
    if (code_result.ec != std::errc{} || (letter != 'G' && letter != 'M'))
        return MoveKind::Other;
    // A dot would make it a sub-code (e.g. G29.1), which is not a move.
    if (code_result.ptr != line.data() + line.size() && *code_result.ptr == '.')
        return MoveKind::Other;
    pos                         = size_t(code_result.ptr - line.data());
    const std::string_view body = line.substr(pos, line.find(';', pos) - pos);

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
        const MoveParams params = parse_move_params(body, m_extrusion_axis);
        if (params.z)
            m_z = *params.z;
        if (params.e)
            m_e = *params.e;
        return MoveKind::Other;
    }
    default:
        return MoveKind::Other;
    }

    const MoveParams params = parse_move_params(body, m_extrusion_axis);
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
