#include "Slic3r/Biz/Emboss/NSVGUtils.hpp"

#include <boost/nowide/cstdio.hpp>
#include <boost/nowide/fstream.hpp>
#include <nanosvg/nanosvg.h>
#include <array>
#include <sstream>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <vector>

#include <fmt/format.h>
#include <pugixml.hpp>
#include "fast_float.h"

#include "Slic3r/Biz/Algorithms/Polyline.hpp"
#include "Slic3r/Biz/Algorithms/Polygon.hpp"
#include "Slic3r/Biz/Algorithms/ClipperUtils.hpp"
#include "Slic3r/Biz/Algorithms/ExPolygonsWithId.hpp"
#include "Slic3r/Biz/Algorithms/HealPolygon.hpp"
#include "Slic3r/Domain/EmbossShape.hpp"
#include "Slic3r/Log.hpp"
#include "Slic3r/Utils.hpp"

using namespace Slic3r;
using namespace Slic3r::Biz;

namespace {
// see function nsvg__lineTo(NSVGparser* p, float x, float y)
bool is_line(const float* p, float precision = 1e-4f);

// convert curve in path to lines
struct LinesPath
{
    Domain::Polygons polygons;
    Domain::Polylines polylines;
};

LinesPath linearize_path(NSVGpath* first_path, const Emboss::NSVGLineParams& param);
Domain::HealedExPolygons fill_to_expolygons(
    const LinesPath& lines_path,
    const NSVGshape& shape,
    const Emboss::NSVGLineParams& param
);
Domain::HealedExPolygons stroke_to_expolygons(
    const LinesPath& lines_path,
    const NSVGshape& shape,
    const Emboss::NSVGLineParams& param
);
} // namespace

