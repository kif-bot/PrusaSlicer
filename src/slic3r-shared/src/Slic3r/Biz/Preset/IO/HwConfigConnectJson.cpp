#include "Slic3r/Biz/Preset/IO/HwConfigConnectJson.hpp"
#include "Slic3r/Biz/Config/HwConfigJson.hpp"
#include "Slic3r/Biz/JsonValueJson.hpp"
#include <nlohmann/json.hpp>
#include <boost/algorithm/string/predicate.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>

namespace Slic3r::Biz::Preset::IO {

namespace {

tl::expected<Domain::PrinterTechnology, std::string>
estimate_technology(const nlohmann::ordered_json& node)
{
    if (!node.contains("tools")) {
        return Domain::PrinterTechnology::SLA;
    }
    const auto& tools_node = node.at("tools");
    if (!tools_node.is_object()) {
        return tl::unexpected{"'tools' node of is not of object type"};
    }

    if (tools_node.empty()) {
        return Domain::PrinterTechnology::SLA;
    }

    for (const auto& tool : tools_node) {
        for (const char* key : {"class", "type"}) {
            if (!tool.contains(key) || !tool.at(key).is_string()) {
                continue;
            }
            const auto class_type = tool.at(key).get<std::string>();
            if (boost::istarts_with(class_type, "fff")) {
                return Domain::PrinterTechnology::FFF;
            }
            if (boost::istarts_with(class_type, "sla")) {
                return Domain::PrinterTechnology::SLA;
            }
        }
    }

    return tl::unexpected{"Unable to estimate technology"};
}

tl::expected<Domain::Preset::HwToolConfig, std::string>
load_external_tool(const nlohmann::ordered_json& node)
{
    Domain::Preset::HwToolConfig ret;
    if (node.contains("features")) {
        node.at("features").get_to(ret.features);
    }
    return ret;
}

tl::expected<Domain::Preset::HwFeederConfig, std::string>
load_external_feeder(const nlohmann::ordered_json& node)
{
    Domain::Preset::HwFeederConfig ret{.type = Domain::Preset::FeederType::MMU};
    if (node.contains("features")) {
        node.at("features").get_to(ret.features);
    }
    if (auto model = Config::load_hw_model(node); model.has_value()) {
        ret.model = model.value();
    } else {
        return tl::unexpected{fmt::format("Parsing model failed: {}", model.error())};
    }

    return ret;
}
} // namespace

tl::expected<Domain::Preset::HwPrinterConfig, std::string>
load_external_hw_config(std::string_view json)
{
    try {
        auto node = nlohmann::ordered_json::parse(json);

        auto tech_result = estimate_technology(node);
        if (!tech_result.has_value()) {
            return tl::unexpected{tech_result.error()};
        }

        Domain::Preset::HwPrinterConfig ret{.technology = tech_result.value()};

        if (node.contains("vendor_id")) {
            node.at("vendor_id").get_to(ret.vendor_id);
        }
        if (node.contains("repo_id")) {
            node.at("repo_id").get_to(ret.repo_id);
        }

        if (auto model = Config::load_hw_model(node); model.has_value()) {
            ret.model = model.value();
        } else {
            return tl::unexpected{fmt::format("Parsing model failed: {}", model.error())};
        }

        if (!node.contains("tools") || !node.at("tools").is_object()) {
            return tl::unexpected{"Expected 'tools' key, but not found or is not of type object"};
        }

        const auto& tools_node = node.at("tools");

        if (node.contains("features")) {
            const auto& features_node = node.at("features");
            if (!features_node.is_object()) {
                return tl::unexpected{"Value of 'features' is not object"};
            }
            features_node.get_to(ret.features);
        }

        // Read without narrowing, it is only compared with the tool addresses.
        std::optional<std::uint64_t> reported_tool_count;
        if (node.contains("tool_count") && node.at("tool_count").is_number_unsigned()) {
            reported_tool_count = node.at("tool_count").get<std::uint64_t>();
        }
        // The tool count is given by the highest tool address, checked before it is narrowed to
        // the tool count. A printer which reports no tools has the tool 0.
        {
            std::size_t tool_count = 1;
            for (const auto& [k, v] : tools_node.items()) {
                if (auto addr_result = Domain::Preset::to_address(k); !addr_result.has_value()) {
                    return tl::unexpected{fmt::format(
                        "Parsing address '{}' failed with error: {}",
                        k,
                        addr_result.error()
                    )};
                } else {
                    tool_count = std::max(std::size_t{addr_result.value().at(0)} + 1, tool_count);
                }
            }
            if (tool_count > std::numeric_limits<uint8_t>::max()) {
                return tl::unexpected{fmt::format(
                    "The printer has {} tools, it can have at most {} tools.",
                    tool_count,
                    std::numeric_limits<uint8_t>::max()
                )};
            }
            if (reported_tool_count && *reported_tool_count != tool_count) {
                std::string name;
                if (node.contains("name") && node.at("name").is_string()) {
                    node.at("name").get_to(name);
                }
                SPDLOG_WARN(
                    "External Hw Load of '{}': Mismatched tool_count ({}) and passed indices in tools ({})",
                    name,
                    *reported_tool_count,
                    tool_count
                );
            }
            ret.tool_count = static_cast<uint8_t>(tool_count);
        }

        ret.tools.resize(ret.tool_count);

        for (const auto& [k, v] : tools_node.items()) {
            if (auto addr_result = Domain::Preset::to_address(k); !addr_result.has_value()) {
                return tl::unexpected{fmt::format(
                    "Parsing address '{}' failed with error: {}",
                    k,
                    addr_result.error()
                )};
            } else {
                auto addr = addr_result.value();
                if (addr.size() == 1) {
                    if (auto tool_result = load_external_tool(v); tool_result.has_value()) {
                        ret.tools[addr.at(0)] = tool_result.value();
                    } else {
                        return tl::unexpected{fmt::format(
                            "Parsing tool at address '{}' failed with error: {}",
                            k,
                            tool_result.error()
                        )};
                    }
                }
                if (v.contains("feeder")) {
                    if (auto feeder_result = load_external_feeder(v.at("feeder"));
                        feeder_result.has_value())
                    {
                        ret.feeders[addr] = feeder_result.value();
                    } else {
                        return tl::unexpected{fmt::format(
                            "Parsing feeder at address '{}' failed with error: {}",
                            k,
                            feeder_result.error()
                        )};

                    }
                }
            }
        }

        return ret;
    } catch (nlohmann::ordered_json::exception const& e) {
        return tl::unexpected{e.what()};
    }
}
} // namespace Slic3r::Biz::Preset::IO
