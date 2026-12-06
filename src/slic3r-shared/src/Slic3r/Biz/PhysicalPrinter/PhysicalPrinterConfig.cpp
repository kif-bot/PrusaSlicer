#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterConfig.hpp"

#include "Slic3r/Biz/ConnectPrinter/ConnectPrinter.hpp"
#include "Slic3r/Biz/Preset/IO/HwConfigConnectJson.hpp"
#include "Slic3r/Biz/I18N/I18N.hpp"

#include <fmt/format.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>

namespace Slic3r::Biz::PhysicalPrinter {

std::string physical_printer_type_to_string(const PhysicalPrinterConfig& data)
{
    return std::visit(
        [](const auto& auth) -> std::string
        {
            using T = std::remove_cvref_t<decltype(auth)>;
            if constexpr (std::is_same_v<T, PrinterUpload>) {
                return print_host_type_to_string(auth.type);
            } else if constexpr (std::is_same_v<T, ConnectUpload>) {
                return {};
            } else {
                return {};
            }
        },
        data.payload
    );
}

std::string ui_name(const PhysicalPrinterConfig& printer)
{
    if (printer.is_runtime) {
        //TRN {} is printer name
        return fmt::format(fmt::runtime(_u8L("(From 3mf) {}")), printer.name);
    }
    return printer.name;
}

bool is_connect_printer(const PhysicalPrinterConfig& printer)
{
    return std::holds_alternative<ConnectUpload>(printer.payload);
}

tl::expected<Domain::Preset::HwPrinterConfig, std::string>
hw_config_from_connect_json(std::string_view json)
{
    auto result = Preset::IO::load_external_hw_config(json);
    if (!result.has_value()) {
        SPDLOG_WARN("Failed load external hw_config from json: {}", result.error());
    }
    return result;
}

bool connect_printer_matches(
    std::string_view printer_json,
    const Domain::Preset::HwPrinterConfig& hw_config
)
{
    try {
        const nlohmann::json j = nlohmann::json::parse(printer_json);

        const std::string j_model       = j.value("model", "");
        const std::string j_base_model  = j.value("base_model", "");
        const size_t j_tools_array_size = j.contains("tools") ? j.at("tools").size() : 0;

        // The count is compared at full width, converting it to the type of the tool count could
        // wrap it (257 would match one tool) or be undefined (a large float).
        std::uint64_t j_tool_count{0};
        if (const auto it = j.find("tool_count"); it != j.end()) {
            if (it->is_number_unsigned()) {
                j_tool_count = it->get<std::uint64_t>();
            } else if (it->is_number_integer() && it->get<std::int64_t>() >= 0) {
                j_tool_count = static_cast<std::uint64_t>(it->get<std::int64_t>());
            } else {
                return false;
            }
        }

        return hw_config.model.model == j_model
            && hw_config.model.base_model == j_base_model
            && std::uint64_t{hw_config.tool_count} == j_tool_count
            && hw_config.material_slot_count() == j_tools_array_size;
    } catch (const nlohmann::json::exception& e) {
        SPDLOG_ERROR("Failed to parse printer json: {}", e.what());
    }
    return false;
}

bool has_unresolved_model(const PhysicalPrinterConfig& printer)
{
    // printer_id is filled only when the external hw config was matched against the bundle
    return is_connect_printer(printer)
        && (!printer.hw_config.has_value() || printer.hw_config->printer_id.empty());
}

bool is_physical_printer_compatible(
    const PhysicalPrinterConfig& physical_config,
    const Domain::Preset::HwPrinterConfig& hw_config
)
{
    if (!physical_config.hw_config.has_value()) {
        return false;
    }

    const auto& phy_hw_config = physical_config.hw_config.value();
    return phy_hw_config.technology == hw_config.technology
        && phy_hw_config.model == hw_config.model
        && phy_hw_config.tool_count == hw_config.tool_count
        && std::ranges::equal(
               phy_hw_config.tools,
               hw_config.tools,
               {},
               &Domain::Preset::HwToolConfig::id,
               &Domain::Preset::HwToolConfig::id
        );
}

} // namespace Slic3r::Biz::PhysicalPrinter