namespace Slic3r::Biz::Emboss {

Domain::ExPolygonsWithIds create_shape_with_ids(const NSVGimage& image, const NSVGLineParams& param)
{
    Domain::ExPolygonsWithIds result;
    size_t shape_id = 0;
    for (NSVGshape* shape_ptr = image.shapes; shape_ptr != NULL;
         shape_ptr            = shape_ptr->next, ++shape_id)
    {
        const NSVGshape& shape = *shape_ptr;
        if (!(shape.flags & NSVG_FLAGS_VISIBLE))
            continue;

        bool is_fill_used   = shape.fill.type != NSVG_PAINT_NONE;
        bool is_stroke_used = shape.stroke.type != NSVG_PAINT_NONE && shape.strokeWidth > 1e-5f;

        if (!is_fill_used && !is_stroke_used)
            continue;

        const LinesPath lines_path = linearize_path(shape.paths, param);

        if (is_fill_used) {
            unsigned unique_id      = static_cast<unsigned>(2 * shape_id);
            Domain::HealedExPolygons expoly = fill_to_expolygons(lines_path, shape, param);
            result.push_back({unique_id, expoly.expolygons, expoly.is_healed});
        }
        if (is_stroke_used) {
            unsigned unique_id      = static_cast<unsigned>(2 * shape_id + 1);
            Domain::HealedExPolygons expoly = stroke_to_expolygons(lines_path, shape, param);
            result.push_back({unique_id, expoly.expolygons, expoly.is_healed});
        }
    }

    // SVG is used as centered
    // Do not disturb user by settings of pivot position
    Algorithms::ExPolygonsWithId::center(result);
    return result;
}

Domain::Polygons to_polygons(const NSVGimage& image, const NSVGLineParams& param)
{
    Domain::Polygons result;
    for (NSVGshape* shape = image.shapes; shape != NULL; shape = shape->next) {
        if (!(shape->flags & NSVG_FLAGS_VISIBLE))
            continue;
        if (shape->fill.type == NSVG_PAINT_NONE)
            continue;
        const LinesPath lines_path = linearize_path(shape->paths, param);
        Slic3r::append(result, lines_path.polygons);
        // close polyline to create polygon
        Slic3r::append(result, Algorithms::Polyline::to_polygons(lines_path.polylines));
    }
    return result;
}

void bounds(const NSVGimage& image, Domain::Vec2f& min, Domain::Vec2f& max)
{
    for (const NSVGshape* shape = image.shapes; shape != NULL; shape = shape->next)
        for (const NSVGpath* path = shape->paths; path != NULL; path = path->next) {
            if (min.x() > path->bounds[0])
                min.x() = path->bounds[0];
            if (min.y() > path->bounds[1])
                min.y() = path->bounds[1];
            if (max.x() < path->bounds[2])
                max.x() = path->bounds[2];
            if (max.y() < path->bounds[3])
                max.y() = path->bounds[3];
        }
}

namespace {

// nanosvg skips the content of <defs> (except gradients) and has no <use>, so the glyphs of
// Cairo or PDF-to-SVG text, defined in <defs> and drawn by <use>, were lost (#248). Each <use>
// is replaced by a <g> with a copy of the element it references before nanosvg parses the
// document.

// Nested <use> deeper than this are left unexpanded.
constexpr int MAX_USE_DEPTH = 32;
// Elements and bytes (names, attributes and text) copied in total; above either the document is
// parsed as it is, without any expansion, so a document whose uses multiply each other or copy
// a large element many times can not exhaust the memory.
constexpr std::size_t MAX_COPIED_ELEMENTS = 200'000;
constexpr std::size_t MAX_COPIED_BYTES    = 32 * 1024 * 1024;

/**
 * @return Name of the element without a namespace prefix ("svg:use" -> "use").
 */
std::string_view local_name(const pugi::xml_node& node)
{
    const std::string_view name{node.name()};
    const std::size_t colon = name.rfind(':');
    return colon == std::string_view::npos ? name : name.substr(colon + 1);
}

/**
 * @return Whether the text has a "use" element: "<use" or "prefix:use" followed by whitespace,
 *         "/" or ">". It may be in a comment or text, it only saves reading documents without.
 */
bool may_have_use(std::string_view text)
{
    for (std::size_t pos = text.find("use"); pos != std::string_view::npos;
         pos             = text.find("use", pos + 1))
    {
        if (pos == 0 || (text[pos - 1] != '<' && text[pos - 1] != ':'))
            continue;
        const std::size_t next = pos + 3;
        if (next < text.size() && std::strchr(" \t\r\n/>", text[next]) != nullptr)
            return true;
    }
    return false;
}

/**
 * @return The id referenced by href (SVG 2) or xlink:href (SVG 1.1), empty when it is not a
 *         reference into the document.
 */
std::string referenced_id(const pugi::xml_node& use)
{
    pugi::xml_attribute href = use.attribute("href");
    if (!href)
        href = use.attribute("xlink:href");
    const std::string_view value{href.value()};
    if (value.size() < 2 || value.front() != '#')
        return {};
    return std::string{value.substr(1)};
}

/**
 * @brief Coordinate of the use (x or y) in pixels, as nanosvg converts a coordinate with a unit
 * (nsvg__convertToPixels()). Parsed without the locale.
 *
 * @return Empty for a value which is not a finite number with px, pt, pc, mm, cm, in or no unit
 *         (% and the font relative units are not supported).
 */
std::optional<float> parse_coordinate(std::string_view value, float dpi)
{
    const auto is_space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!value.empty() && is_space(value.front()))
        value.remove_prefix(1);
    while (!value.empty() && is_space(value.back()))
        value.remove_suffix(1);
    if (!value.empty() && value.front() == '+')
        value.remove_prefix(1);
    float number = 0.f;
    const fast_float::from_chars_result result =
        fast_float::from_chars(value.data(), value.data() + value.size(), number);
    if (result.ec != std::errc{} || !std::isfinite(number))
        return std::nullopt;
    const std::string_view unit{result.ptr, std::size_t(value.data() + value.size() - result.ptr)};
    if (unit.empty() || unit == "px")
        return number;
    if (unit == "pt")
        return number / 72.f * dpi;
    if (unit == "pc")
        return number / 6.f * dpi;
    if (unit == "mm")
        return number / 25.4f * dpi;
    if (unit == "cm")
        return number / 2.54f * dpi;
    if (unit == "in")
        return number * dpi;
    return std::nullopt;
}

/**
 * @brief Calls visit(node) for the nodes below root in document order, without recursion (the
 * nesting of a document is not limited). The children of a node are visited when visit returns
 * true.
 */
template <class Visit>
void for_each_node_below(const pugi::xml_node& root, Visit&& visit)
{
    pugi::xml_node node = root.first_child();
    while (node) {
        const bool descend = visit(node);
        if (descend && node.first_child()) {
            node = node.first_child();
            continue;
        }
        while (node != root && !node.next_sibling())
            node = node.parent();
        if (node == root)
            break;
        node = node.next_sibling();
    }
}

/**
 * @brief As for_each_node_below(), for the elements only.
 */
template <class Visit>
void for_each_element_below(const pugi::xml_node& root, Visit&& visit)
{
    for_each_node_below(
        root,
        [&visit](const pugi::xml_node& node)
        { return node.type() == pugi::node_element && visit(node); }
    );
}

struct CopySize
{
    std::size_t elements{0};
    std::size_t bytes{0};
};

/**
 * @return Elements of the element (with it) and the bytes of their names, attributes and text.
 */
CopySize copy_size(const pugi::xml_node& element)
{
    CopySize size;
    const auto add = [&size](const pugi::xml_node& node)
    {
        if (node.type() == pugi::node_element) {
            ++size.elements;
            size.bytes += std::strlen(node.name());
            for (const pugi::xml_attribute& attribute : node.attributes())
                size.bytes += std::strlen(attribute.name()) + std::strlen(attribute.value());
        } else {
            size.bytes += std::strlen(node.value());
        }
        return true;
    };
    add(element);
    for_each_node_below(element, add);
    return size;
}

/**
 * @brief Whether the element only defines a clip path, mask, pattern or marker. nanosvg does not
 * support them and draws their shapes as ordinary shapes, so a use in them, or of them, stays
 * unexpanded and drawn as nothing, as before uses were expanded (e.g. the clip paths written by
 * Adobe Illustrator).
 */
bool is_unsupported_container(const pugi::xml_node& element)
{
    const std::string_view name = local_name(element);
    return name == "clipPath" || name == "mask" || name == "pattern" || name == "marker";
}

/**
 * @return The uses below root, in document order, except those in an unsupported container.
 */
std::vector<pugi::xml_node> uses_below(const pugi::xml_node& root)
{
    std::vector<pugi::xml_node> uses;
    for_each_element_below(
        root,
        [&uses](const pugi::xml_node& element)
        {
            if (is_unsupported_container(element))
                return false;
            if (local_name(element) != "use")
                return true;
            uses.push_back(element);
            return false;
        }
    );
    return uses;
}

/**
 * @brief Whether the element with the id is the use itself or contains it, so expanding the use
 * would copy it into itself (also through copies made by an outer use, which keep the ids).
 */
bool is_cyclic(const pugi::xml_node& use, const std::string& id)
{
    for (pugi::xml_node node = use; node; node = node.parent())
        if (node.type() == pugi::node_element && id == node.attribute("id").value())
            return true;
    return false;
}

/**
 * @brief Removes the symbols which are not in <defs>. nanosvg draws their content in place,
 * a symbol is drawn only by a use. The ones in <defs> are left, nanosvg skips them.
 */
void remove_symbols_outside_defs(const pugi::xml_node& root)
{
    std::vector<pugi::xml_node> symbols;
    for_each_element_below(
        root,
        [&symbols](const pugi::xml_node& element)
        {
            const std::string_view name = local_name(element);
            if (name == "defs")
                return false;
            if (name != "symbol")
                return true;
            symbols.push_back(element);
            return false;
        }
    );
    for (const pugi::xml_node& symbol : symbols)
        symbol.parent().remove_child(symbol);
}

class UseExpander
{
public:
    UseExpander(const pugi::xml_document& document, float dpi) : m_dpi{dpi}
    {
        for_each_element_below(
            document,
            [this](const pugi::xml_node& element)
            {
                if (const char* id = element.attribute("id").value(); *id != '\0')
                    m_elements.emplace(id, element); // the first one wins, as in browsers
                return true;
            }
        );
    }

