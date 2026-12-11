#include "Slic3r/Biz/Config/LegacyConfigImport.hpp"

#include "Legacy/LegacyMigration.hpp"
#include "Legacy/PrintConfig.hpp"
#include "Slic3r/Semver.hpp"
#include "Slic3r/Biz/Algorithms/ZipArchive.hpp"
#include "Slic3r/Biz/Format/ProjectFileConstants.hpp"
#include "Slic3r/Biz/I18N/I18N.hpp"
#include <fmt/format.h>

#include <boost/algorithm/string/join.hpp>
#include <boost/algorithm/string/classification.hpp>
#include <boost/algorithm/string/predicate.hpp>
#include <boost/algorithm/string/split.hpp>
#include <boost/algorithm/string/trim.hpp>
#include <boost/format.hpp>
#include <boost/nowide/fstream.hpp>
#include <boost/property_tree/ini_parser.hpp>
#include <boost/property_tree/ptree.hpp>

#include <algorithm>
#include <cctype>
#include <functional>
#include <stdexcept>
#include <map>
#include <memory>
#include <regex>
#include <set>
#include <sstream>
#include <string_view>
#include <unordered_map>

namespace Slic3r::Biz {

namespace {

using Kind = LegacyImportIssue::Kind;

// Records what the legacy parser did with each key / value pair of the file.
class LoadRecorder : public Slic3rLegacy::ConfigLoadObserver
{
public:
    void on_read(const std::string& key, const std::string& value) override
    {
        m_reads.push_back(key);
        if (m_values.find(key) == m_values.end())
            m_keys.push_back(key);
        // A key written twice: the later value is used, as by the parser.
        m_values[key] = value;
        m_ignored.erase(key);
        m_invalid.erase(key);
    }
    void on_ignored(const std::string& key, const std::string&) override { m_ignored.insert(key); }
    void on_invalid(const std::string& key, const std::string&) override { m_invalid.insert(key); }
    void on_composite_failed(const std::string&) override { m_composite_failed = true; }
    // The conversion of the whole config runs after each file: only its last run counts.
    void reset_composite_failed() { m_composite_failed = false; }

