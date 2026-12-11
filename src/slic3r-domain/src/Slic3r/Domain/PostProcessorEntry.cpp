#include "Slic3r/Domain/PostProcessorEntry.hpp"

#include "Slic3r/Semver.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>

namespace Slic3r::Domain {

namespace {

using nlohmann::json;
using nlohmann::ordered_json;

// Letters, digits, '_' and '-'.
bool is_id_char(const char c)
{
    return (c >= 'a' && c <= 'z')
        || (c >= 'A' && c <= 'Z')
        || (c >= '0' && c <= '9')
        || c == '_'
        || c == '-';
}

bool is_digit(const char c)
{
    return c >= '0' && c <= '9';
}

// A numeric identifier of a semantic version: digits without a leading zero.
bool is_numeric_identifier(std::string_view identifier)
{
    return !identifier.empty()
        && std::all_of(identifier.begin(), identifier.end(), is_digit)
        && (identifier.size() == 1 || identifier.front() != '0');
}

// Dot-separated non-empty identifiers of letters, digits and '-'. Numeric identifiers of a
// pre-release have no leading zero.
bool is_valid_identifiers(std::string_view identifiers, const bool numeric_without_leading_zero)
{
    while (true) {
        const size_t dot{identifiers.find('.')};
        const std::string_view identifier{identifiers.substr(0, dot)};
        if (identifier.empty()) {
            return false;
        }
        for (const char c : identifier) {
            if (!is_digit(c) && !(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') && c != '-') {
                return false;
            }
        }
        if (numeric_without_leading_zero
            && std::all_of(identifier.begin(), identifier.end(), is_digit)
            && !is_numeric_identifier(identifier))
        {
            return false;
        }
        if (dot == std::string_view::npos) {
            return true;
        }
        identifiers.remove_prefix(dot + 1);
    }
}

// The complete string is a semantic version 2.0.0: MAJOR.MINOR.PATCH, an optional pre-release
// and optional build metadata. Semver::parse() accepts more for the compatibility of manifests.
bool is_valid_semantic_version(std::string_view version)
{
    const size_t plus{version.find('+')};
    if (plus != std::string_view::npos) {
        if (!is_valid_identifiers(version.substr(plus + 1), false)) {
            return false;
        }
        version = version.substr(0, plus);
    }
    const size_t minus{version.find('-')};
    if (minus != std::string_view::npos) {
        if (!is_valid_identifiers(version.substr(minus + 1), true)) {
            return false;
        }
        version = version.substr(0, minus);
    }
    for (int part = 0; part < 3; ++part) {
        const size_t dot{version.find('.')};
        if ((part < 2) == (dot == std::string_view::npos)) {
            return false;
        }
        if (!is_numeric_identifier(version.substr(0, dot))) {
            return false;
        }
        version = dot == std::string_view::npos ? std::string_view{} : version.substr(dot + 1);
    }
    return true;
}

// Non-empty components of id characters separated by dots, at least two of them.
bool is_valid_plugin_id(std::string_view id)
{
    if (id.find('.') == std::string_view::npos) {
        return false;
    }
    bool component_empty{true};
    for (const char c : id) {
        if (c == '.') {
            if (component_empty) {
                return false;
            }
            component_empty = true;
        } else if (is_id_char(c)) {
            component_empty = false;
        } else {
            return false;
        }
    }
    return !component_empty;
}

tl::expected<PostProcessorParamValue, std::string> param_value(const json& value)
{
    if (value.is_boolean()) {
        return value.get<bool>();
    }
    if (value.is_number_integer()) {
        // Signed or unsigned 64 bit.
        if (value.is_number_unsigned()) {
            const auto number{value.get<std::uint64_t>()};
            if (number > std::uint64_t(std::numeric_limits<int>::max())) {
                return tl::unexpected{std::string{"is out of the integer range"}};
            }
            return int(number);
        }
        const auto number{value.get<std::int64_t>()};
        if (number < std::numeric_limits<int>::min() || number > std::numeric_limits<int>::max()) {
            return tl::unexpected{std::string{"is out of the integer range"}};
        }
        return int(number);
    }
    if (value.is_number_float()) {
        return value.get<double>();
    }
    if (value.is_string()) {
        return value.get<std::string>();
    }
    return tl::unexpected{std::string{"is not a boolean, a number or a string"}};
}

// Well-formed UTF-8 (RFC 3629): no overlong form, no surrogate, nothing above U+10FFFF.
bool is_valid_utf8(const std::string_view text)
{
    std::size_t i{0};
    while (i < text.size()) {
        const auto byte = [&text](const std::size_t at)
        { return static_cast<unsigned char>(text[at]); };
        const unsigned char lead{byte(i)};
        std::size_t length{0};
        unsigned char min_second{0x80};
        unsigned char max_second{0xBF};
        if (lead < 0x80) {
            ++i;
            continue;
        } else if (lead >= 0xC2 && lead <= 0xDF) {
            length = 2;
        } else if (lead >= 0xE0 && lead <= 0xEF) {
            length     = 3;
            min_second = lead == 0xE0 ? 0xA0 : 0x80;
            max_second = lead == 0xED ? 0x9F : 0xBF;
        } else if (lead >= 0xF0 && lead <= 0xF4) {
            length     = 4;
            min_second = lead == 0xF0 ? 0x90 : 0x80;
            max_second = lead == 0xF4 ? 0x8F : 0xBF;
        } else {
            return false;
        }
        if (i + length > text.size() || byte(i + 1) < min_second || byte(i + 1) > max_second) {
            return false;
        }
        for (std::size_t k{2}; k < length; ++k) {
            if (byte(i + k) < 0x80 || byte(i + k) > 0xBF) {
                return false;
            }
        }
        i += length;
    }
    return true;
}

// The JSON parser ends the input at a null character, the text after it would be ignored.
bool has_null_character(const std::string_view text)
{
    return text.find('\0') != std::string_view::npos;
}

// An entry which is a JSON object with "enabled": false, whatever its other keys.
} // namespace

bool is_disabled_post_processor_entry(const std::string_view text)
{
    if (has_null_character(text)) {
        return false;
    }
    const json root = json::parse(text, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        return false;
    }
    const auto enabled_it{root.find("enabled")};
    return enabled_it != root.end() && enabled_it->is_boolean() && !enabled_it->get<bool>();
}

std::optional<std::string>
post_processor_param_problem(const std::string_view name, const PostProcessorParamValue& value)
{
    if (name.empty()) {
        return std::string{"A parameter has an empty name."};
    }
    if (!is_valid_utf8(name)) {
        return std::string{"The name of a parameter is not valid UTF-8."};
    }
    if (const std::string* text{std::get_if<std::string>(&value)}; text && !is_valid_utf8(*text)) {
        return "The parameter \"" + std::string{name} + "\" is not valid UTF-8.";
    }
    if (const double* number{std::get_if<double>(&value)}; number && !std::isfinite(*number)) {
        return "The parameter \"" + std::string{name} + "\" is not a finite number.";
    }
    return std::nullopt;
}

tl::expected<std::string, std::string> edit_post_processor_entry(
    const std::string_view text,
    const std::function<void(PostProcessorEntry&)>& edit
)
{
    tl::expected<PostProcessorEntry, std::string> entry{PostProcessorEntry::parse(text)};
    if (!entry) {
        return tl::unexpected{std::move(entry.error())};
    }
    edit(*entry);
    if (tl::expected<void, std::string> valid{entry->validate()}; !valid) {
        return tl::unexpected{std::move(valid.error())};
    }
    ordered_json result = ordered_json::parse(entry->serialize());
    // The keys a newer version wrote, in their order.
    const ordered_json original = ordered_json::parse(text);
    for (const auto& [key, value] : original.items()) {
        if (!result.contains(key)) {
            result[key] = value;
        }
    }
    return result.dump(-1, ' ', false, ordered_json::error_handler_t::replace);
}

std::string_view config_key(const PostProcessorList list)
{
    switch (list) {
    case PostProcessorList::Print:
        return "print_post_processors";
    case PostProcessorList::Printer:
        return "printer_post_processors";
    }
    return {};
}

std::string_view PostProcessorEntry::bundle_id() const
{
    const std::string_view id{plugin};
    const size_t dot{id.rfind('.')};
    return dot == std::string_view::npos ? std::string_view{} : id.substr(0, dot);
}

tl::expected<void, std::string> PostProcessorEntry::validate() const
{
    if (!is_valid_plugin_id(plugin)) {
        return tl::unexpected{
            "\"plugin\" is not a post-processor id of the form <bundle id>.<plugin id>: \""
            + plugin
            + "\""
        };
    }
    if (!is_valid_semantic_version(version) || !Semver::parse(version)) {
        return tl::unexpected{"\"version\" is not a version: \"" + version + "\""};
    }
    for (const auto& [name, value] : params) {
        if (std::optional<std::string> problem{post_processor_param_problem(name, value)}) {
            return tl::unexpected{std::move(*problem)};
        }
    }
    return {};
}

tl::expected<PostProcessorEntry, std::string> PostProcessorEntry::parse(const std::string_view text)
{
    if (has_null_character(text)) {
        return tl::unexpected{std::string{"The entry contains a null character."}};
    }
    const json root = json::parse(text, nullptr, false);
    if (root.is_discarded()) {
        return tl::unexpected{std::string{"The entry is not valid JSON."}};
    }
    if (!root.is_object()) {
        return tl::unexpected{std::string{"The entry is not a JSON object."}};
    }

    PostProcessorEntry entry;

    const auto plugin_it{root.find("plugin")};
    if (plugin_it == root.end() || !plugin_it->is_string()) {
        return tl::unexpected{std::string{"\"plugin\" is missing or not a string."}};
    }
    entry.plugin = plugin_it->get<std::string>();

    const auto version_it{root.find("version")};
    if (version_it == root.end() || !version_it->is_string()) {
        return tl::unexpected{std::string{"\"version\" is missing or not a string."}};
    }
    entry.version = version_it->get<std::string>();

    if (const auto enabled_it{root.find("enabled")}; enabled_it != root.end()) {
        if (!enabled_it->is_boolean()) {
            return tl::unexpected{std::string{"\"enabled\" is not a boolean."}};
        }
        entry.enabled = enabled_it->get<bool>();
    }

    if (const auto params_it{root.find("params")}; params_it != root.end()) {
        if (!params_it->is_object()) {
            return tl::unexpected{std::string{"\"params\" is not a JSON object."}};
        }
        for (const auto& [name, value] : params_it->items()) {
            tl::expected<PostProcessorParamValue, std::string> parsed{param_value(value)};
            if (!parsed) {
                return tl::unexpected{"The parameter \"" + name + "\" " + parsed.error() + "."};
            }
            entry.params.emplace(name, std::move(*parsed));
        }
    }

    if (tl::expected<void, std::string> valid{entry.validate()}; !valid) {
        return tl::unexpected{std::move(valid.error())};
    }
    return entry;
}

std::string PostProcessorEntry::serialize() const
{
    ordered_json params_json = ordered_json::object();
    for (const auto& [name, value] : params) {
        std::visit([&](const auto& v) { params_json[name] = v; }, value);
    }
    ordered_json root = ordered_json::object();
    root["plugin"]    = plugin;
    root["version"]   = version;
    root["enabled"]   = enabled;
    root["params"]    = std::move(params_json);
    // Never throws: a text which is not UTF-8 is replaced, validate() reports it.
    return root.dump(-1, ' ', false, ordered_json::error_handler_t::replace);
}

tl::expected<PostProcessorShorthand, std::string>
PostProcessorShorthand::parse(const std::string_view text)
{
    const size_t at{text.find('@')};
    PostProcessorShorthand shorthand;
    shorthand.plugin = std::string{text.substr(0, at)};
    if (!is_valid_plugin_id(shorthand.plugin)) {
        return tl::unexpected{
            "\"" + std::string{text}
            + "\" is neither a JSON entry nor a post-processor id of the form "
              "<bundle id>.<plugin id>[@<version>]."
        };
    }
    if (at != std::string_view::npos) {
        const std::string version{text.substr(at + 1)};
        if (!is_valid_semantic_version(version) || !Semver::parse(version)) {
            return tl::unexpected{
                "\"" + version + "\" is not a version of the form MAJOR.MINOR.PATCH."
            };
        }
        shorthand.version = version;
    }
    return shorthand;
}

PostProcessorEntry PostProcessorShorthand::entry(std::string bundle_version) const
{
    PostProcessorEntry result;
    result.plugin  = plugin;
    result.version = version.value_or(std::move(bundle_version));
    return result;
}

bool is_post_processor_json_text(const std::string_view text)
{
    const size_t first{text.find_first_not_of(" \t\r\n")};
    return first != std::string_view::npos && text[first] == '{';
}

PostProcessorChain chain_post_processor_entries(
    const std::vector<std::string>& print_list,
    const std::vector<std::string>& printer_list
)
{
    PostProcessorChain chain;
    const auto add_list =
        [&chain](const PostProcessorList list, const std::vector<std::string>& values)
    {
        for (std::size_t index{0}; index < values.size(); ++index) {
            const PostProcessorEntryRef ref{list, index};
            tl::expected<PostProcessorEntry, std::string> entry{
                PostProcessorEntry::parse(values[index])
            };
            if (!entry) {
                // A disabled entry never runs, whatever is wrong with it.
                if (is_disabled_post_processor_entry(values[index])) {
                    continue;
                }
                chain.invalid.push_back(InvalidPostProcessorEntry{ref, std::move(entry.error())});
            } else if (entry->enabled) {
                chain.entries.push_back(ChainedPostProcessorEntry{ref, std::move(*entry)});
            }
        }
    };
    add_list(PostProcessorList::Print, print_list);
    add_list(PostProcessorList::Printer, printer_list);
    return chain;
}

} // namespace Slic3r::Domain