    /**
     * @return False when the expansion was stopped, the document is then partly expanded.
     */
    bool expand(const pugi::xml_node& root)
    {
        for (const pugi::xml_node& use : uses_below(root))
            if (!expand_use(use, 0))
                return false;
        return true;
    }

    std::size_t expanded_count() const
    {
        return m_expanded_count;
    }

    std::size_t unknown_count() const
    {
        return m_unknown_count;
    }

    std::size_t skipped_count() const
    {
        return m_skipped_count;
    }

    std::size_t unsupported_count() const
    {
        return m_unsupported_count;
    }

    std::size_t ignored_coordinates() const
    {
        return m_ignored_coordinates;
    }

private:
    bool expand_use(pugi::xml_node use, int depth)
    {
        const std::string id = referenced_id(use);
        const auto it        = m_elements.find(id);
        if (id.empty() || it == m_elements.end()) {
            // As before, nanosvg ignores the use.
            ++m_unknown_count;
            return true;
        }
        if (depth >= MAX_USE_DEPTH || is_cyclic(use, id)) {
            ++m_skipped_count;
            return true;
        }
        const pugi::xml_node referenced = it->second;
        if (is_unsupported_container(referenced)) {
            // A browser draws nothing for a use of a clip path, mask, pattern or marker, and
            // nanosvg would draw its shapes. Left as before, nanosvg ignores the use.
            return true;
        }
        if (local_name(referenced) == "svg") {
            // A nested <svg> would set the size of the image again, nanosvg ignores the use.
            ++m_unsupported_count;
            return true;
        }
        const CopySize size = copy_size(referenced);
        m_copied.elements += size.elements;
        m_copied.bytes += size.bytes;
        if (m_copied.elements > MAX_COPIED_ELEMENTS || m_copied.bytes > MAX_COPIED_BYTES)
            return false;

        // The group carries the presentation attributes of the use, the copy inherits them.
        // The group keeps the id of the use and the copy the id of the element, so the ids are
        // not unique and nanosvg names the shapes by the referenced element.
        pugi::xml_node group = use.parent().insert_child_before("g", use);
        std::string transform;
        float x = 0.f, y = 0.f;
        for (const pugi::xml_attribute& attribute : use.attributes()) {
            const std::string_view name{attribute.name()};
            if (name == "x" || name == "y") {
                // An unsupported value is ignored, as nanosvg ignores the use.
                const std::optional<float> value = parse_coordinate(attribute.value(), m_dpi);
                if (!value)
                    ++m_ignored_coordinates;
                (name == "x" ? x : y) = value.value_or(0.f);
            } else if (name == "transform")
                transform = attribute.value();
            else if (name != "href" && name != "xlink:href" && name != "width" && name != "height")
                group.append_attribute(attribute.name()) = attribute.value();
        }
        // The use's own transform is applied before the translation by x and y.
        if (x != 0.f || y != 0.f)
            transform += (transform.empty() ? "" : " ") + fmt::format("translate({},{})", x, y);
        if (!transform.empty())
            group.append_attribute("transform") = transform.c_str();
        // A later use of this use gets the expanded group.
        if (const auto use_it = m_elements.find(group.attribute("id").value());
            use_it != m_elements.end() && use_it->second == use)
            use_it->second = group;

        pugi::xml_node copy = group.append_copy(referenced);
        if (local_name(copy) == "symbol") {
            // A symbol is drawn as a group, its viewBox is not applied.
            copy.set_name("g");
            for (const char* name : {"viewBox", "preserveAspectRatio", "x", "y", "width", "height"})
                copy.remove_attribute(name);
        }
        use.parent().remove_child(use);
        ++m_expanded_count;

        std::vector<pugi::xml_node> nested_uses;
        if (local_name(copy) == "use")
            nested_uses.push_back(copy);
        else
            nested_uses = uses_below(copy);
        for (const pugi::xml_node& nested_use : nested_uses)
            if (!expand_use(nested_use, depth + 1))
                return false;
        return true;
    }

