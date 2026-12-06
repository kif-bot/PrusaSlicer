#include "Slic3r/Biz/Config/HwConfigJson.hpp"
#include <fmt/ranges.h>
#include <algorithm>
#include <cstdint>
#include <tl/expected.hpp>
#include <variant>
#include "Slic3r/Biz/JsonValueJson.hpp"
#include "Slic3r/Biz/Config/FeatureStructurizer.hpp"
#include "Slic3r/Biz/Config/ConfigJson.hpp"
#include "Slic3r/Biz/Algorithms/StringUtils.hpp"
#include "Slic3r/Domain/Preset/HwConfig.hpp"
#include "Slic3r/Domain/Preset/Types.hpp"
#include "fmt/format.h"
#include "nlohmann/json.hpp"
#include "magic_enum/magic_enum.hpp"

using nlohmann::ordered_json;
using Slic3r::Domain::Preset::HwFeederConfig;
using Slic3r::Domain::Preset::HwFeederConfigs;
using Slic3r::Domain::Preset::HwMaterialConfigs;
using Slic3r::Domain::Preset::HwToolConfig;
using Slic3r::Domain::Preset::HwToolConfigs;
using Slic3r::Domain::Preset::MaterialConfig;

namespace Slic3r::Domain::Preset {
void to_json(ordered_json& j, const HwToolConfig& v);
void from_json(const ordered_json& j, HwToolConfig& v);
void to_json(ordered_json& j, const HwFeederConfig& v);
void from_json(const ordered_json& j, HwFeederConfig& v);
void to_json(ordered_json& j, const MaterialConfig& v);
void from_json(const ordered_json& j, MaterialConfig& v);
} // namespace Slic3r::Domain::Preset

namespace Slic3r::Biz::Config {
template <>
tl::expected<void, std::string> is_valid<HwToolConfig>(const ordered_json& json_value);
template <>
tl::expected<void, std::string> is_valid<HwFeederConfig>(const ordered_json& json_value);
template <>
tl::expected<void, std::string> is_valid<MaterialConfig>(const ordered_json& json_value);
} // namespace Slic3r::Biz::Config

namespace {
using PartiallyParsedToolConfigs     = std::map<std::string, HwToolConfig>;
using PartiallyParsedFeederConfigs   = std::map<std::string, HwFeederConfig>;
using PartiallyParsedMaterialConfigs = std::map<std::string, MaterialConfig>;

using Slic3r::Domain::Preset::Address;
using Slic3r::Domain::Preset::to_address;

/**
 * @brief Converts an address counted from 1 to the one counted from 0.
 */
tl::expected<Address, std::string> address_counted_from_zero(const Address& address)
{
    Address ret;
    for (const auto component : address) {
        if (component == 0) {
            return tl::unexpected{std::string{"A component counted from 1 is 0."}};
        }
        ret.push_back(component - 1);
    }
    return ret;
}

std::string to_string(const Address& v)
{
    return fmt::to_string(
        fmt::join(v | std::views::transform([](auto slot) { return int(slot); }), ".")
    );
}
} // namespace

NLOHMANN_JSON_NAMESPACE_BEGIN

using Slic3r::Domain::Preset::HwFeederConfig;
using Slic3r::Domain::Preset::HwFeederConfigs;
using Slic3r::Domain::Preset::HwMaterialConfigs;
using Slic3r::Domain::Preset::MaterialConfig;

template <>
struct adl_serializer<PartiallyParsedFeederConfigs>
{
    static void from_json(const ordered_json& j, PartiallyParsedFeederConfigs& v)
    {
        v.clear();
        for (const auto& [key, value] : j.items()) {
            if (value.contains("feeder"))
                v.insert({key, value.get<HwFeederConfig>()});
        }
    }
};

template <>
struct adl_serializer<PartiallyParsedToolConfigs>
{
    static void from_json(const ordered_json& j, PartiallyParsedToolConfigs& v)
    {
        v.clear();
        for (const auto& [key, value] : j.items()) {
            if (!value.contains("type"))
                continue;
            v.insert({key, value.get<HwToolConfig>()});
        }
    }
};

