#include "Slic3r/App/Wildcards.hpp"
#include "Slic3r/Biz/FileLoadingLogic.hpp"
#include "Slic3r/Biz/I18N/I18N.hpp"

#include <boost/algorithm/string.hpp>

#include <vector>

namespace Slic3r::App::Wildcards {

namespace {

/**
 * @brief Adds the upper-case variant to every pattern, e.g. "*.stl;*.STL".
 *
 * GTK file filters are case sensitive. The lower-case pattern stays first, the save dialog takes
 * the default extension from the first pattern.
 */
std::string with_upper_case_patterns(const std::string& patterns)
{
    std::vector<std::string> tokens;
    boost::split(tokens, patterns, boost::is_any_of(";"));

    std::string result;
    for (const std::string& token : tokens) {
        result += (result.empty() ? "" : ";") + token;
        const std::string upper = boost::to_upper_copy(token);
        if (upper != token) {
            result += ";" + upper;
        }
    }
    return result;
}

// Build the "All supported files|*.ext1;*.ext2;..." pattern from the canonical
// Biz-layer list.
std::string build_all_import_files_pattern()
{
    std::string globs;
    for (const std::string& ext : Biz::FileLoadingLogic::get_import_extensions()) {
        if (!globs.empty())
            globs += ";";
        globs += "*" + ext;
    }
    return "All supported files|" + with_upper_case_patterns(globs);
}

/**
 * @param description Shown in the dialog, it lists the lower-case patterns only.
 */
std::string make_wildcard(const std::string& description, const std::string& patterns)
{
    return description + "|" + with_upper_case_patterns(patterns);
}

const std::map<TypeFlag, std::string>& get_wildcard_map()
{
    // This map is to be used by GUI only (file dialogs). The list of importable files is defined
    // in Biz::FileLoadingLogic::get_import_extensions(), which is the single source of truth.
    static const std::map<TypeFlag, std::string> map = {
        {TypeFlag::GCode,          make_wildcard("G-code files (*.gcode)", "*.gcode")},
        {TypeFlag::BinaryGCode,    make_wildcard("Binary G-code files (*.bgcode)", "*.bgcode")},
        {TypeFlag::Sl1,            make_wildcard("SL1 files (*.sl1)", "*.sl1")},
        {TypeFlag::Sl1S,           make_wildcard("SL1S files (*.sl1s)", "*.sl1s")},
        {TypeFlag::Stl,            make_wildcard("STL files (*.stl)", "*.stl")},
        {TypeFlag::Obj,            make_wildcard("OBJ files (*.obj)", "*.obj")},
        {TypeFlag::Step,           make_wildcard("STEP files (*.step, *.stp)", "*.step;*.stp")},
        {TypeFlag::Project3mf,     make_wildcard("3MF files (*.3mf)", "*.3mf")},
        {TypeFlag::AllImportFiles, build_all_import_files_pattern()},
        {TypeFlag::Png,            make_wildcard("PNG files (*.png)", "*.png")},
        {TypeFlag::Svg,            make_wildcard("SVG files (*.svg)", "*.svg")},
        {TypeFlag::Zip,            make_wildcard("Zip files (*.zip)", "*.zip")},
        {TypeFlag::AllTextures,    make_wildcard("Texture files", "*.png;*.svg")},
        {TypeFlag::Certificate,    make_wildcard("Certificate files (*.crt, *.pem)", "*.crt;*.pem")},
        {TypeFlag::AllFiles,       "All files|*.*"},
        {TypeFlag::Ini,            make_wildcard("INI files (*.ini)", "*.ini")},
        {TypeFlag::Txt,            make_wildcard("Text files (*.txt)", "*.txt")},
    };
    return map;
}

/**
 * @brief The wildcard of one flag. A translated description is made when it is used, as the
 * language can change after the map above is made.
 */
std::string wildcard_of(TypeFlag flag)
{
    if (flag == TypeFlag::LegacyConfig) {
        return make_wildcard(
            // TRN Filter of the file dialog of File > Import > Import Config.
            Biz::_u8L("Configuration files (*.ini, *.gcode, *.bgcode)"),
            "*.ini;*.gcode;*.bgcode"
        );
    }
    if (flag == TypeFlag::Config) {
        return make_wildcard(
            // TRN Filter of the file dialog of File > Export > Export Config.
            Biz::_u8L("PrusaSlicer 3.0 configuration files (*.json)"),
            "*.json"
        );
    }
    const auto& map = get_wildcard_map();
    auto it         = map.find(flag);
    ASSERT(it != map.end());
    return it == map.end() ? std::string{} : it->second;
}

} // namespace

std::string generate_wildcards(TypeFlag all_flags, TypeFlag primary_flag /*= TypeFlag::None*/)
{
    std::string result_string;

    // Concatenate wildcards from map according to flags
    // First is primary
    if (primary_flag != TypeFlag::None) {
        result_string += wildcard_of(primary_flag);
        if (all_flags == TypeFlag::None) {
            return result_string;
        }
    }

    // Concatenate rest of the wildcards
    using underlying_type = std::underlying_type_t<TypeFlag>;
    for (underlying_type flag_value = 1;
         flag_value < static_cast<underlying_type>(TypeFlag::AllFlags);
         flag_value <<= 1)
    {
        TypeFlag single_flag = static_cast<TypeFlag>(flag_value);
        if (single_flag == primary_flag) {
            continue;
        }
        if ((all_flags & single_flag) != TypeFlag::None) {
            if (!result_string.empty()) {
                result_string += "|";
            }
            result_string += wildcard_of(single_flag);
        }
    }
    return result_string;
}

} // namespace Slic3r::App::Wildcards