    float m_dpi;
    std::unordered_map<std::string, pugi::xml_node> m_elements;
    CopySize m_copied;
    std::size_t m_expanded_count{0};
    std::size_t m_unknown_count{0};
    std::size_t m_skipped_count{0};
    std::size_t m_unsupported_count{0};
    std::size_t m_ignored_coordinates{0};
};

/**
 * @brief Writes the saved document into a string.
 */
class StringWriter final : public pugi::xml_writer
{
public:
    explicit StringWriter(std::string& output) : m_output{output} {}

    void write(const void* data, size_t size) override
    {
        m_output.append(static_cast<const char*>(data), size);
    }

private:
    std::string& m_output;
};

} // namespace

std::optional<std::string> expand_uses(const std::string& file_data, float dpi)
{
    if (!may_have_use(file_data))
        return std::nullopt;

    pugi::xml_document document;
    const pugi::xml_parse_result parsed = document.load_buffer(
        file_data.data(),
        file_data.size(),
        pugi::parse_default | pugi::parse_declaration | pugi::parse_doctype
    );
    if (!parsed) {
        SPDLOG_WARN(
            "SVG <use> are not expanded, the document can not be read: {}",
            parsed.description()
        );
        return std::nullopt;
    }
    UseExpander expander{document, dpi};
    const bool expanded = expander.expand(document);
    if (!expanded) {
        SPDLOG_WARN(
            "SVG: <use> would copy more than {} elements or {} bytes, the document is read without "
            "expanding them",
            MAX_COPIED_ELEMENTS,
            MAX_COPIED_BYTES
        );
        return std::nullopt;
    }
    if (expander.unknown_count() > 0)
        SPDLOG_WARN(
            "SVG: {} <use> refer to an unknown element and are ignored",
            expander.unknown_count()
        );
    if (expander.skipped_count() > 0)
        SPDLOG_WARN(
            "SVG: {} <use> refer to an element containing them or are nested deeper than {}, they are ignored",
            expander.skipped_count(),
            MAX_USE_DEPTH
        );
    if (expander.unsupported_count() > 0)
        SPDLOG_WARN(
            "SVG: {} <use> refer to a nested <svg> and are ignored",
            expander.unsupported_count()
        );
    if (expander.ignored_coordinates() > 0)
        SPDLOG_WARN(
            "SVG: {} x or y of <use> are not a number with an absolute unit and are ignored",
            expander.ignored_coordinates()
        );
    if (expander.expanded_count() == 0)
        return std::nullopt; // nothing changed, the document is parsed as it is

    remove_symbols_outside_defs(document);
    std::string output;
    StringWriter writer{output};
    document.save(writer, "", pugi::format_raw, pugi::encoding_utf8);
    return output;
}

