#pragma once

#include <nlohmann/json_fwd.hpp>
#include <optional>
#include <string>
#include <tl/expected.hpp>
#include "Slic3r/Domain/Preset/HwConfig.hpp"

namespace Slic3r::Domain::Preset {
void to_json(nlohmann::ordered_json& j, const HwPrinterConfig& v);
} // namespace Slic3r::Domain::Preset

namespace Slic3r::Biz::Config {

/**
 * @brief Checks that the application can use a hardware configuration from outside (a project, a
 * physical printer, a printer connected online).
 *
 * The configuration has to be consistent (Domain::Preset::get_consistency_issue()), and a printer
 * with several tools has as many material slots as tools (no feeder with more than one slot): the
 * legacy configuration of G-code metadata (serialize_as_legacy_config()) assigns the values of a
 * tool either to the material slot of the same index or to all material slots of the only tool.
 *
 * @return Description of the first issue, nothing for a usable configuration.
 */
std::optional<std::string> get_hw_config_issue(const Domain::Preset::HwPrinterConfig& hw_config);

/**
 * @brief Loads a hardware configuration written by this or an earlier version of the application.
 *
 * Never throws for malformed input, the configuration is checked by get_hw_config_issue().
 */
tl::expected<Domain::Preset::HwPrinterConfig, std::string> load_hw_config(
    const nlohmann::ordered_json& json
);
tl::expected<Domain::Preset::HwModel, std::string>
load_hw_model(const nlohmann::ordered_json& json);
} // namespace Slic3r::Biz::Config
