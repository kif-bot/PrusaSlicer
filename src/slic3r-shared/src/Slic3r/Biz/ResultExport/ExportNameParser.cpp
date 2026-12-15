#include "Slic3r/Biz/ResultExport/ExportNameParser.hpp"

#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/ResultExport/BedExport.hpp"
#include "Slic3r/Domain/BedInstance.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Project.hpp"
#include "Slic3r/Domain/PrintStatistics.hpp"
#include "Slic3r/Biz/Parser/PlaceholderParser.hpp"
#include "Slic3r/Biz/Units.hpp"

#include "libslic3r/SLAResult.hpp"

#include <boost/algorithm/string/predicate.hpp>
#include <boost/filesystem/path.hpp>
#include <algorithm>
#include <set>
#include <string>

namespace Slic3r::Biz::ExportNameParser {

namespace {

std::string resolve_preferred_extension(const std::string& output_filename_format)
{
    return boost::filesystem::path(output_filename_format).extension().string();
}

/**
 * @brief Tells whether the printer of @p fdm_config supports binary G-code. A configuration without
 * the option allows it, as the desktop app does.
 */
bool supports_binary_gcode(const Domain::ConfigPackFDM& fdm_config)
{
    const Domain::ConfigItem* item = fdm_config.printer.items.find("binary_gcode");
    return item == nullptr || item->get<bool>();
}

std::string remove_spaces(std::string s) {
    s.erase(std::remove_if(s.begin(), s.end(), ::isspace), s.end());
    return s;
}

/**
 * @brief Sets the printer name placeholder of @p parser to the name of the printer of
 * @p bed_instance.
 */
void set_printer_name(
    Biz::Parser::PlaceholderParser& parser,
    const Domain::Project& project,
    const Domain::BedInstance& bed_instance
)
{
    const Domain::ConfigContainer* config_container =
        project.find_config_container_by_bed_instance_id(bed_instance.id().id);
    ASSERT(config_container != nullptr);
    parser.set(
        std::string{ResultExport::PRINTER_NAME_PLACEHOLDER},
        ResultExport::printer_name(project, *config_container)
    );
}

/**
 * @brief Sets the physical printer placeholder of @p parser to the name of the physical printer
 * of the selected config container, the same as the custom G-code gets, see
 * PhysicalPrinter::PhysicalPrinterInteractor::configured_printer_name().
 */
void set_physical_printer_name(
    Biz::Parser::PlaceholderParser& parser,
    const Biz::ProjectInteractor& project_interactor
)
{
    parser.set(
        "physical_printer_preset",
        remove_spaces(project_interactor.physical_printer_interactor().configured_printer_name(
            project_interactor.selected_project_id(),
            project_interactor.selected_config_container()
        ))
    );
}

/**
 * @brief Feeds @p parser with the statistics of the slicing result of the selected bed.
 * @return False when the statistics are not available.
 */
bool set_fdm_statistics(
    Biz::Parser::PlaceholderParser& parser,
    const Biz::ProjectInteractor& project_interactor
)
{
    const std::optional<Biz::FDMResultRef> fdm_result_opt{project_interactor.fdm_result_cache().get_result(project_interactor.selected_bed_slicing_id())};
    if (!fdm_result_opt) {
         SPDLOG_ERROR("Failed to parse output filename: Failed to retrieve FDM slicing result.");
        return false;
    }
    const Biz::FDMResultRef fdm_result = fdm_result_opt.value();

    const auto* print_statistics_ptr = std::get_if<Domain::FullPrintStatistics>(&fdm_result.get().print_statistics);
    if (!print_statistics_ptr) {
        // We could also fill just basic. The filename will look bad though.
        // Extra stats are present only after slicing.
        SPDLOG_ERROR("Failed to parse output filename: FDM Statistics are incomplete.");
        return false;
    }
    const Domain::FullPrintStatistics& print_statistics{*print_statistics_ptr};

    std::string printing_filament_types = print_statistics.printing_filament_types.front();
    for (size_t i = 1; i < print_statistics.printing_filament_types.size(); ++i) {
        printing_filament_types += ",";
        printing_filament_types += print_statistics.printing_filament_types[i];
    }

    if (print_statistics.silent_mode_time) {
        parser.set(
            "silent_print_time",
            remove_spaces(
                Biz::format_time_dhms_short(print_statistics.silent_mode_time->time)
            )
        );
    } else {
        parser.set("silent_print_time", std::string());
    }

    const std::string normal_print_time = remove_spaces(Biz::format_time_dhms_short(print_statistics.normal_mode_time.time));
    parser.set("print_time", normal_print_time);
    parser.set("normal_print_time", normal_print_time);
    parser.set("used_filament", (double)print_statistics.total_used_filament_mm);
    parser.set("total_weight", (double)print_statistics.total_used_filament_g);
    parser.set("extruded_volume", (double)print_statistics.total_used_filament_cm3);
    parser.set("total_cost", (double)print_statistics.total_filament_cost);
    parser.set("num_extruders", (int)print_statistics.used_filament_per_extruder_mm.size());

    // extra statistics
    parser.set("printing_filament_types", printing_filament_types);
    parser.set("initial_tool", (int) print_statistics.initial_extruder_id);
    parser.set("initial_extruder", (int) print_statistics.initial_extruder_id);
    parser.set("num_printing_extruders", (int) print_statistics.printing_extruders.size());
    parser.set("total_wipe_tower_cost", (double)print_statistics.total_wipe_tower_cost);
    parser.set("total_wipe_tower_filament", (double)print_statistics.total_used_filament_for_wipe_tower_g);
    parser.set("initial_filament_type", print_statistics.initial_filament_type);
    parser.set("total_toolchanges", print_statistics.total_toolchanges);
    return true;
}

/**
 * @param with_statistics Feed the parser with the statistics of the slicing result. Without them,
 * a format using them fails to parse.
 */
ExportNameData parse_fdm_export_name(
    const std::string& project_name,
    const std::string& output_filename_format,
    Domain::ConfigPackFDM& fdm_config,
    const Biz::ProjectInteractor& project_interactor,
    const bool with_statistics
)
{
    const Domain::SelectionId project_id = project_interactor.selected_bed_slicing_id().project_id;
    const auto& project            = project_interactor.workbench().project(project_id);
    const auto* bed_instance       = project.find_bed_instance_by_id(
        project_interactor.selected_bed_slicing_id().bed_instance_id
    );
    ASSERT(bed_instance != nullptr);

    const Biz::Slicing::BackgroundProcessState* background_process_state{
        project_interactor.slicing_interactor().find_process_state(
            {project_id, bed_instance->id().id})};

    const static std::vector<unsigned> empty_extruder_candidates;
    const std::vector<unsigned>& extruder_candidates{
        background_process_state ?
            background_process_state->extruder_candidates :
            empty_extruder_candidates};

    const bool binary_gcode_supported = supports_binary_gcode(fdm_config);
    ExportNameData result{
        Technology::Fdm,
        project_name,
        supported_gcode_extension(
            resolve_preferred_extension(output_filename_format),
            binary_gcode_supported
        )
    };
    auto full_config{std::make_shared<Domain::FullConfigFDM>(
        fdm_config,
        extruder_candidates,
        project_interactor.preset_interactor().current_printer_config()
    )};
    Domain::ConfigView view{full_config, {}};
    view.finalize();
    Biz::Parser::IO::Config io_config = Biz::Parser::IO::get_parser_config(view);
    Biz::Parser::PlaceholderParser parser{io_config};
    parser.set("input_filename_base", project_name);
    if (with_statistics && !set_fdm_statistics(parser, project_interactor)) {
        return result;
    }

    const auto& ccc     = project_interactor.preset_interactor().selected_config_container_context();
    const auto* cc      = project.find_config_container(ccc.config_container_id);
    ASSERT(cc != nullptr);
    const auto& selected_preset = cc->selected_preset();
    const auto& hw_config_id    = selected_preset.hw_config.id;
    const auto& printer_id      = selected_preset.printer.id;
    const auto& materials      = selected_preset.materials;
    const auto& print_id = selected_preset.print.id;

    std::string printer_name = remove_spaces(project_interactor.preset_interactor().get_printer_preset(hw_config_id, printer_id).first.get().name);
    std::string print_name = remove_spaces(project_interactor.preset_interactor().get_print_preset(hw_config_id, printer_id, print_id).first.get().name);
    std::string filament_name;
    for (size_t i = 0; i < materials.size(); i++) {
        const auto& material_id      = materials[i].id;
        filament_name += remove_spaces(project_interactor.preset_interactor().get_material_preset(hw_config_id, printer_id, print_id, i, material_id).first.get().name);
        if (i != materials.size() - 1) {
            filament_name+=",";
        }
    }

    std::vector<std::string> names;
    names.reserve(bed_instance->model_instances.size());
    for (const auto* inst : bed_instance->model_instances) {
        if (inst && inst->get_object()) {
            names.push_back(inst->get_object()->name);
        }
    }
    std::ranges::sort(names);
    const auto [first, last] = std::ranges::unique(names);
    names.erase(first, last);

    parser.set("printer_preset", printer_name);
    parser.set("print_preset", print_name);
    parser.set("filament_preset", filament_name);
    parser.set("num_objects", (int)names.size());
    parser.set("num_instances", (int)bed_instance->model_instances.size());
    parser.set(
        std::string{ResultExport::BED_NUMBER_PLACEHOLDER},
        static_cast<int>(bed_instance->index())
    );
    set_printer_name(parser, project, *bed_instance);
    set_physical_printer_name(parser, project_interactor);

    // This line might throw PlaceholderParserError
    std::set<std::string> variables_read;
    result.filename = parser.process(output_filename_format, variables_read);
    // The extension of the made name, also one given by a placeholder.
    boost::filesystem::path filename{result.filename};
    const std::string extension = filename.extension().string();
    const std::string supported_extension =
        supported_gcode_extension(extension, binary_gcode_supported);
    if (supported_extension != extension) {
        result.filename = filename.replace_extension(supported_extension).string();
    }
    result.uses_bed_number =
        variables_read.contains(std::string{ResultExport::BED_NUMBER_PLACEHOLDER});
    result.uses_printer_name =
        variables_read.contains(std::string{ResultExport::PRINTER_NAME_PLACEHOLDER});
    return result;
}

/**
 * @brief Feeds @p parser with the statistics of the slicing result of the selected bed.
 * @return False when the statistics are not available.
 */
bool set_sla_statistics(
    Biz::Parser::PlaceholderParser& parser,
    const Biz::ProjectInteractor& project_interactor
)
{
    const Biz::SLAResultOptRef sla_result_opt{project_interactor.sla_result_cache().get_result(project_interactor.selected_bed_slicing_id())};
    if (!sla_result_opt) {
        SPDLOG_ERROR("Failed to parse output filename: Failed to retrieve SLA slicing result.");
        return false;
    }
    const Biz::SLAResultRef sla_result = sla_result_opt.value();

    const std::optional<Domain::SLA::PrintStatistics> print_statistics = sla_result.get().export_data->print_statistics;
    if (!print_statistics) {
        SPDLOG_ERROR("Failed to parse output filename: Failed to retrieve SLA print statistics.");
        return false;
    }
    parser.set("print_time", remove_spaces(Biz::format_time_dhms_short(print_statistics.value().estimated_print_time)));
    parser.set("total_cost", print_statistics.value().total_cost);
    parser.set("total_weight", print_statistics.value().total_weight);
    parser.set("objects_used_material", print_statistics.value().objects_used_material);
    parser.set("support_used_material", print_statistics.value().support_used_material);
    return true;
}
} // namespace

/**
 * @param with_statistics Feed the parser with the statistics of the slicing result. Without them,
 * a format using them fails to parse.
 */
ExportNameData parse_sla_export_name(
    const std::string& project_name,
    const std::string& output_filename_format,
    Domain::ConfigPackSLA& sla_config,
    const Biz::ProjectInteractor& project_interactor,
    const bool with_statistics
)
{
    ExportNameData result {Technology::Sla, project_name, resolve_preferred_extension(output_filename_format)};

    auto full_config{std::make_shared<Domain::FullConfigSLA>(
        sla_config, project_interactor.preset_interactor().current_printer_config()
    )};
    Domain::ConfigView view{full_config, {}};
    view.finalize();

    Biz::Parser::IO::Config io_config = Biz::Parser::IO::get_parser_config(view);
    Biz::Parser::PlaceholderParser parser{io_config};
    parser.set("input_filename_base", project_name);
    if (with_statistics && !set_sla_statistics(parser, project_interactor)) {
        return result;
    }

    Domain::SelectionId project_id = project_interactor.selected_bed_slicing_id().project_id;
    const auto& project = project_interactor.workbench().project(project_id);
    const auto* bed_instance = project.find_bed_instance_by_id(project_interactor.selected_bed_slicing_id().bed_instance_id);

    std::vector<std::string> names;
    names.reserve(bed_instance->model_instances.size());
    for (const auto* inst : bed_instance->model_instances) {
        if (inst && inst->get_object()) {
            names.push_back(inst->get_object()->name);
        }
    }
    std::ranges::sort(names);
    const auto [first, last] = std::ranges::unique(names);
    names.erase(first, last);

    parser.set("num_objects", (int)names.size());
    parser.set("num_instances", (int)bed_instance->model_instances.size());
    parser.set(
        std::string{ResultExport::BED_NUMBER_PLACEHOLDER},
        static_cast<int>(bed_instance->index())
    );
    set_printer_name(parser, project, *bed_instance);
    set_physical_printer_name(parser, project_interactor);

    // This line might throw PlaceholderParserError
    std::set<std::string> variables_read;
    result.filename = parser.process(output_filename_format, variables_read);
    result.uses_bed_number =
        variables_read.contains(std::string{ResultExport::BED_NUMBER_PLACEHOLDER});
    result.uses_printer_name =
        variables_read.contains(std::string{ResultExport::PRINTER_NAME_PLACEHOLDER});
    return result;
}

namespace {

ExportNameData
parse_export_name(const Biz::ProjectInteractor& project_interactor, const bool with_statistics)
{
    Domain::SelectionId project_id = project_interactor.selected_project_id();
    std::string project_name = project_interactor.get_project_save_name(project_id);
    const Domain::ConfigItem*
        item = project_interactor.preset_interactor().selected_printer_preset().print.config_box().items.find("output_filename_format");
    if (!item) {
        SPDLOG_ERROR("Failed to parse output filename: Failed to retrieve Config Item.");
        return {Technology::Fdm, project_name, {}};
    }
    // Create placeholder parser.
    // Feed it with selected presets and print statistics.
    std::string output_filename_format = item->get<std::string>();
    Domain::ConfigPack config = project_interactor.preset_interactor().selected_printer_preset().config();

    if (auto* fdm_config = std::get_if<Domain::ConfigPackFDM>(&config)) {        
        return ExportNameParser::parse_fdm_export_name(
            project_name,
            output_filename_format,
            *fdm_config,
            project_interactor,
            with_statistics
        );
    } else if (auto* sla_config = std::get_if<Domain::ConfigPackSLA>(&config)) {
        return ExportNameParser::parse_sla_export_name(
            project_name,
            output_filename_format,
            *sla_config,
            project_interactor,
            with_statistics
        );
    } else {
        SPDLOG_ERROR("Failed to parse output filename: Failed to retrieve a slicing result.");
    }
    return {Technology::Fdm, project_name, resolve_preferred_extension(output_filename_format)};
}

} // namespace

std::string
supported_gcode_extension(const std::string& extension, const bool binary_gcode_supported)
{
    if (!binary_gcode_supported && boost::iequals(extension, ".bgcode")) {
        return ".gcode";
    }
    return extension;
}

ExportNameData parse_export_name(const Biz::ProjectInteractor& project_interactor)
{
    return parse_export_name(project_interactor, true);
}

std::optional<ExportNameData>
parse_export_name_before_slicing(const Biz::ProjectInteractor& project_interactor)
{
    try {
        ExportNameData result = parse_export_name(project_interactor, false);
        if (result.filename.empty()) {
            return std::nullopt;
        }
        return result;
    } catch (const Slic3r::PlaceholderParserError&) {
        // The format uses the statistics of the slicing result, or it is invalid.
        return std::nullopt;
    }
}

ExportNameData error_state_export_name(const Biz::ProjectInteractor& project_interactor)
{
       Domain::SelectionId project_id = project_interactor.selected_project_id();
    std::string project_name = project_interactor.get_project_save_name(project_id);
    const Domain::ConfigItem*
        item = project_interactor.preset_interactor().selected_printer_preset().print.config_box().items.find("output_filename_format");
    if (!item) {
        SPDLOG_ERROR("Failed to parse output filename: Failed to retrieve Config Item.");
        return {Technology::Fdm, project_name, {}};
    }
    std::string output_filename_format = item->get<std::string>();
    Domain::ConfigPack config = project_interactor.preset_interactor().selected_printer_preset().config();

    if (const auto* fdm_config = std::get_if<Domain::ConfigPackFDM>(&config)) {
        return {
            Technology::Fdm,
            project_name,
            supported_gcode_extension(
                resolve_preferred_extension(output_filename_format),
                supports_binary_gcode(*fdm_config)
            )
        };
    } else if (std::get_if<Domain::ConfigPackSLA>(&config)) {
        return {Technology::Sla, project_name, resolve_preferred_extension(output_filename_format)};
    } else {
        SPDLOG_ERROR("Failed to figure output filename: Failed to retrieve a slicing result.");
    }
    return {Technology::Fdm, project_name, resolve_preferred_extension(output_filename_format)};
}

}
