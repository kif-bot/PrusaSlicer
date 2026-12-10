#ifndef slic3r_FindReplace_hpp_
#define slic3r_FindReplace_hpp_

#include <boost/regex.hpp>
#include <boost/regex/v5/regex.hpp>
#include <string>
#include <vector>

#include "libslic3r/ConfigViews.hpp"
#include "Slic3r/Biz/libpgcode/ContextMarker.hpp"

namespace Slic3r {

class GCodeFindReplace {
public:
    GCodeFindReplace(const PrintConfigView &print_config) : GCodeFindReplace(print_config.get<std::vector<std::string>>("gcode_substitutions")) {}
    // @throw Biz::Slicing::Exception with ErrorCode::InvalidGCodeSubstitutions when the number of
    // values is not a multiple of four or a regular expression cannot be compiled.
    GCodeFindReplace(const std::vector<std::string> &gcode_substitutions);

    // Applies the substitutions to a chunk of G-code. Line context markers of the generator are
    // taken out before and put back after the substitutions in front of the same text, markers
    // produced by the substitutions are escaped.
    std::string process_layer(const std::string &gcode);
    
private:
    std::string substitute(const std::string& gcode);

    struct Substitution;
    static std::vector<Biz::libpgcode::TextEdit>
    find_edits(const Substitution& substitution, const std::string& in);

    struct Substitution {
        std::string     plain_pattern;
        boost::regex    regexp_pattern;
        std::string     format;

        bool            regexp { false };
        bool            case_insensitive { false };
        bool            whole_word { false };
        // Valid for regexp only. Equivalent to Perl's /s modifier.
        bool            single_line { false };
    };
    std::vector<Substitution> m_substitutions;
};

}

#endif // slic3r_FindReplace_hpp_