NLOHMANN_JSON_NAMESPACE_END

namespace {

const std::string PRINTER_TOOL_TYPE = "print_head";

struct KeyDesc
{
    std::string key;
    std::optional<std::string> json_key;
};

// This is a list of keys stored as features in material
// which should be moved level up from features into material
// when serializing into json
const KeyDesc MATERIAL_KEYS_TO_EXTRACT[] = {
    {"material_uuid"},
    {"material_color"},
};

template <typename E>
std::string enum_to_json(E val)
{
    return Slic3r::Biz::Algorithms::to_lower_ascii(magic_enum::enum_name(val));
}

template <typename E>
std::optional<E> enum_from_json(std::string_view val)
{
    return magic_enum::enum_cast<E>(val, magic_enum::case_insensitive);
}

template <typename E>
bool contains_enum(std::string_view val)
{
    return magic_enum::enum_contains<E>(val, magic_enum::case_insensitive);
}

} // namespace

namespace Slic3r::Domain::Preset {

void to_json(ordered_json& j, const HwToolConfig& v)
{
    j = ordered_json{
        {"type", PRINTER_TOOL_TYPE},
        {"id", v.id},
        {"name", v.name},
        {"features", v.features}
    };
}

void from_json(const ordered_json& j, HwToolConfig& v)
{
    j.at("id").get_to(v.id);
    j.at("name").get_to(v.name);
    j.at("features").get_to(v.features);
}

void to_json(ordered_json& j, const HwModel& v)
{
    j = ordered_json{{"base_model", v.base_model}, {"model", v.model}};
}

void from_json(const ordered_json& j, HwModel& v)
{
    j.at("base_model").get_to(v.base_model);
    j.at("model").get_to(v.model);
}

void to_json(ordered_json& j, const HwFeederConfig& v)
{
    j = ordered_json{
        {"id", v.id},
        {"slot_count", v.slot_count},
        {"type", enum_to_json(v.type)},
        {"model", v.model.model},
        {"base_model", v.model.base_model},
        {"features", v.features}
    };
}

void from_json(const ordered_json& j, HwFeederConfig& v)
{
    j.at("id").get_to(v.id);
    j.at("slot_count").get_to(v.slot_count);
    v.type = enum_from_json<FeederType>(j.at("type").get<std::string>()).value();
    j.get_to(v.model);
    j.at("features").get_to(v.features);
}

void to_json(ordered_json& j, const MaterialConfig& v)
{
    j["id"] = v.id;
    if (v.type)
        j["type"] = v.type.value();
    j["features"] = v.features;
}

void from_json(const ordered_json& j, MaterialConfig& v)
{
    j.at("id").get_to(v.id);
    if (j.contains("type"))
        j.at("type").get_to(v.type);
    j.at("features").get_to(v.features);
}

void to_json(ordered_json& j, const HwSheetConfig& v)
{
    j = ordered_json{
        {"id", v.id},
        {"name", v.name},
        {"type", v.type},
        {"features", v.features},
    };
}

void from_json(const ordered_json& j, HwSheetConfig& v)
{
    j.at("id").get_to(v.id);
    j.at("name").get_to(v.name);
    j.at("type").get_to(v.type);
    j.at("features").get_to(v.features);
}

constexpr const char* MATERIAL_STRUCTURE_PREFIX  = "package.material.";
constexpr const char* MATERIAL_STRUCTURE_KEY     = "material_package_instance";
constexpr const char* MATERIAL_STRUCTURE_OLD_KEY = "material";

void tools_to_json(
    ordered_json& j,
    const HwToolConfigs& tools,
    const HwFeederConfigs& feeders,
    const HwMaterialConfigs& materials
)
{
    for (size_t i = 0, n = tools.size(); i < n; ++i) {
        ordered_json ji = tools[i];
        // shift by +1
        j[std::to_string(i)] = ji;
    }

    for (const auto& [k, v] : feeders) {
        std::string key = to_string(k);
        if (!j.contains(key)) {
            j[key] = ordered_json{};
        }
        auto& ji     = j[key];
        ji["feeder"] = v;
    }

    for (const auto& [k, v] : materials) {
        MaterialConfig mat = v;

        Biz::Config::remove_structurize_features(mat.features);
        // shift by +1
        std::string key = to_string(k);
        if (!j.contains(key)) {
            j[key] = ordered_json{};
        }
        auto& ji = j[key];
        // decompose material
        ji["slicer_material"] = mat;
        ji[MATERIAL_STRUCTURE_KEY] =
            Biz::Config::features_to_structure(v.features, MATERIAL_STRUCTURE_PREFIX);
    }
}

struct ToolsNodeLoadedResult
{
    PartiallyParsedToolConfigs tools;
    PartiallyParsedFeederConfigs feeders;
    PartiallyParsedMaterialConfigs materials;
};

tl::expected<ToolsNodeLoadedResult, std::string> parse_tools(const ordered_json& json)
{
    ToolsNodeLoadedResult ret;
    for (const auto& [k, v] : json.items()) {
        bool parsed = false;
        if (v.contains("type")) {
            // read tool definition
            if (const auto valid{Biz::Config::is_valid<HwToolConfig>(v)}; !valid) {
                return tl::unexpected{fmt::format("Invalid tool \"{}\": {}", k, valid.error())};
            }
            ret.tools.insert({k, v.get<HwToolConfig>()});
            parsed = true;
        }
        if (v.contains("feeder")) {
            // read feeder definition
            if (const auto valid{Biz::Config::is_valid<HwFeederConfig>(v.at("feeder"))}; !valid) {
                return tl::unexpected{fmt::format("Invalid feeder \"{}\": {}", k, valid.error())};
            }
            ret.feeders.insert({k, v.at("feeder").get<HwFeederConfig>()});
            parsed = true;
        }

        // compose material
        if (v.contains(MATERIAL_STRUCTURE_OLD_KEY)
            || v.contains(MATERIAL_STRUCTURE_KEY)
            || v.contains("slicer_material"))
        {
            MaterialConfig mat;
            if (v.contains("slicer_material")) {
                const auto& mat_node = v.at("slicer_material");
                if (const auto valid{Biz::Config::is_valid<MaterialConfig>(mat_node)}; !valid) {
                    return tl::unexpected{
                        fmt::format("Invalid material \"{}\": {}", k, valid.error())
                    };
                }
                // read material definition
                mat = mat_node.get<MaterialConfig>();
            }
            for (const char* structure_key : {MATERIAL_STRUCTURE_KEY, MATERIAL_STRUCTURE_OLD_KEY}) {
                if (v.contains(structure_key) && !v.at(structure_key).is_object()) {
                    return tl::unexpected{fmt::format(
                        "Invalid material \"{}\": '{}' is not an object",
                        k,
                        structure_key
                    )};
                }
            }
            if (v.contains(MATERIAL_STRUCTURE_KEY)) {
                const auto& matdb_node = v.at(MATERIAL_STRUCTURE_KEY);
                mat.features.merge(
                    Biz::Config::structure_to_features(
                        matdb_node.get<JsonValue>(),
                        MATERIAL_STRUCTURE_PREFIX
                    )
                );
            } else if (v.contains(MATERIAL_STRUCTURE_OLD_KEY)) {
                const auto& matdb_node = v.at(MATERIAL_STRUCTURE_OLD_KEY);
                mat.features.merge(
                    Biz::Config::structure_to_features(matdb_node.get<JsonValue>(), "")
                );
            }
            ret.materials.insert({k, mat});
            parsed = true;
        }

        if (!parsed)
            return tl::unexpected(fmt::format("Invalid tools config item with key \"{}\"", k));
    }
    return ret;
}

void to_json(ordered_json& j, const HwPrinterConfig& v)
{
    ordered_json tools;
    tools_to_json(tools, v.tools, v.feeders, v.materials);

    j = ordered_json{
        {"config_id", v.id},
        {"printer_id", v.printer_id},
        {"vendor_id", v.vendor_id},
        {"repo_id", v.repo_id},
        {"repo_version", v.repo_version},
        {"config_name", v.name},
        {"config_short_name", v.name},
        {"technology", enum_to_json(v.technology)},
        {"model", v.model.model},
        {"base_model", v.model.base_model},
        {"tool_count", v.tool_count},
        {"features", v.features},
        {"tools", tools},
        {"sheet", v.sheet},
    };

    if (v.template_id.has_value())
        j["template_id"] = v.template_id.value();
    if (v.legacy_printer_model.has_value())
        j["legacy_printer_model"] = v.legacy_printer_model.value();
    if (v.visual.bed_model.has_value())
        j["bed_model"] = v.visual.bed_model.value();
    if (v.visual.bed_texture.has_value())
        j["bed_texture"] = v.visual.bed_texture.value();
    if (v.visual.thumbnail.has_value())
        j["thumbnail"] = v.visual.thumbnail.value();
}

} // namespace Slic3r::Domain::Preset

