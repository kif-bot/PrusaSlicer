#include "FindReplace.hpp"

#include <boost/algorithm/string/replace.hpp>
#include <boost/algorithm/string/find.hpp>
#include <boost/range/iterator_range_core.hpp>
#include <cctype> // isalpha
#include <exception>
#include <iterator>
#include <tuple>
#include <utility>
#include <cstring>

#include "libslic3r/SlicingStatus.hpp"
#include "libslic3r/Utils.hpp"
#include "Slic3r/Exception.hpp"
#include "libslic3r/ConfigViews.hpp"
#include "Slic3r/Biz/libpgcode/ContextMarker.hpp"

namespace Slic3r {

// Similar to https://npp-user-manual.org/docs/searching/#extended-search-mode
const void unescape_extended_search_mode(std::string &s)
{
    boost::replace_all(s, "\\n", "\n"); // Line Feed control character LF (ASCII 0x0A)
    boost::replace_all(s, "\\r", "\r"); // Carriage Return control character CR (ASCII 0x0D)
    boost::replace_all(s, "\\t", "\t"); // TAB control character (ASCII 0x09)
    boost::replace_all(s, "\\0", "\0x00"); // NUL control character (ASCII 0x00)
    boost::replace_all(s, "\\\\", "\\"); // Backslash character (ASCII 0x5C)

// Notepad++ also supports:
// \o: the octal representation of a byte, made of 3 digits in the 0-7 range
// \d: the decimal representation of a byte, made of 3 digits in the 0-9 range
// \x: the hexadecimal representation of a byte, made of 2 digits in the 0-9, A-F/a-f range.
// \u: The hexadecimal representation of a two-byte character, made of 4 digits in the 0-9, A-F/a-f range.
}

namespace {
[[noreturn]] void
throw_invalid_substitutions(Biz::Slicing::InvalidGCodeSubstitutionsPayload payload)
{
    throw Biz::Slicing::Exception(
        Biz::Slicing::Error{
            .code      = Biz::Slicing::ErrorCode::InvalidGCodeSubstitutions,
            .item_keys = {"gcode_substitutions"},
            .payload   = std::move(payload)
        }
    );
}
} // namespace

GCodeFindReplace::GCodeFindReplace(const std::vector<std::string> &gcode_substitutions)
{
    if ((gcode_substitutions.size() % 4) != 0)
        throw_invalid_substitutions({.value_count = gcode_substitutions.size()});

    m_substitutions.reserve(gcode_substitutions.size() / 4);
    for (size_t i = 0; i < gcode_substitutions.size(); i += 4) {
        Substitution out;
        try {
            out.plain_pattern    = gcode_substitutions[i];
            out.format           = gcode_substitutions[i + 1];
            const std::string &params = gcode_substitutions[i + 2];
            out.regexp           = strchr(params.c_str(), 'r') != nullptr || strchr(params.c_str(), 'R') != nullptr;
            out.case_insensitive = strchr(params.c_str(), 'i') != nullptr || strchr(params.c_str(), 'I') != nullptr;
            out.whole_word       = strchr(params.c_str(), 'w') != nullptr || strchr(params.c_str(), 'W') != nullptr;
            out.single_line      = strchr(params.c_str(), 's') != nullptr || strchr(params.c_str(), 'S') != nullptr;
            if (out.regexp) {
                out.regexp_pattern.assign(
                    out.whole_word ? 
                        std::string("\\b") + out.plain_pattern + "\\b" :
                        out.plain_pattern,
                    (out.case_insensitive ? boost::regex::icase : 0) | boost::regex::optimize);
            } else {
                unescape_extended_search_mode(out.plain_pattern);
                unescape_extended_search_mode(out.format);
            }
        } catch (const std::exception &ex) {
            throw_invalid_substitutions({.substitution_index = i / 4, .message = ex.what()});
        }
        m_substitutions.emplace_back(std::move(out));
    }
}

class ToStringIterator 
{
public:
    using iterator_category     = std::output_iterator_tag;
    using value_type            = void;
    using difference_type       = void;
    using pointer               = void;
    using reference             = void;

    ToStringIterator(std::string &data) : m_data(&data) {}

    ToStringIterator& operator=(const char val) {
        size_t needs = m_data->size() + 1;
        if (m_data->capacity() < needs)
            m_data->reserve(next_highest_power_of_2(needs));
        m_data->push_back(val);
        return *this;
    }