NSVGimage_ptr nsvgParseFromFile(const std::string& filename, const char* units, float dpi)
{
    // As nanosvg's nsvgParseFromFile(), null when the file can not be read.
    FILE* file = boost::nowide::fopen(filename.c_str(), "rb");
    if (file == nullptr)
        return {nullptr, &nsvgDelete};
    std::string data;
    std::array<char, 64 * 1024> buffer;
    while (const size_t read = std::fread(buffer.data(), 1, buffer.size(), file))
        data.append(buffer.data(), read);
    const bool failed = std::ferror(file) != 0;
    std::fclose(file);
    if (failed)
        return {nullptr, &nsvgDelete};
    return nsvgParse(data, units, dpi);
}

std::unique_ptr<std::string> read_from_disk(const std::string& path)
{
    if (path.empty())
        return nullptr;
    boost::nowide::ifstream fs{path};
    if (!fs.is_open())
        return nullptr;
    std::stringstream ss;
    ss << fs.rdbuf();
    return std::make_unique<std::string>(ss.str());
}

NSVGimage_ptr nsvgParse(const std::string& file_data, const char* units, float dpi)
{
    // NOTE: nsvg parser consume data from input(char *), it must be null terminated
    if (std::optional<std::string> expanded = expand_uses(file_data, dpi)) {
        NSVGimage* image = ::nsvgParse(expanded->data(), units, dpi);
        return {image, &nsvgDelete};
    }
    size_t size = file_data.size();
    // file data could be big, so it is allocated on heap
    std::unique_ptr<char[]> data_copy(new char[size + 1]);
    memcpy(data_copy.get(), file_data.c_str(), size);
    data_copy[size]  = '\0';
    NSVGimage* image = ::nsvgParse(data_copy.get(), units, dpi);
    return {image, &nsvgDelete};
}

size_t get_shapes_count(const NSVGimage& image)
{
    size_t count = 0;
    for (NSVGshape* s = image.shapes; s != NULL; s = s->next)
        ++count;
    return count;
}

// void save(const NSVGimage &image, std::ostream &data)
//{
// data << "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\"?>";
//
// // tl .. top left
// Domain::Vec2f tl(std::numeric_limits<float>::max(), std::numeric_limits<float>::max());
// // br .. bottom right
// Domain::Vec2f br(std::numeric_limits<float>::min(), std::numeric_limits<float>::min());
// bounds(image, tl, br);
//
// tl.x() = std::floor(tl.x());
// tl.y() = std::floor(tl.y());
//
// br.x() = std::ceil(br.x());
// br.y() = std::ceil(br.y());
// Domain::Vec2f s = br - tl;
// Domain::Point size = s.cast<Domain::coord_t>();
//
// data << "<svg xmlns=\"http://www.w3.org/2000/svg\" "
// << "width=\"" << size.x() << "mm\" "
// << "height=\"" << size.y() << "mm\" "
// << "viewBox=\"0 0 " << size.x() << " " << size.y() << "\" >\n";
// data << "<!-- Created with PrusaSlicer (https://www.prusa3d.com/prusaslicer/) -->\n";
//
// std::array<char, 128> buffer;
// auto write_point = [&tl, &buffer](std::string &d, const float *p) {
// float x = p[0] - tl.x();
// float y = p[1] - tl.y();
// auto  to_string = [&buffer](float f) -> std::string {
// auto [ptr, ec] = std::to_chars(buffer.data(), buffer.data() + buffer.size(), f);
// if (ec != std::errc{})
// return "0";
// return std::string(buffer.data(), ptr);
// };
// d += to_string(x) + "," + to_string(y) + " ";
// };
//
// for (const NSVGshape *shape = image.shapes; shape != NULL; shape = shape->next) {
// enum struct Type { move, line, curve, close }; // https://developer.mozilla.org/en-US/docs/Web/SVG/Attribute/d
// Type type = Type::move;
// std::string d = "M "; // move on start point
// for (const NSVGpath *path = shape->paths; path != NULL; path = path->next) {
// if (path->npts <= 1)
// continue;
//
// if (type == Type::close) {
// type = Type::move;
// // NOTE: After close must be a space
// d += " M "; // move on start point
// }
// write_point(d, path->pts);
// size_t path_size = static_cast<size_t>(path->npts - 1);
//
// if (path->closed) {
// // Do not use last point in path it is duplicit
// if (path->npts <= 4)
// continue;
// path_size = static_cast<size_t>(path->npts - 4);
// }
//
// for (size_t i = 0; i < path_size; i += 3) {
// const float *p = &path->pts[i * 2];
// if (!::is_line(p)) {
// if (type != Type::curve) {
// type = Type::curve;
// d += "C "; // start sequence of triplets defining curves
// }
// write_point(d, &p[2]);
// write_point(d, &p[4]);
// } else {
//
// if (type != Type::line) {
// type = Type::line;
// d += "L "; // start sequence of line points
// }
// }
// write_point(d, &p[6]);
// }
// if (path->closed) {
// type = Type::close;
// d += "Z"; // start sequence of line points
// }
// }
// if (type != Type::close) {
// //type = Type::close;
// d += "Z"; // closed path
// }
// data << "<path fill=\"#D2D2D2\" d=\"" << d << "\" />\n";
// }
// data << "</svg>\n";
//}
//
// bool save(const NSVGimage &image, const std::string &svg_file_path)
//{
// std::ofstream file{svg_file_path};
// if (!file.is_open())
// return false;
// save(image, file);
// return true;
//}
} // namespace Slic3r