namespace Slic3r::Biz::Config {

using Domain::PrinterTechnology;
using Domain::Preset::FeatureValue;
using Domain::Preset::FeatureValueMap;
using Domain::Preset::FeederType;
using Domain::Preset::HwFeederConfig;
using Domain::Preset::HwFeederConfigs;
using Domain::Preset::HwMaterialConfigs;
using Domain::Preset::HwModel;
using Domain::Preset::HwPrinterConfig;
using Domain::Preset::HwSheetConfig;
using Domain::Preset::HwToolConfig;
using Domain::Preset::HwToolConfigs;
using Domain::Preset::MaterialConfig;

template <>
tl::expected<void, std::string> is_valid<HwPrinterConfig>(const nlohmann::ordered_json& json_value)
{
    for (const auto& key : std::vector<std::string>{
             "config_id",
             "printer_id",
             "vendor_id",
             "repo_id",
             "repo_version",
             "config_name",
             "technology",
             "model",
             "base_model",
             "tool_count",
             "features",
             "tools",
             "sheet",
         })
    {
        if (!json_value.contains(key)) {
            return tl::unexpected{"'" + key + "' not present!"};
        }
    }
    return tl::expected<void, std::string>{};
}

template <>
tl::expected<void, std::string> is_valid<HwModel>(const nlohmann::ordered_json& json_value)
{
    if (!json_value.contains("base_model")) {
        return tl::unexpected{"'base_model' not present!"};
    }
    if (!json_value.at("base_model").is_string()) {
        return tl::unexpected{"'base_model' must be string!"};
    }
    if (!json_value.contains("model")) {
        return tl::unexpected{"'model' not present!"};
    }
    if (!json_value.at("model").is_string()) {
        return tl::unexpected{"'model' must be string!"};
    }
    return tl::expected<void, std::string>{};
}

template <>
tl::expected<void, std::string> is_valid<uint8_t>(const nlohmann::ordered_json& json_value)
{
    if (!json_value.is_number_unsigned()) {
        return tl::unexpected{"Value must be an unsigned number!"};
    }
    if (json_value.get<std::size_t>() > std::numeric_limits<uint8_t>::max()) {
        return tl::unexpected{"Value does not fit to uint8_t!"};
    }
    return tl::expected<void, std::string>{};
}

template <>
tl::expected<void, std::string> is_valid<FeatureValue>(const nlohmann::ordered_json& json_value)
{
    if (!json_value.is_boolean() && !json_value.is_number() && !json_value.is_string()) {
        return tl::unexpected{"Feature must be boolean, number or string!"};
    }
    return tl::expected<void, std::string>{};
}

template <>
tl::expected<void, std::string> is_valid<HwToolConfig>(const nlohmann::ordered_json& json_value)
{
    if (!json_value.contains("id")) {
        return tl::unexpected{"'id' not present!"};
    }

    if (!json_value.at("id").is_string()) {
        return tl::unexpected{"'id' is not a string!"};
    }
    if (!json_value.contains("features")) {
        return tl::unexpected{"'features' are not present"};
    }
    if (!json_value.contains("type")) {
        return tl::unexpected{"'type' is not present"};
    }
    if (json_value.at("type").get<std::string>() != PRINTER_TOOL_TYPE) {
        return tl::unexpected{"'type' has not expected value"};
    }
    const auto features_valid{is_valid_map<FeatureValueMap>(json_value.at("features"))};
    if (!features_valid) {
        return features_valid;
    }

    return tl::expected<void, std::string>{};
}

template <>
tl::expected<void, std::string> is_valid<HwFeederConfig>(const nlohmann::ordered_json& json_value)
{
    if (!json_value.contains("id")) {
        return tl::unexpected{"'id' not present!"};
    }

    if (!json_value.at("id").is_string()) {
        return tl::unexpected{"'id' is not a string!"};
    }

    if (!json_value.contains("type")) {
        return tl::unexpected{"'type' not present"};
    }
    if (!json_value.at("type").is_string()) {
        return tl::unexpected{"'type' is not a string!"};
    }

    const std::string enum_value{json_value.at("type").get<std::string>()};
    if (!contains_enum<FeederType>(enum_value)) {
        return tl::unexpected{"'" + enum_value + "' is not a valid enum value"};
    };

    if (!json_value.contains("model")) {
        return tl::unexpected{"'model' not present"};
    }
    const auto model_valid{is_valid<HwModel>(json_value)};
    if (!model_valid) {
        return model_valid;
    }
    if (!json_value.contains("slot_count")) {
        return tl::unexpected{"'slot_count' not present"};
    }
    if (!json_value.at("slot_count").is_number_unsigned()) {
        return tl::unexpected{"'slot_count' is not an unsigned number"};
    }
    // Checked before from_json() narrows it to the slot count.
    const std::uint64_t slot_count{json_value.at("slot_count").get<std::uint64_t>()};
    if (slot_count < 1 || slot_count > Domain::Preset::MAX_FEEDER_SLOT_COUNT) {
        return tl::unexpected{fmt::format(
            "'slot_count' {} is not from 1 to {}",
            slot_count,
            Domain::Preset::MAX_FEEDER_SLOT_COUNT
        )};
    }

    if (!json_value.contains("features")) {
        return tl::unexpected{"'features' are not present"};
    }
    const auto features_valid{is_valid_map<FeatureValueMap>(json_value.at("features"))};
    if (!features_valid) {
        return features_valid;
    }

    return tl::expected<void, std::string>{};
}

template <>
tl::expected<void, std::string> is_valid<MaterialConfig>(const nlohmann::ordered_json& json_value)
{
    if (!json_value.contains("features")) {
        return tl::unexpected{"'features' are not present"};
    }
    const auto features_valid{is_valid_map<FeatureValueMap>(json_value.at("features"))};
    if (!features_valid) {
        return features_valid;
    }

    return tl::expected<void, std::string>{};
}

template <>
tl::expected<void, std::string> is_valid<HwSheetConfig>(const nlohmann::ordered_json& json_value)
{
    for (const auto& key : {"id", "name", "type", "features"}) {
        if (!json_value.contains(key)) {
            return tl::unexpected{fmt::format("'{}' not present", key)};
        }
    }
    const auto features_valid{is_valid_map<FeatureValueMap>(json_value.at("features"))};
    if (!features_valid) {
        return features_valid;
    }

    return tl::expected<void, std::string>{};
}

std::optional<std::string> get_hw_config_issue(const HwPrinterConfig& hw_config)
{
    if (std::optional<std::string> issue{Domain::Preset::get_consistency_issue(hw_config)}) {
        return issue;
    }
    // serialize_as_legacy_config() assigns the values of a tool either to the material slot of the
    // same index, or to all material slots of the only tool.
    if (hw_config.tool_count > 1 && hw_config.material_slot_count() != hw_config.tool_count) {
        return std::string{
            "A printer with several tools and a feeder of several slots is not supported."
        };
    }
    // The configuration of an SLA printer has one material (Domain::ConfigPackSLA).
    if (hw_config.technology == PrinterTechnology::SLA && hw_config.material_slot_count() != 1) {
        return std::string{"An SLA printer has to have one tool and no feeder."};
    }
    return std::nullopt;
}

namespace {

/**
 * @brief Moves the model of a printer or of a feeder written as an object into "model" and
 * "base_model" strings.
 */
void flatten_model(ordered_json& json)
{
    if (json.contains("model") && json.at("model").is_object()) {
        const ordered_json model = json.at("model");
        json["model"]            = model.at("model");
        json["base_model"]       = model.at("base_model");
    }
}

/**
 * @brief Converts the JSON of a hardware configuration written by an earlier version to the
 * current layout. Addresses are converted by parse_hw_config().
 *
 * - Until 2025-08, "tools" is an array of the tools, and the feeders and materials are in separate
 *   "feeders" and "materials" objects keyed by address (null without any). The model of the
 *   printer and of a feeder is an object.
 * - Until 2025-09, "id" and "name" are written instead of "config_id" and "config_name",
 *   "repo_version" is missing (and "repo_id" until 2025-08), a tool has no "name" until 2025-08,
 *   and a material is a "material" object of its "id", "type" and "features", with some of the
 *   features (MATERIAL_KEYS_TO_EXTRACT) moved next to them.
 */
ordered_json upgrade_layout(ordered_json json)
{
    if (json.contains("tools") && json.at("tools").is_array()) {
        ordered_json tools = ordered_json::object();
        const ordered_json& tool_array{json.at("tools")};
        for (std::size_t i{}; i < tool_array.size(); ++i) {
            ordered_json tool        = tool_array.at(i);
            tool["type"]             = PRINTER_TOOL_TYPE;
            tools[std::to_string(i)] = std::move(tool);
        }
        if (json.contains("feeders") && json.at("feeders").is_object()) {
            for (const auto& [key, feeder_json] : json.at("feeders").items()) {
                ordered_json feeder = feeder_json;
                flatten_model(feeder);
                tools[key]["feeder"] = std::move(feeder);
            }
        }
        if (json.contains("materials") && json.at("materials").is_object()) {
            for (const auto& [key, material] : json.at("materials").items()) {
                tools[key][Domain::Preset::MATERIAL_STRUCTURE_OLD_KEY] = material;
            }
        }
        json["tools"] = std::move(tools);
        json.erase("feeders");
        json.erase("materials");
        flatten_model(json);
    }

    if (!json.contains("config_id") && json.contains("id")) {
        json["config_id"] = json.at("id");
        json.erase("id");
        if (json.contains("name")) {
            json["config_name"] = json.at("name");
            json.erase("name");
        }
        for (const char* key : {"repo_id", "repo_version"}) {
            if (!json.contains(key)) {
                json[key] = std::string{};
            }
        }
        if (json.contains("tools") && json.at("tools").is_object()) {
            for (auto& [key, node] : json.at("tools").items()) {
                if (!node.is_object()) {
                    continue;
                }
                if (node.contains("type") && !node.contains("name")) {
                    node["name"] = std::string{};
                }
                const char* const material_key{Domain::Preset::MATERIAL_STRUCTURE_OLD_KEY};
                if (node.contains(material_key)
                    && node.at(material_key).is_object()
                    && !node.contains("slicer_material"))
                {
                    const ordered_json& material{node.at(material_key)};
                    ordered_json slicer_material{
                        {"id", material.contains("id") ? material.at("id") : ordered_json("")}
                    };
                    if (material.contains("type")) {
                        slicer_material["type"] = material.at("type");
                    }
                    ordered_json features = material.contains("features") ?
                        material.at("features") :
                        ordered_json::object();
                    for (const KeyDesc& extracted : MATERIAL_KEYS_TO_EXTRACT) {
                        if (material.contains(extracted.key)) {
                            features[extracted.key] = material.at(extracted.key);
                        }
                    }
                    slicer_material["features"] = std::move(features);
                    node["slicer_material"]     = std::move(slicer_material);
                    node.erase(material_key);
                }
            }
        }
    }
    return json;
}

tl::expected<HwPrinterConfig, std::string> parse_hw_config(const ordered_json& json)
{
    HwPrinterConfig result;

    const auto valid{is_valid<HwPrinterConfig>(json)};
    if (!valid) {
        return tl::unexpected{"Invalid config structure: " + valid.error()};
    }

    const auto id{parse<std::string>(json.at("config_id"))};
    if (!id) {
        return tl::unexpected{"Invalid config_id: " + id.error()};
    }
    result.id = id.value();

    const auto printer_id{parse<std::string>(json.at("printer_id"))};
    if (!printer_id) {
        return tl::unexpected{"Invalid printer_id: " + printer_id.error()};
    }
    result.printer_id = printer_id.value();

    if (json.contains("template_id")) {
        auto template_id = parse<std::string>(json.at("template_id"));
        if (!template_id) {
            return tl::unexpected{"Invalid template_id"};
        }
        result.template_id = template_id.value();
    }

    if (json.contains("legacy_printer_model")) {
        auto legacy_printer_model = parse<std::string>(json.at("legacy_printer_model"));
        if (!legacy_printer_model) {
            return tl::unexpected{"Invalid legacy_printer_model"};
        }
        result.legacy_printer_model = legacy_printer_model.value();
    }

    const auto vendor_id{parse<std::string>(json.at("vendor_id"))};
    if (!vendor_id) {
        return tl::unexpected{"Invalid vendor_id: " + vendor_id.error()};
    }
    result.vendor_id = vendor_id.value();

    const auto repo_id{parse<std::string>(json.at("repo_id"))};
    if (!repo_id) {
        return tl::unexpected{"Invalid repo_id: " + repo_id.error()};
    }
    result.repo_id = repo_id.value();
    const auto repo_version{parse<std::string>(json.at("repo_version"))};
    if (!repo_version) {
        return tl::unexpected{"Invalid repo_version: " + repo_version.error()};
    }
    result.repo_version = repo_version.value();

    const auto name{parse<std::string>(json.at("config_name"))};
    if (!name) {
        return tl::unexpected{"Invalid config_name: " + name.error()};
    }
    result.name = name.value();

    // Written since 2026-04.
    const auto short_name{
        json.contains("config_short_name") ?
            parse<std::string>(json.at("config_short_name")) :
            tl::unexpected{std::string{}}
    };
    result.short_name = short_name.has_value() ? short_name.value() : result.name;

    const auto technology{parse<std::string>(json.at("technology"))};
    if (!technology) {
        return tl::unexpected{"Invalid technology: " + technology.error()};
    }
    const auto technology_enum{enum_from_json<PrinterTechnology>(*technology)};
    if (!technology_enum) {
        return tl::unexpected{"Invalid technology enum: " + *technology};
    }
    result.technology = technology_enum.value();

    const auto model{parse<HwModel>(json)};
    if (!model) {
        return tl::unexpected{"Invalid model: " + model.error()};
    }
    result.model = model.value();

    if (json.contains("bed_model")) {
        auto bed_model = parse<std::string>(json.at("bed_model"));
        if (!bed_model) {
            return tl::unexpected{"Invalid bed_model: " + bed_model.error()};
        }
        result.visual.bed_model = bed_model.value();
    }
    if (json.contains("bed_texture")) {
        auto bed_texture = parse<std::string>(json.at("bed_texture"));
        if (!bed_texture) {
            return tl::unexpected{"Invalid bed_texture: " + bed_texture.error()};
        }
        result.visual.bed_texture = bed_texture.value();
    }
    if (json.contains("thumbnail")) {
        auto thumbnail = parse<std::string>(json.at("thumbnail"));
        if (!thumbnail) {
            return tl::unexpected{"Invalid thumbnail: " + thumbnail.error()};
        }
        result.visual.thumbnail = thumbnail.value();
    }

    const auto tool_count{parse<uint8_t>(json.at("tool_count"))};
    if (!tool_count) {
        return tl::unexpected{"Invalid tool_count: " + tool_count.error()};
    }
    result.tool_count = tool_count.value();

    const auto features{parse<FeatureValueMap>(json.at("features"))};
    if (!features) {
        return tl::unexpected{"Invalid features: " + features.error()};
    }
    result.features = features.value();

    auto tools_result = Domain::Preset::parse_tools(json.at("tools"));
    if (!tools_result) {
        return tl::unexpected{"Invalid tools: " + tools_result.error()};
    }

    if (tools_result->tools.size() != *tool_count) {
        return tl::unexpected{fmt::format(
            "Invalid tool count stored, expecting {} but found {}",
            *tool_count,
            tools_result->tools.size()
        )};
    }

    // Until 2026-03 the enum values were written in upper case, and a material was keyed by the
    // index of its material slot instead of the address of the slot. From 2025-09 to 2026-03 the
    // addresses of tools and materials were counted from 1, the ones of feeders from 0.
    const bool written_before_2026_03{
        std::ranges::any_of(*technology, [](const char c) { return c >= 'A' && c <= 'Z'; })
    };
    const bool counted_from_one{
        written_before_2026_03 && !tools_result->tools.empty() && !tools_result->tools.contains("0")
    };
    const auto parse_address =
        [counted_from_one](const std::string& key, const bool kind_counted_from_one)
        -> tl::expected<Address, std::string>
    {
        auto address{to_address(key)};
        if (!address) {
            return tl::unexpected{
                "Address could not be parsed from '" + key + "': " + address.error()
            };
        }
        if (counted_from_one && kind_counted_from_one) {
            address = address_counted_from_zero(*address);
            if (!address) {
                return tl::unexpected{"Invalid address '" + key + "': " + address.error()};
            }
        }
        return address;
    };

    HwToolConfigs& tools = result.tools;
    tools.resize(*tool_count);
    std::vector<bool> tool_loaded(*tool_count, false);
    for (const auto& [key, value] : tools_result->tools) {
        const auto address{parse_address(key, true)};
        if (!address) {
            return tl::unexpected{address.error()};
        }
        if (address->size() != 1) {
            return tl::unexpected{fmt::format(
                "Invalid address \"{}\" for tools, expecting exactly single component, but found {} components",
                key,
                address->size()
            )};
        }
        const uint8_t tool_index{address->front()};
        if (tool_index >= tools.size() || tool_loaded[tool_index]) {
            return tl::unexpected{fmt::format(
                "Invalid address \"{}\" for tools, expecting a distinct address lower than the tool count {}",
                key,
                tools.size()
            )};
        }
        tools[tool_index]       = value;
        tool_loaded[tool_index] = true;
    }

    HwFeederConfigs& feeders = result.feeders;
    for (const auto& [key, value] : tools_result->feeders) {
        const auto address{parse_address(key, false)};
        if (!address) {
            return tl::unexpected{address.error()};
        }
        if (!feeders.insert({*address, value}).second) {
            return tl::unexpected{"Duplicate address \"" + key + "\" for feeders"};
        }
    }

    // Material slots are known once the tools and feeders are.
    if (const std::optional<std::string> issue{get_hw_config_issue(result)}) {
        return tl::unexpected{*issue};
    }

    HwMaterialConfigs& materials = result.materials;
    for (const auto& [key, value] : tools_result->materials) {
        auto address{parse_address(key, true)};
        if (!address) {
            return tl::unexpected{address.error()};
        }
        if (written_before_2026_03 && address->size() == 1) {
            const std::size_t slot_index{address->front()};
            if (slot_index >= result.material_slot_count()) {
                return tl::unexpected{"Invalid address \"" + key + "\" for materials"};
            }
            address =
                Domain::Preset::MaterialIterator::from_slot_index(result, slot_index).address();
        }
        materials.insert({*address, value});
    }

    const auto sheet{parse<HwSheetConfig>(json.at("sheet"))};
    if (!sheet) {
        return tl::unexpected{"Invalid sheet: " + sheet.error()};
    }
    result.sheet = sheet.value();

    return result;
}

} // namespace

tl::expected<HwPrinterConfig, std::string> load_hw_config(const ordered_json& json)
{
    try {
        return parse_hw_config(upgrade_layout(json));
    } catch (const nlohmann::ordered_json::exception& e) {
        return tl::unexpected{std::string{"Invalid hardware configuration: "} + e.what()};
    }
}

tl::expected<HwModel, std::string> load_hw_model(const ordered_json& json)
{
    HwModel result;
    try {
        json.at("model").get_to(result.model);
        json.at("base_model").get_to(result.base_model);
    } catch (nlohmann::ordered_json::exception const& e) {
        return tl::unexpected{e.what()};
    }
    return result;
}

} // namespace Slic3r::Biz::Config