    // The keys in the order of their first occurrence, with their last value.
    const std::vector<std::string>& keys() const { return m_keys; }
    // Every key read so far, in order, also repeated ones (one entry per read).
    const std::vector<std::string>& reads() const { return m_reads; }
    const std::string& value(const std::string& key) const { return m_values.at(key); }
    bool ignored(const std::string& key) const { return m_ignored.count(key) > 0; }
    bool invalid(const std::string& key) const { return m_invalid.count(key) > 0; }
    const std::set<std::string>& invalid_keys() const { return m_invalid; }
    bool composite_failed() const { return m_composite_failed; }

private:
    std::vector<std::string> m_keys;
    std::vector<std::string> m_reads;
    std::unordered_map<std::string, std::string> m_values;
    std::set<std::string> m_ignored;
    std::set<std::string> m_invalid;
    bool m_composite_failed{false};
};

// Options of PrusaSlicer 2.9.7 that the legacy parser of PrusaSlicer 3.0 does not know, with
// their 2.9.7 default values (as saved by PrusaSlicer 2.9.7).
const std::map<std::string, std::string>& unknown_2_9_7_defaults()
{
    static const std::map<std::string, std::string> defaults{
        {"delay_to_reflood", "0,0"},
        {"dynamic_delay_before_profile", "disabled,disabled"},
        {"dynamic_delay_before_timeout", "50,50"},
        {"dynamic_tilt_down_profile", "disabled,disabled"},
        {"dynamic_tilt_up_profile", "disabled,disabled"},
        {"material_ow_branchingsupport_critical_angle", "45"},
        {"material_ow_branchingsupport_max_bridge_length", "5"},
        {"material_ow_branchingsupport_max_bridges_on_pillar", "2"},
        {"material_ow_branchingsupport_max_pillar_link_distance", "10"},
        {"material_ow_branchingsupport_small_pillar_diameter_percent", "50%"},
        {"material_ow_faded_layers", "10"},
        {"material_ow_pad_wall_slope", "90"},
        {"material_ow_support_critical_angle", "45"},
        {"material_ow_support_max_bridge_length", "15"},
        {"material_ow_support_max_bridges_on_pillar", "3"},
        {"material_ow_support_max_pillar_link_distance", "10"},
        {"material_ow_support_small_pillar_diameter_percent", "50%"},
        {"material_uuid", ""},
        {"printing_temperature", "nil"},
        {"tilt_down_finish_speed_slx", "layer160,layer160"},
        {"tilt_down_initial_speed_slx", "layer160,layer160"},
        {"tilt_up_finish_speed_slx", "layer160,layer160"},
        {"tilt_up_initial_speed_slx", "layer160,layer160"},
    };
    return defaults;
}

// Keys that the legacy parser of PrusaSlicer 3.0 knows, but PrusaSlicer 2.9.7 did not have. They are
// not filled with defaults, the migration sets them.
const std::set<std::string>& keys_new_in_3_0()
{
    static const std::set<std::string> keys{
        "enable_pressure_advance_during_ramming",
        "filament_change_time",
        "filament_ramming_initial_delay",
        "filament_ramming_temperature_delta",
        "first_layer_solid_infill_speed",
        "stuck_filament_detection",
    };
    return keys;
}

// Keys describing presets and their selection that are kept in the preset metadata
// (LegacyPresetMetadata): the printer model, the extruders and the names of the presets.
bool is_metadata_key(const std::string& key)
{
    static const std::set<std::string> keys{
        "filament_settings_id",
        "nozzle_diameter",
        "nozzle_high_flow",
        "print_settings_id",
        "printer_model",
        "printer_settings_id",
        "sla_material_settings_id",
        "sla_print_settings_id",
    };
    return keys.count(key) > 0;
}

// Keys describing the presets of PrusaSlicer 2.x (their compatibility, inheritance and the presets
// selected with them), not values of the configuration. They are not imported.
bool is_preset_key(const std::string& key)
{
    static const std::set<std::string> keys{
        "compatible_printers",
        "compatible_printers_condition",
        "compatible_prints",
        "compatible_prints_condition",
        "default_filament_profile",
        "default_print_profile",
        "default_sla_material_profile",
        "default_sla_print_profile",
        "inherits",
        "material_uuid",
        "physical_printer_settings_id",
    };
    return keys.count(key) > 0;
}

// A number, or a list of numbers, written exactly as PrusaSlicer 2.x writes it. The legacy parser
// reads a number from the start of each value and ignores the rest, as PrusaSlicer 2.9.7 did
// ("0.77mm" is 0.77, "1," is one value).
bool is_exact_number_value(Slic3rLegacy::ConfigOptionType type, const std::string& value)
{
    static const std::string number{R"(\s*[-+]?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?\s*)"};
    static const std::regex integer_re{R"(\s*[-+]?\d+\s*)"};
    static const std::regex float_re{number};
    static const std::regex percent_re{number + "%?\\s*"};
    static const std::regex point_re{number + "x" + number};
    const std::regex* element{nullptr};
    switch (type) {
    case Slic3rLegacy::coInt:
    case Slic3rLegacy::coInts: element = &integer_re; break;
    case Slic3rLegacy::coFloat:
    case Slic3rLegacy::coFloats: element = &float_re; break;
    case Slic3rLegacy::coPercent:
    case Slic3rLegacy::coPercents:
    case Slic3rLegacy::coFloatOrPercent:
    case Slic3rLegacy::coFloatsOrPercents: element = &percent_re; break;
    case Slic3rLegacy::coPoints: element = &point_re; break;
    default: return true;
    }
    if (value.empty() && (type & Slic3rLegacy::coVectorType) != 0)
        return true;
    std::vector<std::string> elements;
    if ((type & Slic3rLegacy::coVectorType) != 0)
        boost::split(elements, value, boost::is_any_of(","));
    else
        elements.push_back(value);
    return std::ranges::all_of(elements, [element](const std::string& item) {
        return boost::trim_copy(item) == "nil" || std::regex_match(item, *element);
    });
}

bool is_secret_key(const std::string& key)
{
    return key == "printhost_apikey" || key == "printhost_password" || key == "octoprint_apikey";
}

bool is_print_host_key(const std::string& key)
{
    static const std::set<std::string> keys{
        "host_type",
        "print_host",
        "printhost_apikey",
        "printhost_authorization_type",
        "printhost_cafile",
        "printhost_password",
        "printhost_port",
        "printhost_ssl_ignore_revoke",
        "printhost_user",
        "preset_name",
        "preset_names",
    };
    return keys.count(key) > 0;
}

// Why an option is not imported, when there is more to say than "not supported".
std::string drop_reason(const std::string& key)
{
    static const std::string not_supported{"Not supported by PrusaSlicer 3.0."};
    if (key == "post_process")
        return "External post-processing scripts are not supported by PrusaSlicer 3.0. "
               "Use G-code post-processor plugins (Lua) instead.";
    if (is_print_host_key(key))
        return "Print host settings are not imported with a configuration. "
               "Set up a physical printer in PrusaSlicer 3.0.";
    if (key == "wipe_into_infill" || key == "wipe_into_objects")
        return "PrusaSlicer 3.0 sets this option per object or part only.";
    if (key == "colorprint_heights")
        return "Obsolete: color changes are stored in the project.";
    if (key == "duplicate_distance")
        return "The spacing of arranged objects is set in the arrange dialog of PrusaSlicer 3.0.";
    if (key == "extrusion_axis")
        return "PrusaSlicer 3.0 always uses the E axis.";
    if (boost::starts_with(key, "material_ow_"))
        return "PrusaSlicer 3.0 cannot set " + key.substr(12) + " per material, only per object.";
    return not_supported;
}

// Is the value the default of the (legacy) option?
bool is_legacy_default(const std::string& key, const std::string& value)
{
    if (value == "nil")
        return true;
    if (const auto it = unknown_2_9_7_defaults().find(key); it != unknown_2_9_7_defaults().end())
        return it->second == value;

    const Slic3rLegacy::ConfigOptionDef* def = Slic3rLegacy::print_config_def.get(key);
    if (def == nullptr || !def->default_value)
        return false;
    std::unique_ptr<Slic3rLegacy::ConfigOption> parsed{def->default_value->clone()};
    if (!parsed->deserialize(value, false))
        return false;
    std::unique_ptr<Slic3rLegacy::ConfigOption> expected{def->default_value->clone()};
    if (parsed->is_vector()) {
        // One value per extruder: each one must be the default.
        auto* expected_vector = static_cast<Slic3rLegacy::ConfigOptionVectorBase*>(expected.get());
        const size_t size     = static_cast<Slic3rLegacy::ConfigOptionVectorBase*>(parsed.get())->size();
        if (size > 0 && !expected_vector->empty())
            expected_vector->resize(size, def->default_value.get());
    }
    return *parsed == *expected;
}

boost::optional<Semver> read_generator_version(std::istream& input)
{
    std::string line;
    if (!std::getline(input, line))
        return boost::none;
    for (const char* prefix : {"# generated by PrusaSlicer ", "; generated by PrusaSlicer "}) {
        if (boost::starts_with(line, prefix)) {
            std::string version = line.substr(std::string(prefix).size());
            version = version.substr(0, version.find(' '));
            return Semver::parse(version);
        }
    }
    return boost::none;
}

boost::optional<Semver> read_generator_version(const std::string& filename)
{
    boost::nowide::ifstream file(filename);
    return read_generator_version(file);
}

// Whether a configuration was written by PrusaSlicer 3.0. Its generator line decides when it has
// one (a 2.x line with keys of 3.0 is a configuration of 2.x, migrated); without one, any key that
// PrusaSlicer 2.x did not have.
bool is_written_by_3_0(const boost::optional<Semver>& generator_version, bool has_keys_new_in_3_0)
{
    return generator_version ? generator_version->maj() >= 3 : has_keys_new_in_3_0;
}

// A configuration to import: a file, or an INI text.
struct ConfigSource
{
    // The file, for messages.
    std::string name;
    std::function<Slic3rLegacy::ConfigSubstitutions(Slic3rLegacy::DynamicPrintConfig&, LoadRecorder&)> load;
    boost::optional<Semver> generator_version;
};

// The keys whose value is a print host: a URL, possibly without a scheme or with any number of
// slashes after it, as the host clients (libcurl) accept them.
bool is_host_key(const std::string& key)
{
    return key == "print_host" || key == "octoprint_host";
}

// A print host with its user information shown as "(set)": everything before the last "@", wherever
// it is ("https://user:password@host/" is "(set)@host/"). It may hide more than the user information.
std::string without_host_userinfo(const std::string& value)
{
    const std::size_t at{value.rfind('@')};
    return at == std::string::npos ? value : "(set)" + value.substr(at);
}

// A value with the user information of its URLs shown as "(set)": after each "://", the text before an
// "@" that comes before the next white space ("https://user:password@host/" is "https://(set)@host/").
// A file URL is a path, it has no user information.
std::string without_url_userinfo(std::string value)
{
    for (std::size_t from{0};;) {
        const std::size_t scheme_end{value.find("://", from)};
        if (scheme_end == std::string::npos)
            return value;
        std::size_t scheme_start{scheme_end};
        while (scheme_start > 0 && (std::isalnum(static_cast<unsigned char>(value[scheme_start - 1])) != 0
                                    || std::string_view{"+-."}.find(value[scheme_start - 1]) != std::string_view::npos))
            --scheme_start;
        const std::size_t start{scheme_end + 3};
        std::size_t end{value.find_first_of(" \t\r\n", start)};
        if (end == std::string::npos)
            end = value.size();
        const std::size_t at{std::string_view{value}.substr(start, end - start).rfind('@')};
        if (boost::algorithm::iequals(value.substr(scheme_start, scheme_end - scheme_start), std::string{"file"})
            || at == std::string_view::npos) {
            from = start;
            continue;
        }
        value.replace(start, at, "(set)");
        from = start + 5;
    }
}

std::string displayed_value(const std::string& key, const std::string& value)
{
    if (is_secret_key(key))
        return value.empty() ? std::string{} : std::string{"(set)"};
    return is_host_key(key) ? without_host_userinfo(value) : without_url_userinfo(value);
}

std::string format_seconds(double value)
{
    return (boost::format("%1%") % value).str();
}

bool is_known_enum_value(const std::string& key, const std::string& value)
{
    const Slic3rLegacy::ConfigOptionDef* def{Slic3rLegacy::print_config_def.get(key)};
    if (def == nullptr || !def->enum_def)
        return false;
    const auto& values{def->enum_def->values()};
    return std::ranges::find(values, value) != values.end();
}

// A value that the legacy parser does not read as written but rewrites before reading it, as it
// cannot be read (handle_legacy(): a value of ensure_vertical_shell_thickness of another slicer
// becomes "partial"). The report lists it as invalid.
bool is_rewritten_invalid_value(const std::string& key, const std::string& value)
{
    return key == "ensure_vertical_shell_thickness" && !is_known_enum_value(key, value) && value != "0"
        && value != "1";
}

// The options holding a template of the placeholder parser.
bool is_template_key(const std::string& key)
{
    return boost::ends_with(key, "_gcode") || key == "output_filename_format";
}

// The names a template uses that are options of PrusaSlicer 2.9.7 without a PrusaSlicer 3.0
// option (filament_load_time, ...). Names are read inside [...] and {...} only, the G-code
// around them is not parsed.
std::set<std::string> unavailable_placeholders(const std::string& key, const std::string& value)
{
    std::set<std::string> result;
    if (!is_template_key(key))
        return result;
    static const std::set<std::string> available{[] {
        std::set<std::string> keys;
        for (const Domain::PrinterTechnology technology :
             {Domain::PrinterTechnology::FFF, Domain::PrinterTechnology::SLA}) {
            const std::vector<std::string>& converted{legacy_config_keys(technology)};
            keys.insert(converted.begin(), converted.end());
        }
        return keys;
    }()};
    auto unavailable = [](const std::string& name) {
        return available.count(name) == 0
            && (Slic3rLegacy::print_config_def.has(name) || unknown_2_9_7_defaults().count(name) > 0);
    };
    static const std::regex indexed{R"(^(.+)_[0-9]+$)"};
    int depth{0};
    // The depth of {...} expressions; [option_index] is legacy syntax outside of them only.
    int brace_depth{0};
    // Inside a string literal of a {...} expression, which is not a name.
    bool in_string{false};
    std::string name;
    auto finish_name = [&] {
        std::smatch match;
        if (name.empty() || available.count(name) > 0) {
        } else if (unavailable(name)) {
            result.insert(name);
        } else if (brace_depth == 0 && std::regex_match(name, match, indexed) && unavailable(match[1].str())) {
            // The legacy syntax [option_index] for an element of a vector option.
            result.insert(match[1].str());
        }
        name.clear();
    };
    // The last character before c that is not a space, to find a regex literal after =~ or !~.
    char previous{' '};
    char before_previous{' '};
    for (std::size_t i{0}; i < value.size(); ++i) {
        const char c{value[i]};
        const bool regex_start{
            !in_string && brace_depth > 0 && c == '/' && previous == '~'
            && (before_previous == '=' || before_previous == '!')
        };
        if (!std::isspace(static_cast<unsigned char>(c))) {
            before_previous = previous;
            previous        = c;
        }
        if (regex_start) {
            // A regex literal is not parsed: its brackets are not delimiters.
            finish_name();
            for (++i; i < value.size() && value[i] != '/'; ++i)
                if (value[i] == '\\')
                    ++i;
            previous = before_previous = ' ';
            continue;
        }
        if (in_string) {
            if (c == '\\')
                ++i;
            else if (c == '"')
                in_string = false;
        } else if (c == '"' && brace_depth > 0) {
            finish_name();
            in_string = true;
        } else if (c == '[' || c == '{') {
            finish_name();
            ++depth;
            if (c == '{')
                ++brace_depth;
        } else if (c == ']' || c == '}') {
            finish_name();
            depth = std::max(depth - 1, 0);
            if (c == '}')
                brace_depth = std::max(brace_depth - 1, 0);
        } else if (depth > 0 && (std::isalnum(static_cast<unsigned char>(c)) || c == '_')) {
            name += c;
        } else {
            finish_name();
        }
    }
    finish_name();
    return result;
}

} // namespace

std::string to_string(LegacyImportIssue::Kind kind)
{
    switch (kind) {
    case Kind::Approximated: return "approximated";
    case Kind::Dropped: return "not imported";
    case Kind::Invalid: return "invalid value";
    case Kind::Check: return "check";
    }
    return {};
}

LegacyConfigImport import_legacy_config_file(const std::string& filename)
{
    return import_legacy_config_files({filename});
}

namespace {

// Imports the sources as one configuration. `technology` is the printer technology when no source
// has one.
LegacyConfigImport import_legacy_configs(
    const std::vector<ConfigSource>& sources,
    std::optional<Domain::PrinterTechnology> technology_of_none,
    const Slic3rLegacy::DynamicPrintConfig* base = nullptr,
    LegacyConfigWriters writers                  = LegacyConfigWriters::Any
)
{
    LoadRecorder recorder;
    Slic3rLegacy::DynamicPrintConfig cfg;
    if (base != nullptr)
        cfg.apply(*base);
    // A value that cannot be read keeps the value of the base, or is removed (the 2.9.7 default
    // is used then).
    const auto restore = [&cfg, base](const std::string& legacy_key) {
        if (base != nullptr && base->has(legacy_key))
            cfg.set_key_value(legacy_key, base->option(legacy_key)->clone());
        else
            cfg.erase(legacy_key);
    };
    // The default used for an unknown enum value, by the legacy key. A later file may set the key
    // again.
    std::map<std::string, std::string> substituted;
    boost::optional<Semver> generator_version;
    // The first file naming its printer technology, and the technology.
    std::string technology_file;
    std::string technology;
    // A file written by PrusaSlicer 3.0 (the configuration block of its G-code) and one by 2.x.
    std::string file_3_0;
    std::string file_2_x;
    for (const ConfigSource& source : sources) {
        const std::string& filename{source.name};
        const std::size_t first_read{recorder.reads().size()};
        recorder.reset_composite_failed();
        const Slic3rLegacy::ConfigSubstitutions substitutions{source.load(cfg, recorder)};
        // As PrusaSlicer 2.9.7, configurations of different printer technologies are not combined.
        // A file without a printer technology (a print or filament INI) is combined with any.
        const std::vector<std::string> file_reads(recorder.reads().begin() + first_read, recorder.reads().end());
        if (std::ranges::find(file_reads, "printer_technology") != file_reads.end()) {
            // The technology as parsed: an unknown spelling is the default (FFF), as in 2.9.7.
            const std::string file_technology{cfg.opt_serialize("printer_technology")};
            if (technology_file.empty()) {
                technology_file = filename;
                technology      = file_technology;
            } else if (file_technology != technology) {
                throw std::runtime_error(
                    filename + " is a configuration of an " + file_technology + " printer, " + technology_file
                    + " of an " + technology + " printer: they cannot be loaded together."
                );
            }
        }
        // A configuration written by PrusaSlicer 3.0 is not migrated from 2.x, one by 2.x is: they
        // cannot be combined.
        const boost::optional<Semver>& file_version{source.generator_version};
        const bool file_has_3_0_keys{std::ranges::any_of(
            file_reads,
            [](const std::string& key) { return keys_new_in_3_0().count(key) > 0; }
        )};
        const bool file_written_by_3_0{is_written_by_3_0(file_version, file_has_3_0_keys)};
        (file_written_by_3_0 ? file_3_0 : file_2_x) = filename;
        if (writers == LegacyConfigWriters::Only2x && !file_3_0.empty())
            throw LegacyConfigWrittenBy3_0(
                file_3_0 + " was written by PrusaSlicer 3.0, not by PrusaSlicer 2.x."
            );
        // PrusaSlicer 3.0 writes this format with a generator line only into the configuration block
        // of its FFF G-code, always with the keys it added (an SLA archive has the format without a
        // generator line). Without any of them, the generator line contradicts the keys: the
        // values could have the meaning of 2.x (to be migrated) or of 3.0 (not to be). (An import of
        // LegacyConfigWriters::Only2x refused it above, as written by PrusaSlicer 3.0.)
        if (file_version && file_version->maj() >= 3 && !file_has_3_0_keys)
            throw std::runtime_error(
                fmt::format(
                    fmt::runtime(
                        // TRN 1st {} is the name of a configuration file, 2nd {} a version of
                        // PrusaSlicer, e.g. 3.0.0.
                        _u8L("{} says in its first line that PrusaSlicer {} wrote it, but its options "
                             "are those of PrusaSlicer 2.x: it has none of the options PrusaSlicer 3.0 "
                             "writes. If PrusaSlicer 2.x wrote it, restore the version in its first line.")
                    ),
                    filename,
                    file_version->to_string()
                )
            );
        if (!file_3_0.empty() && !file_2_x.empty())
            throw std::runtime_error(
                file_3_0 + " was written by PrusaSlicer 3.0, " + file_2_x
                + " by PrusaSlicer 2.x: they cannot be loaded together."
            );
        for (std::size_t i{first_read}; i < recorder.reads().size(); ++i) {
            std::string legacy_key{recorder.reads()[i]};
            std::string legacy_value;
            Slic3rLegacy::PrintConfigDef::handle_legacy(legacy_key, legacy_value);
            substituted.erase(legacy_key);
        }
        for (const Slic3rLegacy::ConfigSubstitution& substitution : substitutions)
            if (substitution.opt_def != nullptr)
                substituted[substitution.opt_def->opt_key] =
                    substitution.new_value ? substitution.new_value->serialize() : std::string{};
        // The migration of the oldest file is used: it converts more.
        if (file_version && (!generator_version || *file_version < *generator_version))
            generator_version = file_version;
    }

    LegacyImportReport report;
    auto add_issue = [&report](
                         Kind kind,
                         const std::string& key,
                         const std::string& value,
                         std::string reason,
                         std::string new_key   = {},
                         std::string new_value = {}
                     ) {
        report.issues.push_back(LegacyImportIssue{
            kind, key, displayed_value(key, value), std::move(new_key), std::move(new_value), std::move(reason)
        });
    };

    // A value that cannot be read keeps the default.
    for (const std::string& key : recorder.invalid_keys()) {
        std::string legacy_key{key};
        std::string legacy_value{recorder.value(key)};
        Slic3rLegacy::PrintConfigDef::handle_legacy(legacy_key, legacy_value);
        restore(legacy_key);
    }
    if (base != nullptr) {
        for (const auto& [legacy_key, value] : substituted)
            restore(legacy_key);
        for (const std::string& key : recorder.keys())
            if (is_rewritten_invalid_value(key, recorder.value(key)))
                restore(legacy_key_name(key));
    }
    if (recorder.composite_failed()) {
        // The thumbnails are the only conversion of the whole config that can fail.
        recorder.on_invalid("thumbnails", {});
        restore("thumbnails");
        Slic3rLegacy::PrintConfigDef::handle_legacy_composite(cfg);
    }

    if (!cfg.has("printer_technology") && technology_of_none.has_value())
        cfg.set_key_value(
            "printer_technology",
            new Slic3rLegacy::ConfigOptionEnum<Slic3rLegacy::PrinterTechnology>(
                *technology_of_none == Domain::PrinterTechnology::SLA ? Slic3rLegacy::ptSLA : Slic3rLegacy::ptFFF
            )
        );
    if (!cfg.has("printer_technology"))
        throw std::runtime_error("Loading legacy config failed: missing or incorrect printer technology.");
    const bool is_sla{
        cfg.opt_enum<Slic3rLegacy::PrinterTechnology>("printer_technology") == Slic3rLegacy::ptSLA
    };

    // A missing key means the default of PrusaSlicer 2.9.7, as when 2.9.7 read the file.
    {
        std::vector<std::string> missing;
        for (const std::string& key : legacy_config_keys(is_sla ? Domain::PrinterTechnology::SLA : Domain::PrinterTechnology::FFF))
        {
            // brim_separation: the migration derives a missing one from elefant_foot_compensation.
            if (cfg.has(key) || keys_new_in_3_0().count(key) > 0
                || (key == "brim_separation" && !recorder.invalid(key)))
                continue;
            // A missing override (filament_retract_length, ...) is not set, not the default value.
            const Slic3rLegacy::ConfigOptionDef* def{Slic3rLegacy::print_config_def.get(key)};
            if (def != nullptr && def->nullable)
                continue;
            missing.push_back(key);
        }
        const std::unique_ptr<Slic3rLegacy::DynamicPrintConfig> defaults{
            Slic3rLegacy::DynamicPrintConfig::new_from_defaults_keys(missing)
        };
        cfg.apply(*defaults);
    }

    // External post-processing scripts are not migrated (they never run in PrusaSlicer 3.0).
    cfg.erase("post_process");

    // Values the migration below replaces, for the report.
    const bool percent_detour{
        recorder.keys().end() != std::ranges::find(recorder.keys(), "avoid_crossing_perimeters_max_detour")
        && recorder.value("avoid_crossing_perimeters_max_detour").find('%') != std::string::npos
    };

    // PrusaSlicer 3.0 writes a configuration in this format into its G-code. Its values have the
    // 3.0 meaning already, and it has keys that PrusaSlicer 2.x did not have. The files are all of
    // 3.0 or all of 2.x (checked above).
    const bool written_by_3_0{!file_3_0.empty()};
    // A number with extra text, with the value the legacy parser read (as PrusaSlicer 2.9.7 did),
    // before the migration below changes it.
    std::map<std::string, std::string> inexact_numbers;
    for (const std::string& key : recorder.keys()) {
        std::string legacy_key{key};
        std::string legacy_value{recorder.value(key)};
        Slic3rLegacy::PrintConfigDef::handle_legacy(legacy_key, legacy_value);
        if (!legacy_key.empty() && !recorder.invalid(key) && cfg.has(legacy_key)
            && !is_exact_number_value(cfg.option(legacy_key)->type(), legacy_value))
            inexact_numbers[key] = cfg.opt_serialize(legacy_key);
    }

    // The keys of PrusaSlicer 3.0 of a configuration of 2.x, whose values the migration kept, and
    // those whose values the migration derived from the options of 2.x.
    std::vector<std::string> kept_keys_of_3_0;
    std::set<std::string> derived_keys_of_3_0;
    const auto kept_of_3_0 = [&kept_keys_of_3_0](const std::string& key) {
        return std::ranges::find(kept_keys_of_3_0, key) != kept_keys_of_3_0.end();
    };

    // The migration turns a brim of a width <= 0 off.
    const bool brim_turned_off{
        !written_by_3_0 && cfg.has("brim_width") && cfg.opt_float("brim_width") <= 0.
    };

    if (!written_by_3_0) {
        // A configuration of PrusaSlicer 2.x with keys of 3.0 (its generator line is of 2.x): their
        // values are kept, the migration does not replace them with the values it derives
        // (filament_change_time from the load and unload times, ...). The keys of 3.0 are options
        // of FFF printers.
        Slic3rLegacy::DynamicPrintConfig kept;
        std::map<std::string, std::string> before_migration;
        for (const std::string& key : keys_new_in_3_0())
            if (cfg.has(key))
                before_migration[key] = cfg.opt_serialize(key);
        for (const std::string& key : recorder.keys())
            if (!is_sla && keys_new_in_3_0().count(key) > 0 && !recorder.invalid(key)
                && cfg.has(key))
                kept.set_key_value(key, cfg.option(key)->clone());
        Slic3rLegacy::handle_legacy_project_loaded(cfg, generator_version);
        for (const std::string& key : keys_new_in_3_0()) {
            const auto before = before_migration.find(key);
            if (cfg.has(key)
                && (before == before_migration.end() || before->second != cfg.opt_serialize(key)))
                derived_keys_of_3_0.insert(key);
        }
        cfg.apply(kept);
        kept_keys_of_3_0 = kept.keys();
    }

    std::set<std::string> consumed;
    LegacyConfigImport result{.config = convert_dynamic_print_config_to_new(cfg, &consumed)};
    result.metadata = extract_legacy_preset_metadata(cfg);

    for (const std::string& key : recorder.keys()) {
        const std::string& value{recorder.value(key)};
        std::string legacy_key{key};
        std::string legacy_value{value};
        Slic3rLegacy::PrintConfigDef::handle_legacy(legacy_key, legacy_value);

        if (recorder.invalid(key)) {
            if (derived_keys_of_3_0.count(key) > 0)
                add_issue(
                    Kind::Invalid, key, value,
                    "The value cannot be read, the value derived from the options of PrusaSlicer "
                    "2.x is used.",
                    key, cfg.opt_serialize(key)
                );
            else
                add_issue(
                    Kind::Invalid, key, value, "The value cannot be read, the default is used."
                );
            continue;
        }
        if (const auto it = substituted.find(legacy_key); it != substituted.end()) {
            add_issue(Kind::Invalid, key, value, "Unknown value, the default " + it->second + " is used.", legacy_key, it->second);
            continue;
        }
        if (kept_of_3_0(key)) {
            std::string reason{
                // TRN A line of the report of an imported configuration, about an option of
                // PrusaSlicer 3.0.
                _u8L("The configuration says in its first line that PrusaSlicer 2.x wrote it, but "
                     "PrusaSlicer 2.x did not have this option. The configuration is migrated from "
                     "PrusaSlicer 2.x, and this value is kept.")
            };
            if (const auto inexact = inexact_numbers.find(key); inexact != inexact_numbers.end())
                reason +=
                    " Not a number as written by PrusaSlicer 2.x. Read as " + inexact->second + ".";
            add_issue(Kind::Check, key, value, std::move(reason), key, cfg.opt_serialize(key));
            continue;
        }
        if (key == "avoid_crossing_perimeters_max_detour" && percent_detour) {
            add_issue(
                Kind::Approximated, key, value,
                "PrusaSlicer 3.0 has no detour limit in percent. 0 (no limit) is used.", key, "0"
            );
            continue;
        }
        if (key == "filament_load_time" || key == "filament_unload_time") {
            if (is_sla || is_legacy_default(key, value)) {
                report.dropped_default_keys.push_back(key);
            } else {
                // The value converted: only the migration from 2.x sets filament_change_time, a
                // configuration of PrusaSlicer 3.0 may lack it (the default of 3.0 is used then).
                const auto* fdm{std::get_if<Domain::ConfigPackFDM>(&result.config)};
                const std::string change_time{
                    fdm != nullptr ?
                        format_seconds(
                            fdm->printer.items.opt("filament_change_time").get<double>()
                        ) :
                        std::string{}
                };
                std::string reason{
                    "PrusaSlicer 3.0 has one filament change time per printer: the longest load time plus the longest unload time."
                };
                if (written_by_3_0)
                    reason =
                        "PrusaSlicer 3.0 has one filament change time per printer; in a configuration of "
                        "PrusaSlicer 3.0 it is not derived from this time.";
                else if (kept_of_3_0("filament_change_time"))
                    reason =
                        "PrusaSlicer 3.0 has one filament change time per printer; the configuration "
                        "sets it, so it is not derived from this time.";
                else if (Slic3rLegacy::is_XL_printer(cfg))
                    reason =
                        "PrusaSlicer 3.0 has one filament change time per printer; 4.5 s is used for the XL.";
                add_issue(
                    Kind::Approximated,
                    key,
                    value,
                    std::move(reason),
                    "filament_change_time",
                    change_time
                );
            }
            continue;
        }
        if (legacy_key == "first_layer_infill_speed"
            && kept_of_3_0("first_layer_solid_infill_speed")
            && !is_legacy_default(legacy_key, legacy_value)) {
            // The migration moves it to first_layer_solid_infill_speed, whose value of the file is
            // kept.
            add_issue(
                Kind::Dropped, key, value,
                "PrusaSlicer 3.0 has this speed as first_layer_solid_infill_speed, which the "
                "configuration sets as well: that value is used."
            );
            continue;
        }
        if (is_rewritten_invalid_value(key, value)) {
            // handle_legacy() replaces a value of another slicer with "partial".
            add_issue(Kind::Invalid, key, value, "Unknown value, partial is used.", key, "partial");
            continue;
        }
        if (key == "support_material_auto" && !cfg.has("support_material_auto")) {
            // Merged into support_material by the migration.
            report.imported_keys.push_back(key);
            continue;
        }
        if (is_metadata_key(key)) {
            report.imported_keys.push_back(key);
            continue;
        }
        if (is_preset_key(key)) {
            report.preset_keys.push_back(key);
            continue;
        }
        if (unknown_2_9_7_defaults().count(key) > 0) {
            // An option of PrusaSlicer 2.9.7 the legacy parser does not have.
            if (is_legacy_default(key, value))
                report.dropped_default_keys.push_back(key);
            else
                add_issue(Kind::Dropped, key, value, drop_reason(key));
            continue;
        }
        if (legacy_key.empty()) {
            add_issue(
                Kind::Dropped, key, value,
                Slic3rLegacy::PrintConfigDef::is_removed_legacy_option(key)
                    ? "Removed before PrusaSlicer 2.9, which ignored it as well."
                    : "Unknown option, PrusaSlicer 2.9.7 ignored it as well."
            );
            continue;
        }
        if (const auto inexact = inexact_numbers.find(key);
            consumed.count(legacy_key) > 0 && inexact != inexact_numbers.end()) {
            const std::string& read_value{inexact->second};
            // The option of PrusaSlicer 3.0 that holds the value read, after the 2.x migration.
            std::string new_key{legacy_key};
            if (legacy_key == "first_layer_infill_speed" && !written_by_3_0)
                new_key = "first_layer_solid_infill_speed";
            else if (legacy_key == "brim_width" && brim_turned_off)
                new_key = "brim_type";
            const std::string new_value{cfg.has(new_key) ? cfg.opt_serialize(new_key) : read_value};
            add_issue(
                Kind::Approximated, key, value,
                "Not a number as written by PrusaSlicer 2.x. Read as " + read_value
                    + ", as PrusaSlicer 2.9.7 did.",
                new_key, new_value
            );
            continue;
        }
        if (consumed.count(legacy_key) > 0) {
            report.imported_keys.push_back(key);
            if (const std::set<std::string> names{unavailable_placeholders(
                    legacy_key,
                    cfg.has(legacy_key) && cfg.option(legacy_key)->type() == Slic3rLegacy::coString
                        ? cfg.opt_string(legacy_key)
                        : value
                )}; !names.empty())
                add_issue(
                    Kind::Check, key, value,
                    "Imported, but it uses " + boost::algorithm::join(names, ", ")
                        + ", which PrusaSlicer 3.0 does not have: the G-code export fails until it is edited."
                );
            continue;
        }
        if (is_legacy_default(legacy_key, legacy_value)) {
            report.dropped_default_keys.push_back(key);
            continue;
        }
        if (recorder.ignored(key)) {
            add_issue(Kind::Dropped, key, value, "Unknown option, PrusaSlicer 2.9.7 ignored it as well.");
            continue;
        }
        add_issue(Kind::Dropped, key, value, drop_reason(legacy_key));
    }
    result.report = std::move(report);
    return result;
}

} // namespace

LegacyConfigImport
import_legacy_config_files(const std::vector<std::string>& filenames, LegacyConfigWriters writers)
{
    if (filenames.empty())
        throw std::invalid_argument("No legacy configuration file to import.");
    std::vector<ConfigSource> sources;
    for (const std::string& filename : filenames)
        sources.push_back(ConfigSource{
            filename,
            [filename](Slic3rLegacy::DynamicPrintConfig& cfg, LoadRecorder& recorder) {
                return cfg.load(filename, Slic3rLegacy::ForwardCompatibilitySubstitutionRule::Enable, &recorder);
            },
            read_generator_version(filename)
        });
    return import_legacy_configs(sources, std::nullopt, nullptr, writers);
}

LegacyConfigImport import_legacy_config_from_3mf(const std::string& filename)
{
    Algorithms::ZipArchive archive{
        Algorithms::ZipArchive::open(filename, Algorithms::ZipArchive::Mode::Read)
    };
    if (!archive.is_open())
        throw std::runtime_error(
            fmt::format(fmt::runtime(_u8L("The file {} is not a readable 3MF project.")), filename)
        );
    if (archive.locate_file(std::string{Format::ProjectFileConstants::PRUSA_PROJECT_FILEPATH}) >= 0)
        throw LegacyConfigWrittenBy3_0(
            fmt::format(
                fmt::runtime(_u8L(
                    "{} was written by PrusaSlicer 3.0, not by PrusaSlicer 2.x. Open it with File > Open."
                )),
                filename
            )
        );
    const int index{archive.locate_file("Metadata/Slic3r_PE.config")};
    mz_zip_archive_file_stat stat{};
    // An empty member has no configuration (the project loader of PrusaSlicer 2.x skips it too).
    if (index < 0 || !archive.stat_file(index, stat) || stat.m_uncomp_size == 0)
        throw std::runtime_error(
            fmt::format(
                fmt::runtime(_u8L("The project {} has no configuration of PrusaSlicer 2.x.")),
                filename
            )
        );
    std::string buffer(static_cast<std::size_t>(stat.m_uncomp_size), '\0');
    if (!archive.extract_entry_to(static_cast<mz_uint>(index), buffer.data(), buffer.size()))
        throw std::runtime_error(
            fmt::format(
                fmt::runtime(_u8L("The configuration of the project {} cannot be read.")),
                filename
            )
        );

    // Each line is "; key = value", as in the configuration block of a G-code; the first one may be
    // "; generated by PrusaSlicer <version> ...". The lines are read as PrusaSlicer 2.x reads them
    // (as the legacy project loader does), unchanged: the value is kept byte for byte after
    // "key = ", and a key written twice (projects older than 2.0) keeps its first value. Two line
    // breaks are put first: the reader never reads a line that starts at the first character of its
    // text, nor one whose line break is that first character (a member without the "; generated by"
    // line starts with a configuration line).
    std::istringstream header{buffer};
    const std::string lines{"\n\n" + buffer};
    return import_legacy_configs(
        {ConfigSource{
            filename,
            [&lines](Slic3rLegacy::DynamicPrintConfig& cfg, LoadRecorder& recorder)
            {
                Slic3rLegacy::ConfigSubstitutionContext substitutions{
                    Slic3rLegacy::ForwardCompatibilitySubstitutionRule::Enable,
                    &recorder
                };
                Slic3rLegacy::ConfigBase::
                    load_from_gcode_string_legacy(cfg, lines.c_str(), substitutions);
                return std::move(substitutions.substitutions);
            },
            read_generator_version(header)
        }},
        std::nullopt,
        nullptr,
        LegacyConfigWriters::Only2x
    );
}

LegacyConfigImport import_legacy_config_ini(const std::string& ini, Domain::PrinterTechnology technology)
{
    return import_legacy_config_ini(ini, technology, {});
}

LegacyConfigImport import_legacy_config_ini(
    const std::string& ini, Domain::PrinterTechnology technology, const std::string& base_ini
)
{
    std::optional<Slic3rLegacy::DynamicPrintConfig> base;
    if (!base_ini.empty()) {
        boost::property_tree::ptree base_tree;
        std::istringstream base_input{base_ini};
        boost::property_tree::read_ini(base_input, base_tree);
        base.emplace();
        base->load(base_tree, Slic3rLegacy::ForwardCompatibilitySubstitutionRule::Enable);
        // PrusaSlicer 3.0 has one support mode; the 2.x key support_material_auto of the preset
        // has to change it as in 2.x, so the base has the 2.x pair of keys.
        if (auto* support{base->option<Slic3rLegacy::ConfigOptionEnum<Slic3rLegacy::SupportMode>>("support_material")};
            support != nullptr)
        {
            auto* support_auto{base->option<Slic3rLegacy::ConfigOptionBool>("support_material_auto", true)};
            if (support->value == Slic3rLegacy::SupportMode::EnforcersOnly) {
                support->value      = Slic3rLegacy::SupportMode::Everywhere;
                support_auto->value = false;
            } else if (support->value == Slic3rLegacy::SupportMode::Everywhere) {
                support_auto->value = true;
            }
        }
        // PrusaSlicer 2.x had no brim type "no brim" with a width: no brim was the outer brim of
        // width 0 (the 2.9.7 default). As 2.9 does, a brim width of the preset then turns the brim
        // on, a brim type alone does not (the migration turns a brim of width 0 off).
        if (auto* brim_type{base->option<Slic3rLegacy::ConfigOptionEnum<Slic3rLegacy::BrimType>>("brim_type")};
            brim_type != nullptr && brim_type->value == Slic3rLegacy::btNoBrim)
        {
            brim_type->value = Slic3rLegacy::btOuterOnly;
            base->option<Slic3rLegacy::ConfigOptionFloat>("brim_width", true)->value = 0.;
        }
        // An extrusion width in percent is of the nozzle diameter in PrusaSlicer 3.0, of the layer
        // height in the conversion from 2.x: the base has the width the 3.0 value means.
        if (const auto* nozzle{base->option<Slic3rLegacy::ConfigOptionFloats>("nozzle_diameter")};
            nozzle != nullptr && !nozzle->empty())
        {
            for (const std::string& key : legacy_extrusion_width_keys()) {
                auto* width{base->option<Slic3rLegacy::ConfigOptionFloatOrPercent>(key)};
                if (width != nullptr && width->percent) {
                    width->value   = width->get_abs_value(nozzle->get_at(0));
                    width->percent = false;
                }
            }
        }
    }
    boost::property_tree::ptree tree;
    {
        std::istringstream input{ini};
        boost::property_tree::read_ini(input, tree);
    }
    std::istringstream input{ini};
    return import_legacy_configs(
        {ConfigSource{
            "configuration",
            [&tree](Slic3rLegacy::DynamicPrintConfig& cfg, LoadRecorder& recorder) {
                return cfg.load(tree, Slic3rLegacy::ForwardCompatibilitySubstitutionRule::Enable, &recorder);
            },
            read_generator_version(input)
        }},
        technology,
        base ? &*base : nullptr
    );
}

bool is_written_by_prusaslicer_3(const std::string& ini)
{
    std::istringstream input{ini};
    if (const boost::optional<Semver> version{read_generator_version(input)})
        return is_written_by_3_0(version, false);
    boost::property_tree::ptree tree;
    std::istringstream keys{ini};
    boost::property_tree::read_ini(keys, tree);
    return is_written_by_3_0(boost::none, std::ranges::any_of(tree, [](const auto& item) {
        return keys_new_in_3_0().count(item.first) > 0;
    }));
}

std::string legacy_displayed_value(const std::string& key, const std::string& value)
{
    return displayed_value(key, value);
}

std::string legacy_key_name(const std::string& key, const std::string& legacy_value)
{
    std::string legacy_key{key};
    std::string value{legacy_value};
    Slic3rLegacy::PrintConfigDef::handle_legacy(legacy_key, value);
    return legacy_key;
}

bool is_legacy_config_file(const std::string& filename)
{
    boost::nowide::ifstream file(filename, std::ios::binary);
    if (!file)
        throw std::runtime_error("Cannot open " + filename);
    char c{};
    // Skip a UTF-8 byte order mark and white space: a JSON configuration starts with an object.
    while (file.get(c)) {
        if (c == '\xEF' || c == '\xBB' || c == '\xBF' || std::isspace(static_cast<unsigned char>(c)))
            continue;
        return c != '{';
    }
    return true;
}

std::string format_legacy_import_report(const LegacyImportReport& report)
{
    std::string result;
    for (const LegacyImportIssue& issue : report.issues) {
        result += to_string(issue.kind) + ": " + issue.key + " = " + issue.original_value;
        if (!issue.new_key.empty())
            result += " -> " + issue.new_key + " = " + issue.new_value;
        result += ". " + issue.reason + "\n";
    }
    return result;
}

} // namespace Slic3r::Biz
