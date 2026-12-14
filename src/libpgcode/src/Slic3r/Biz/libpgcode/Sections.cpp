#include "Slic3r/Biz/libpgcode/Sections.hpp"

#include "Slic3r/Biz/libpgcode/Utils.hpp"

#include <memory>
#include <string_view>
#include <vector>

namespace Slic3r::Biz::libpgcode {

namespace {

bool is_tag_line(std::string_view line, const Tags tag)
{
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
        line.remove_suffix(1);
    return line.size() > 1 && line.front() == ';' && line.substr(1) == reserved_tag(tag);
}

// Header lines without contexts become part of the prologue.
LineView as_prologue(const LineView& header)
{
    LineView out = header;
    if (!out.empty() && !out.has_contexts()) {
        auto table = std::make_shared<LineContextTable>();
        LineContext context;
        context.source = LineSource::Prologue;
        out.set_contexts(table, std::vector<uint32_t>(out.size(), table->intern(context)));
    }
    return out;
}

} // namespace

SectionBounds find_sections(const LineView& gcode)
{
    const size_t count = gcode.size();
    SectionBounds bounds{0, count};
    if (gcode.has_contexts()) {
        while (bounds.body_begin < count
               && gcode.context(bounds.body_begin).source == LineSource::Prologue)
            ++bounds.body_begin;
        while (bounds.body_end > bounds.body_begin
               && gcode.context(bounds.body_end - 1).source == LineSource::Epilogue)
            --bounds.body_end;
        return bounds;
    }

    for (size_t i = 0; i < count; ++i) {
        if (is_tag_line(gcode[i], Tags::First_Line_M73_Placeholder)) {
            bounds.body_begin = i + 1;
            break;
        }
    }
    for (size_t i = count; i > bounds.body_begin; --i) {
        if (is_tag_line(gcode[i - 1], Tags::Last_Line_M73_Placeholder)) {
            bounds.body_end = i - 1;
            break;
        }
    }
    return bounds;
}

namespace {

bool is_comment_or_blank(std::string_view line)
{
    while (
        !line.empty()
        && (line.front() == ' '
            || line.front() == '\t'
            || line.front() == '\r'
            || line.front() == '\n')
    )
        line.remove_prefix(1);
    return line.empty() || line.front() == ';';
}

bool has_tag_line(const LineView& gcode, const Tags tag)
{
    for (size_t i = 0; i < gcode.size(); ++i) {
        if (is_tag_line(gcode[i], tag))
            return true;
    }
    return false;
}

} // namespace

SectionBounds find_file_sections(const LineView& gcode)
{
    if (gcode.has_contexts()
        || (has_tag_line(gcode, Tags::First_Line_M73_Placeholder)
            && has_tag_line(gcode, Tags::Last_Line_M73_Placeholder)))
        return find_sections(gcode);

    const size_t count = gcode.size();
    SectionBounds bounds{0, count};
    while (bounds.body_begin < count && is_comment_or_blank(gcode[bounds.body_begin]))
        ++bounds.body_begin;
    while (bounds.body_end > bounds.body_begin && is_comment_or_blank(gcode[bounds.body_end - 1]))
        --bounds.body_end;
    return bounds;
}

Sections split_sections(const LineView& gcode)
{
    const SectionBounds bounds = find_sections(gcode);
    return Sections{
        gcode.slice(0, bounds.body_begin),
        gcode.slice(bounds.body_begin, bounds.body_end),
        gcode.slice(bounds.body_end, gcode.size())
    };
}

LineView assemble_sections(
    const LineView& prologue,
    const LineView& header_prepend,
    const LineView& header_append,
    const LineView& body,
    const LineView& epilogue
)
{
    LineView out;
    out.append(prologue.has_contexts() ? as_prologue(header_prepend) : header_prepend);
    out.append(prologue);
    out.append(prologue.has_contexts() ? as_prologue(header_append) : header_append);
    out.append(body);
    out.append(epilogue);
    return out;
}

} // namespace Slic3r::Biz::libpgcode