    ToStringIterator& operator*()     { return *this; }
    ToStringIterator& operator++()    { return *this; }
    ToStringIterator  operator++(int) { return *this; }

private:
    std::string *m_data;
};

template<typename FindFn>
static void find_and_replace_whole_word(std::string &inout, const std::string &match, const std::string &replace, FindFn find_fn)
{
    if (! match.empty() && inout.size() >= match.size() && match != replace) {
        std::string out;
        auto [i, j] = find_fn(inout, 0, match);
        size_t k = 0;
        for (; i != std::string::npos; std::tie(i, j) = find_fn(inout, i, match)) {
            if ((i == 0 || ! std::isalnum(inout[i - 1])) && (j == inout.size() || ! std::isalnum(inout[j]))) {
                out.reserve(inout.size());
                out.append(inout, k, i - k);
                out.append(replace);
                i = k = j;
            } else
                i += match.size();
        }
        if (k > 0) {
            out.append(inout, k, inout.size() - k);
            inout.swap(out);
        }
    }
}

std::string GCodeFindReplace::process_layer(const std::string& gcode)
{
    using namespace Biz::libpgcode;

    // The substitutions do not see the line context markers of the generator, they are applied to
    // the same text as without the markers (even if only markers are left, an empty text may match),
    // and the markers move with the text they precede. Markers produced by the substitutions are
    // escaped.
    if (gcode.find(CONTEXT_MARKER) == std::string::npos) {
        std::string out = this->substitute(gcode);
        escape_context_markers(out);
        return out;
    }
    MaskedContextMarkers masked = mask_context_markers(gcode);
    for (const Substitution& substitution : m_substitutions)
        apply_text_edits(masked, find_edits(substitution, masked.text));
    escape_context_markers(masked);
    return unmask_context_markers(masked);
}

// The edits of substitute() for one substitution, the same matches in the same order.
std::vector<Biz::libpgcode::TextEdit>
GCodeFindReplace::find_edits(const Substitution& substitution, const std::string& in)
{
    std::vector<Biz::libpgcode::TextEdit> edits;
    if (substitution.regexp) {
        // The matches of boost::regex_replace().
        const boost::match_flag_type flags =
            (substitution.single_line ?
                 boost::match_single_line | boost::match_default :
                 boost::match_not_dot_newline | boost::match_default)
            | boost::format_all;
        for (boost::sregex_iterator it(in.begin(), in.end(), substitution.regexp_pattern, flags),
             end;
             it != end;
             ++it)
        {
            const boost::smatch& match = *it;
            std::string replacement;
            match.format(
                ToStringIterator(replacement),
                substitution.format,
                flags,
                substitution.regexp_pattern
            );
            edits.push_back(
                {size_t(match[0].first - in.begin()),
                 size_t(match[0].second - in.begin()),
                 std::move(replacement)}
            );
        }
        return edits;
    }

    const std::string& pattern = substitution.plain_pattern;
    const auto find            = [&substitution, &pattern, &in](const size_t start_pos)
    {
        if (!substitution.case_insensitive) {
            const size_t pos = in.find(pattern, start_pos);
            return std::make_pair(pos, pos + (pos == std::string::npos ? 0 : pattern.size()));
        }
        boost::iterator_range<std::string::const_iterator> r1(in.begin() + start_pos, in.end());
        boost::iterator_range<std::string::const_iterator> r2(pattern.begin(), pattern.end());
        const auto res = boost::ifind_first(r1, r2);
        return res ?
            std::make_pair(size_t(res.begin() - in.begin()), size_t(res.end() - in.begin())) :
            std::make_pair(std::string::npos, std::string::npos);
    };
    if (pattern.empty())
        return edits;
    if (substitution.whole_word) {
        // The matches of find_and_replace_whole_word().
        if (in.size() < pattern.size() || pattern == substitution.format)
            return edits;
        for (auto [i, j] = find(0); i != std::string::npos; std::tie(i, j) = find(i)) {
            if ((i == 0 || !std::isalnum(in[i - 1])) && (j == in.size() || !std::isalnum(in[j]))) {
                edits.push_back({i, j, substitution.format});
                i = j;
            } else
                i += pattern.size();
        }
    } else {
        // The matches of boost::replace_all() / boost::ireplace_all().
        for (auto [i, j] = find(0); i != std::string::npos; std::tie(i, j) = find(j))
            edits.push_back({i, j, substitution.format});
    }
    return edits;
}

std::string GCodeFindReplace::substitute(const std::string& ain)
{
    std::string out;
    const std::string *in = &ain;
    std::string temp;
    temp.reserve(in->size());

    for (const Substitution &substitution : m_substitutions) {
        if (substitution.regexp) {
            temp.clear();
            temp.reserve(in->size());
            boost::regex_replace(ToStringIterator(temp), in->begin(), in->end(),
                substitution.regexp_pattern, substitution.format, 
                (substitution.single_line ? boost::match_single_line | boost::match_default : boost::match_not_dot_newline | boost::match_default) | boost::format_all);
            std::swap(out, temp);
        } else {
            if (in == &ain)
                out = ain;
            // Plain substitution
            if (substitution.case_insensitive) {
                if (substitution.whole_word)
                    find_and_replace_whole_word(out, substitution.plain_pattern, substitution.format,
                        [](const std::string &str, size_t start_pos, const std::string &match) {
                            auto begin = str.begin() + start_pos;
                            boost::iterator_range<std::string::const_iterator> r1(begin, str.end());
                            boost::iterator_range<std::string::const_iterator> r2(match.begin(), match.end());
                            auto res = boost::ifind_first(r1, r2);
                            return res ? std::make_pair(size_t(res.begin() - str.begin()), size_t(res.end() - str.begin())) : std::make_pair(std::string::npos, std::string::npos);
                        });
                else
                    boost::ireplace_all(out, substitution.plain_pattern, substitution.format);
            } else {
                if (substitution.whole_word)
                    find_and_replace_whole_word(out, substitution.plain_pattern, substitution.format,
                        [](const std::string &str, size_t start_pos, const std::string &match) { 
                            size_t pos = str.find(match, start_pos);
                            return std::make_pair(pos, pos + (pos == std::string::npos ? 0 : match.size()));
                        });
                else
                    boost::replace_all(out, substitution.plain_pattern, substitution.format);
            }
        }
        in = &out;
    }

    return out;
}

}