namespace {
using namespace Slic3r; // Polygon + Vec2f

Domain::coord_t to_coor(float val, double scale)
{
    return static_cast<Domain::coord_t>(std::round(val * scale));
}

bool need_flattening(
    float tessTol,
    const Domain::Vec2f& p1,
    const Domain::Vec2f& p2,
    const Domain::Vec2f& p3,
    const Domain::Vec2f& p4
)
{
    // f .. first
    // s .. second
    auto det = [](const Domain::Vec2f& f, const Domain::Vec2f& s) {
        return std::fabs(f.x() * s.y() - f.y() * s.x());
    };

    Domain::Vec2f pd  = (p4 - p1);
    Domain::Vec2f pd2 = (p2 - p4);
    float d2          = det(pd2, pd);
    Domain::Vec2f pd3 = (p3 - p4);
    float d3          = det(pd3, pd);
    float d23         = d2 + d3;

    return (d23 * d23) >= tessTol * pd.squaredNorm();
}

// see function nsvg__lineTo(NSVGparser* p, float x, float y)
bool is_line(const float* p, float precision)
{
    // Domain::Vec2f p1(p[0], p[1]);
    // Domain::Vec2f p2(p[2], p[3]);
    // Domain::Vec2f p3(p[4], p[5]);
    // Domain::Vec2f p4(p[6], p[7]);
    float dx_3 = (p[6] - p[0]) / 3.f;
    float dy_3 = (p[7] - p[1]) / 3.f;

    return Domain::is_approx(p[2], p[0] + dx_3, precision)
        && Domain::is_approx(p[4], p[6] - dx_3, precision)
        && Domain::is_approx(p[3], p[1] + dy_3, precision)
        && Domain::is_approx(p[5], p[7] - dy_3, precision);
}

/**
@brief Convert cubic curve to lines
Inspired by nanosvgrast.h function nsvgRasterize -> nsvg__flattenShape -> nsvg__flattenCubicBez
https://github.com/memononen/nanosvg/blob/f0a3e1034dd22e2e87e5db22401e44998383124e/src/nanosvgrast.h#L335
@param polygon Result points
@param tessTol Tesselation tolerance
@param p1 Curve point
@param p2 Curve point
@param p3 Curve point
@param p4 Curve point
@param level Actual depth of recursion
*/
void flatten_cubic_bez(
    Domain::Points& points,
    float tessTol,
    const Domain::Vec2f& p1,
    const Domain::Vec2f& p2,
    const Domain::Vec2f& p3,
    const Domain::Vec2f& p4,
    int level
)
{
    if (!need_flattening(tessTol, p1, p2, p3, p4)) {
        Domain::coord_t x = static_cast<Domain::coord_t>(std::round(p4.x()));
        Domain::coord_t y = static_cast<Domain::coord_t>(std::round(p4.y()));
        points.emplace_back(x, y);
        return;
    }

    --level;
    if (level == 0)
        return;

    Domain::Vec2f p12   = (p1 + p2) * 0.5f;
    Domain::Vec2f p23   = (p2 + p3) * 0.5f;
    Domain::Vec2f p34   = (p3 + p4) * 0.5f;
    Domain::Vec2f p123  = (p12 + p23) * 0.5f;
    Domain::Vec2f p234  = (p23 + p34) * 0.5f;
    Domain::Vec2f p1234 = (p123 + p234) * 0.5f;
    flatten_cubic_bez(points, tessTol, p1, p12, p123, p1234, level);
    flatten_cubic_bez(points, tessTol, p1234, p234, p34, p4, level);
}

LinesPath linearize_path(NSVGpath* first_path, const Emboss::NSVGLineParams& param)
{
    LinesPath result;
    Domain::Polygons& polygons   = result.polygons;
    Domain::Polylines& polylines = result.polylines;

    // multiple use of allocated memmory for points between paths
    Domain::Points points;
    for (NSVGpath* path = first_path; path != NULL; path = path->next) {
        // Flatten path
        Domain::coord_t x = to_coor(path->pts[0], param.scale);
        Domain::coord_t y = to_coor(path->pts[1], param.scale);
        points.emplace_back(x, y);
        size_t path_size = (path->npts > 1) ? static_cast<size_t>(path->npts - 1) : 0;
        for (size_t i = 0; i < path_size; i += 3) {
            const float* p = &path->pts[i * 2];
            if (is_line(p)) {
                // point p4
                Domain::coord_t xx = to_coor(p[6], param.scale);
                Domain::coord_t yy = to_coor(p[7], param.scale);
                points.emplace_back(xx, yy);
                continue;
            }
            Domain::Vec2f p1(p[0], p[1]);
            Domain::Vec2f p2(p[2], p[3]);
            Domain::Vec2f p3(p[4], p[5]);
            Domain::Vec2f p4(p[6], p[7]);
            flatten_cubic_bez(
                points,
                param.tesselation_tolerance,
                p1 * param.scale,
                p2 * param.scale,
                p3 * param.scale,
                p4 * param.scale,
                param.max_level
            );
        }
        assert(!points.empty());
        if (points.empty())
            continue;

        if (param.is_y_negative)
            for (Domain::Point& p : points)
                p.y() = -p.y();

        if (path->closed) {
            polygons.emplace_back(points);
        } else {
            polylines.emplace_back(points);
        }
        // prepare for new path - recycle alocated memory
        points.clear();
    }
    Algorithms::Polygon::remove_consecutive_duplicate_points(polygons);
    Algorithms::Polyline::remove_consecutive_duplicate_points(polylines);
    return result;
}

Domain::HealedExPolygons fill_to_expolygons(
    const LinesPath& lines_path,
    const NSVGshape& shape,
    const Emboss::NSVGLineParams& param
)
{
    Domain::Polygons fill = lines_path.polygons; // copy

    // close polyline to create polygon
    Slic3r::append(fill, Algorithms::Polyline::to_polygons(lines_path.polylines));
    if (fill.empty())
        return {{}, false};

    // if (shape->fillRule == NSVGfillRule::NSVG_FILLRULE_NONZERO)
    bool is_non_zero = true;
    if (shape.fillRule == NSVGfillRule::NSVG_FILLRULE_EVENODD)
        is_non_zero = false;

    return Algorithms::HealPolygon::heal_polygons(fill, is_non_zero, param.max_heal_iteration);
}

struct DashesParam
{
    // first dash length
    float dash_length = 1.f; // scaled

