#include "Slic3r/Biz/Preset/IO/PresetMetadataLegacyLoader.hpp"
#include "Slic3r/Biz/I18N/I18N.hpp"
#include "Slic3r/Biz/Preset/HwConfigEvaluator.hpp"
#include "Slic3r/Uuid.hpp"

#include <ranges>
#include <string>

#include <fmt/format.h>

namespace Slic3r::Biz::Preset::IO {

Domain::Preset::EvaluatedPresetMetadata create_preset_metadata(const std::string& name)
{
    return Domain::Preset::EvaluatedPresetMetadata{
        .root_id    = generate_uuid(),
        .id         = generate_uuid(),
        .name       = name,
        .conditions = {}
    };
}

Domain::Preset::EvaluatedPresetMetadatas create_preset_metadatas(const std::string& name, size_t n)
{
    return Domain::Preset::EvaluatedPresetMetadatas{n, create_preset_metadata(name)};
}

Domain::Preset::EvaluatedPresetMetadatas create_preset_metadatas(const std::vector<std::string>& names)
{
    const size_t n = names.size();
    Domain::Preset::EvaluatedPresetMetadatas ret{n};
    for (size_t i = 0; i < n; ++i) {
        ret[i] = create_preset_metadata(names[i]);
    }
    return ret;
}

bool match_tool(
    const Domain::Preset::HwToolConfig& tool,
    const LegacyHwToolConfig& legacy_tool
)
{
    return (!legacy_tool.nozzle_diameter.has_value()
            || legacy_tool.nozzle_diameter.value()
                == std::get<double>(tool.features.at("nozzle_diameter")))
        && (!legacy_tool.nozzle_high_flow.has_value()
            || legacy_tool.nozzle_high_flow.value()
                == std::get<bool>(tool.features.at("nozzle_high_flow")));
}

// The nozzle of a tool of a 2.x printer, for a message: "0.2 mm", "0.4 mm high flow", ...
static std::string describe_nozzle(const LegacyHwToolConfig& legacy_tool)
{
    const std::optional<bool> high_flow = legacy_tool.nozzle_high_flow;
    if (legacy_tool.nozzle_diameter.has_value()) {
        const double diameter = legacy_tool.nozzle_diameter.value();
        if (!high_flow.has_value())
            // TRN {} is the diameter of a nozzle.
            return fmt::format(fmt::runtime(_u8L("{} mm")), diameter);
        return fmt::format(
            // TRN {} is the diameter of a nozzle.
            fmt::runtime(*high_flow ? _u8L("{} mm high flow") : _u8L("{} mm standard flow")),
            diameter
        );
    }
    return high_flow.value_or(false) ? _u8L("high flow") : _u8L("standard flow");
}

tl::expected<Domain::Preset::SelectedPresetMetadata, std::string>
load_legacy_preset_metadata(const LegacyPresetMetadata& legacy_preset, const Domain::ConfigPack& config, const Domain::Preset::Bundle& preset_bundle)
{
    Domain::Preset::HwPrinterConfig hw_config{.id = generate_uuid(), .name = legacy_preset.printer_settings_id};
    const auto printer_model = legacy_preset.printer_model;

    if (printer_model.empty())
        return tl::unexpected{"Cannot find compatible printer HW config"};

    // Try to find template with given printer model name
    std::optional<std::tuple<
        std::reference_wrapper<const Domain::Preset::VendorBundle>,
        std::reference_wrapper<const Domain::Preset::HwPrinterConfigTemplate>>>
        printer_config;

    for (const auto& vendor_bundle : preset_bundle.vendor_bundles | std::views::values) {
        const auto* printer_config_template =
            vendor_bundle.vendor_data.find_printer_config_template_by_legacy_printer_model(
                printer_model
            );
        if (printer_config_template == nullptr)
            continue;

        printer_config = {std::cref(vendor_bundle), std::cref(*printer_config_template)};
        break;
    }

    std::optional<std::tuple<
        std::reference_wrapper<const Domain::Preset::VendorBundle>,
        std::reference_wrapper<const Domain::Preset::HwPrinterConfigDef>>>
        printer_def;

    HwConfigEvaluator hw_config_evaluator;
    if (printer_config.has_value()) {
        hw_config = hw_config_evaluator.create_printer_config(
            std::get<1>(printer_config.value()).get(),
            std::get<0>(printer_config.value()).get().vendor_data
        );
    } else {
        // Try to find bundle with printer config def

        for (const auto& vendor_bundle : preset_bundle.vendor_bundles | std::views::values) {
            const auto* p = vendor_bundle.vendor_data.find_printer_config_def_by_legacy_printer_model(printer_model);
            if (p != nullptr) {
                printer_def = std::make_tuple(std::cref(vendor_bundle), std::cref(*p));
                break;
            }
        }
        if (printer_def.has_value()) {
            hw_config = from_def(
                std::get<0>(printer_def.value()).get().vendor_data,
                std::get<1>(printer_def.value()).get()
            );
        } else {
            // TODO: if no def found, build it from scratch
            // this snippet will create configuration, but it has no vendor_id
            // which leads to issues down the stream (we don't have list of tool items to present, for instance)
            // we need to fix these issues before enabling it here
            
            // hw_config = new_scratch_config(
            //     legacy_preset.technology,
            //     legacy_preset.printer_settings_id,
            //     legacy_preset.tools.size()
            // );

            return  tl::unexpected{"Cannot find compatible printer HW config"};
        }

    }

    // update tools if needed
    if (hw_config.technology == Domain::PrinterTechnology::FFF && (printer_config.has_value() || printer_def.has_value())) {
        const auto& vendor_bundle =
            (printer_config.has_value() ? std::get<0>(printer_config.value()) :
                                          std::get<0>(printer_def.value()))
                .get();
        bool needs_name_update = false;

        while (hw_config.tool_count > hw_config.tools.size())
            hw_config.tools.emplace_back(hw_config.tools.front());
        // The configuration describes fewer extruders than the printer has (e.g. a nozzle
        // diameter of one extruder for a printer with two).
        if (legacy_preset.tools.size() < hw_config.tools.size()) {
            return tl::unexpected{
                "The configuration has " + std::to_string(legacy_preset.tools.size())
                + " extruder(s), the printer model has " + std::to_string(hw_config.tools.size()) + "."
            };
        }
        for (size_t i = 0; i < hw_config.tools.size(); ++i) {
            auto& tool = hw_config.tools.at(i);
            const auto& legacy_tool = legacy_preset.tools.at(i);

            if (match_tool(tool, legacy_tool))
                continue;

            auto tools_it = hw_config_evaluator.iterate_tools(
                hw_config,
                vendor_bundle
                    .vendor_data.defs.at(Domain::PrinterTechnology::FFF)
                    .tools
            );

            bool tool_found = false;
            for (const auto& tool_def : tools_it) {
                auto loc_tool = from_def(vendor_bundle.vendor_data, tool_def);

                if (match_tool(loc_tool, legacy_tool)) {
                    tool = loc_tool;
                    tool_found = true;
                    break;
                }
            }

            if (!tool_found) {
                // PrusaSlicer 3.0 has the tools of the vendor profiles only: a tool made for this
                // nozzle would have no definition, and a printer configuration with it cannot be
                // used (#705).
                return tl::unexpected{fmt::format(
                    // TRN 1st {} is a nozzle, e.g. "0.2 mm high flow"; 2nd {} is the number of the
                    // extruder of the printer.
                    fmt::runtime(_u8L("The printer model has no {} nozzle (extruder {}).")),
                    describe_nozzle(legacy_tool),
                    i + 1
                )};
            }

            needs_name_update = true;
        }

        if (needs_name_update) {
            hw_config.name =
                Domain::Preset::suggest_name(hw_config, vendor_bundle.vendor_data, false);
            hw_config.short_name =
                Domain::Preset::suggest_name(hw_config, vendor_bundle.vendor_data, true);
        }
    }
    Domain::Preset::SelectedPresetMetadata ret {.hw_config = hw_config};
    ret.printer = create_preset_metadata(legacy_preset.printer_settings_id);
    ret.print = create_preset_metadata(legacy_preset.print_settings_id);
    ret.tools = create_preset_metadatas(legacy_preset.print_settings_id, hw_config.tools.size());
    ret.materials = create_preset_metadatas(legacy_preset.material_settings_id);
    // More materials than the printer has slots for (e.g. the filament names of a multi-material
    // configuration with a single-material printer).
    if (hw_config.technology == Domain::PrinterTechnology::FFF
        && ret.materials.size() > hw_config.material_slot_count()) {
        // PrusaSlicer 3.0 has the filament slots of the printer model only (#695).
        const int filaments = static_cast<int>(ret.materials.size());
        const int slots     = static_cast<int>(hw_config.material_slot_count());
        const int extruders = static_cast<int>(legacy_preset.tools.size());
        const std::string lists_filaments = legacy_preset.printer_settings_id.empty() ?
            fmt::format(
                fmt::runtime(
                    // TRN {0} is the number of filaments of a configuration of PrusaSlicer 2.x.
                    _L_PLURAL_u8("The configuration lists {0} filament.",
                        "The configuration lists {0} filaments.",
                        filaments
                    )
                ),
                filaments
            ) :
            fmt::format(
                fmt::runtime(
                    // TRN {0} is the name of the printer preset of a configuration of PrusaSlicer
                    // 2.x, {1} is the number of filaments the configuration lists.
                    _L_PLURAL_u8("The configuration of the printer preset \"{0}\" lists {1} filament.",
                        "The configuration of the printer preset \"{0}\" lists {1} filaments.",
                        filaments
                    )
                ),
                legacy_preset.printer_settings_id,
                filaments
            );
        const std::string cannot_load = fmt::format(
            fmt::runtime(
                // TRN {0} is the name of a printer (its model and nozzle), {1} is the number of
                // its filament slots.
                _L_PLURAL_u8("PrusaSlicer 3.0 loads it as {0}, which has {1} filament slot, so it cannot be loaded.",
                    "PrusaSlicer 3.0 loads it as {0}, which has {1} filament slots, so it cannot be loaded.",
                    slots
                )
            ),
            hw_config.name,
            slots
        );
        // The advice depends on where the extra filaments come from: more extruders than slots
        // (a multi-material printer), or more filament selections than extruders.
        const std::string advice = extruders > slots ?
            fmt::format(
                fmt::runtime(
                    // TRN {0} is a number of extruders.
                    _u8L("If the printer has fewer extruders, set Extruders to {0} or fewer in "
                         "PrusaSlicer 2.x (Printer Settings > General > Capabilities, in Expert "
                         "mode), reassign any objects that use the removed extruders to the "
                         "remaining ones, and save a copy of the project or export the "
                         "configuration again.")
                ),
                slots
            ) :
            fmt::format(
                fmt::runtime(
                    // TRN {0} is a number of filaments.
                    _u8L("Select {0} or fewer filaments in PrusaSlicer 2.x and save a copy of the "
                         "project or export the configuration again.")
                ),
                slots
            );
        return tl::unexpected{lists_filaments + " " + cannot_load + " " + advice};
    }

    // Now we need to synthesize conditions for all presets
    // We can't use compatibility conditions as the variable names and values changed between
    // Slicer 2.x and 3.x.
    // But we have valid hw config, so we can pin individual preset types to hw components
    auto pin_printer = [&hw_config](std::vector<std::string>& dest)
    {
        dest.push_back(
            fmt::format(
                R"(printer.model == "{}" and printer.base_model == "{}")",
                hw_config.model.model,
                hw_config.model.base_model
            )
        );

        // pin feeder
        if (hw_config.feeders.empty()) {
            return;
        }

        ASSERT(hw_config.feeders.size() == 1);
        const auto& feeder_model = hw_config.feeders.begin()->second.model;
        dest.push_back(
            fmt::format(
                R"(feeder.model == "{}" and feeder.base_model == "{}")",
                feeder_model.model,
                feeder_model.base_model
            )
        );

    };

    auto pin_tool = [&hw_config](size_t idx, std::vector<std::string>& dest)
    {
        const auto& tool = hw_config.tools.at(idx);
        if (auto it = tool.features.find("nozzle_diameter"); it != tool.features.end()) {
            dest.push_back(fmt::format("tool.nozzle_diameter == {}", std::get<double>(it->second)));
        }
        if (auto it = tool.features.find("nozzle_high_flow"); it != tool.features.end()) {
            bool val;
            val = std::get<bool>(it->second);
            if (val) {
                dest.emplace_back("tool.nozzle_high_flow");
            }
        }
    };

    auto pin_layer_height = [&config](std::vector<std::string>& dest)
    {
         auto it = std::visit(
            Domain::overloaded{
                [](const Domain::ConfigPackFDM& config)
                { return config.get_print().find("layer_height"); },
                [](const Domain::ConfigPackSLA& config)
                { return config.sla_print_settings.find("layer_height"); }
            },
            config
        );
        ASSERT(it.item);
        auto layer_height = it.item->get<double>();
        dest.push_back(fmt::format("print.layer_height == {}", layer_height));
    };

    const auto is_fdm = hw_config.technology == Domain::PrinterTechnology::FFF;
    pin_printer(ret.printer.conditions);
    pin_printer(ret.print.conditions);

    for (size_t i = 0; i < ret.tools.size(); i++) {
        auto& tool = ret.tools.at(i);
        pin_printer(tool.conditions);
        if (is_fdm) {
            pin_tool(i, tool.conditions);
        } else {
            pin_layer_height(tool.conditions);
        }
    }

    for (size_t i = 0; i < ret.materials.size(); i++) {
        auto& mat = ret.materials.at(i);
        pin_printer(mat.conditions);
        if (is_fdm) {
            auto tool_idx =
                Domain::Preset::MaterialIterator::from_slot_index(hw_config, i).tool_index();
            pin_tool(tool_idx, mat.conditions);
        } else {
            pin_layer_height(mat.conditions);
        }
    }

    return ret;
}

tl::expected<Biz::Config::PresetAndConfig, std::string> make_legacy_preset_and_config(
    const LegacyPresetMetadata& legacy_preset,
    Domain::ConfigPack config_pack,
    const Domain::Preset::Bundle& preset_bundle
)
{
    tl::expected<Domain::Preset::SelectedPresetMetadata, std::string> result{
        load_legacy_preset_metadata(legacy_preset, config_pack, preset_bundle)
    };
    if (!result.has_value()) {
        return tl::unexpected{result.error()};
    }
    Domain::Preset::SelectedPresetMetadata& preset_metadata = result.value();

    const size_t n_tools = preset_metadata.hw_config.tool_count;
    if (auto* fdm_config = std::get_if<Domain::ConfigPackFDM>(&config_pack)) {
        if (fdm_config->tool.size() > n_tools) {
            fdm_config->tool.resize(n_tools);
            fdm_config->resize_tool_parity_items(n_tools, true);
        }
    }

    const std::size_t slot_count{preset_metadata.hw_config.material_slot_count()};
    // If there is a single material for a multi slot printer,
    // copy the first material to all the slots.
    if (preset_metadata.materials.size() == 1 && slot_count > 1) {
        Domain::ConfigPackFDM* config_pack_fdm{std::get_if<Domain::ConfigPackFDM>(&config_pack)};
        while (preset_metadata.materials.size() < slot_count) {
            preset_metadata.materials.push_back(preset_metadata.materials.front());
            if (config_pack_fdm) {
                config_pack_fdm->filament.push_back(config_pack_fdm->filament.front());
            }
        }
    }

    // The configuration may describe a printer differently from the matched one, e.g. with fewer
    // extruders: such a configuration is reported instead of being used.
    return Biz::Config::PresetAndConfig::check(std::move(preset_metadata), std::move(config_pack));
}

} // namespace Slic3r::Biz::Preset::IO