    // is current dash .. true
    // is current space .. false
    bool is_line = true;

    // current index to array
    unsigned char dash_index                    = 0;
    static constexpr size_t max_dash_array_size = 8; // limitation of nanosvg strokeDashArray
    std::array<float, max_dash_array_size> dash_array; // scaled
    unsigned char dash_count = 0; // count of values in array

    explicit DashesParam(const NSVGshape& shape, double scale) : dash_count(shape.strokeDashCount)
    {
        assert(dash_count > 0);
        assert(dash_count <= max_dash_array_size); // limitation of nanosvg strokeDashArray
        for (size_t i = 0; i < dash_count; ++i)
            dash_array[i] = static_cast<float>(shape.strokeDashArray[i] * scale);

        // Figure out dash offset.
        float all_dash_length = 0;
        for (unsigned char j = 0; j < dash_count; ++j)
            all_dash_length += dash_array[j];

        if (dash_count % 2 == 1) // (shape.strokeDashCount & 1)
            all_dash_length *= 2.0f;

        // Find location inside pattern
        float dash_offset = fmodf(static_cast<float>(shape.strokeDashOffset * scale), all_dash_length);
        if (dash_offset < 0.0f)
            dash_offset += all_dash_length;

        while (dash_offset > dash_array[dash_index]) {
            dash_offset -= dash_array[dash_index];
            dash_index = (dash_index + 1) % shape.strokeDashCount;
            is_line    = !is_line;
        }

        dash_length = dash_array[dash_index] - dash_offset;
    }
};

Domain::Polylines to_dashes(const Domain::Polyline& polyline, const DashesParam& param)
{
    Domain::Polylines dashes;
    Domain::Polyline dash; // cache for one dash in dashed line
    Domain::Point prev_point;

    bool is_line             = param.is_line;
    unsigned char dash_index = param.dash_index;
    float dash_length        = param.dash_length; // current rest of dash distance
    for (const Domain::Point& point : polyline.points) {
        if (&point == &polyline.points.front()) {
            // is first point
            prev_point = point; // copy
            continue;
        }

        Domain::Point diff        = point - prev_point;
        float line_segment_length = diff.cast<float>().norm();
        while (dash_length < line_segment_length) {
            // Calculate intermediate point
            float d                    = dash_length / line_segment_length;
            Domain::Point move_point   = diff * d;
            Domain::Point intermediate = prev_point + move_point;

            // add Dash in stroke
            if (is_line) {
                if (dash.empty()) {
                    dashes.emplace_back(Domain::Points{prev_point, intermediate});
                } else {
                    dash.append(prev_point);
                    dash.append(intermediate);
                    dashes.push_back(dash);
                    dash.clear();
                }
            }

            diff -= move_point;
            line_segment_length -= dash_length;
            prev_point = intermediate;

            // Advance dash pattern
            is_line     = !is_line;
            dash_index  = (dash_index + 1) % param.dash_count;
            dash_length = param.dash_array[dash_index];
        }

        if (is_line)
            dash.append(prev_point);
        dash_length -= line_segment_length;
        prev_point = point; // copy
    }

    // add last dash
    if (is_line) {
        assert(!dash.empty());
        dash.append(prev_point); // prev_point == polyline.points.back()
        dashes.push_back(dash);
    }
    return dashes;
}

Domain::HealedExPolygons stroke_to_expolygons(
    const LinesPath& lines_path,
    const NSVGshape& shape,
    const Emboss::NSVGLineParams& param
)
{
    // convert stroke to polygon
    ClipperLib::JoinType join_type = ClipperLib::JoinType::jtSquare;
    switch (static_cast<NSVGlineJoin>(shape.strokeLineJoin)) {
    case NSVGlineJoin::NSVG_JOIN_BEVEL:
        join_type = ClipperLib::JoinType::jtSquare;
        break;
    case NSVGlineJoin::NSVG_JOIN_MITER:
        join_type = ClipperLib::JoinType::jtMiter;
        break;
    case NSVGlineJoin::NSVG_JOIN_ROUND:
        join_type = ClipperLib::JoinType::jtRound;
        break;
    }

    double mitter = shape.miterLimit * param.scale;
    if (join_type == ClipperLib::JoinType::jtRound) {
        // mitter is used as ArcTolerance
        // http://www.angusj.com/delphi/clipper/documentation/Docs/Units/ClipperLib/Classes/ClipperOffset/Properties/ArcTolerance.htm
        mitter = std::pow(param.tesselation_tolerance, 1 / 3.);
    }
    float stroke_width = static_cast<float>(shape.strokeWidth * param.scale);

    ClipperLib::EndType end_type = ClipperLib::EndType::etOpenButt;
    switch (static_cast<NSVGlineCap>(shape.strokeLineCap)) {
    case NSVGlineCap::NSVG_CAP_BUTT:
        end_type = ClipperLib::EndType::etOpenButt;
        break;
    case NSVGlineCap::NSVG_CAP_ROUND:
        end_type = ClipperLib::EndType::etOpenRound;
        break;
    case NSVGlineCap::NSVG_CAP_SQUARE:
        end_type = ClipperLib::EndType::etOpenSquare;
        break;
    }

    Domain::Polygons result;
    if (shape.strokeDashCount > 0) {
        DashesParam params(shape, param.scale);
        Domain::Polylines dashes;
        for (const Domain::Polyline& polyline : lines_path.polylines)
            Slic3r::append(dashes, to_dashes(polyline, params));
        for (const Domain::Polygon& polygon : lines_path.polygons)
            Slic3r::append(dashes, to_dashes(Algorithms::Polygon::to_polyline(polygon), params));
        result = Algorithms::ClipperUtils::offset(dashes, stroke_width / 2, join_type, mitter, end_type);
    } else {
        result = Algorithms::ClipperUtils::contour_to_polygons(
            lines_path.polygons,
            stroke_width,
            join_type,
            mitter
        );
        Slic3r::append(
            result,
            Algorithms::ClipperUtils::offset(lines_path.polylines, stroke_width / 2, join_type, mitter, end_type)
        );
    }

    bool is_non_zero = true;
    return Algorithms::HealPolygon::heal_polygons(result, is_non_zero, param.max_heal_iteration);
}

} // namespace
