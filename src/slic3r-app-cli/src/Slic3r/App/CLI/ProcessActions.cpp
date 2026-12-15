#include "Slic3r/App/CLI/ProcessActions.hpp"

#include "Slic3r/App/CLI/CLIPostProcessing.hpp"
#include "Slic3r/App/CLI/CLIRuntime.hpp"
#include "Slic3r/App/CLI/CLIUtils.hpp"
#include "Slic3r/App/CLI/OutputFileReservations.hpp"
#include "Slic3r/App/CLI/PluginPostProcess.hpp"
#include "Slic3r/App/CLI/ProcessTransform.hpp"
#include "Slic3r/App/CLI/ProfilesSharingUtils.hpp"
#include "Slic3r/App/ConfigModelDump.hpp"
#include "Slic3r/App/DisplayStrings.hpp"
#include "Slic3r/App/Init.hpp"
#include "Slic3r/App/PresetUpdater/PresetUpdaterCLI.hpp"
#include "Slic3r/App/Lua/PluginCliOps.hpp"
#include "Slic3r/Biz/Algorithms/Model.hpp"
#include "Slic3r/Biz/ArrangeInteractor.hpp"
#include "Slic3r/Biz/Config/ConfigFile.hpp"
#include "Slic3r/Biz/Config/ConfigSerialize.hpp"
#include "Slic3r/Biz/Config/SelectedPresetJson.hpp"
#include "Slic3r/Biz/Format/3mf.hpp"
#include "Slic3r/Biz/Format/OBJ.hpp"
#include "Slic3r/Biz/Format/ProjectFileConstants.hpp"
#include "Slic3r/Biz/Format/STL.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/Preset/IO/BundleLoader.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/ResultExport/BedExport.hpp"
#include "Slic3r/Biz/ResultExport/ExportNameParser.hpp"
#include "Slic3r/Biz/Slicing/SlicingInteractor.hpp"
#include "Slic3r/Biz/PresetUpdater/IPresetUpdaterResultListener.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Domain/BedInstance.hpp"
#include "Slic3r/Domain/FullConfigFDM.hpp"
#include "Slic3r/Domain/FullConfigSLA.hpp"
#include "Slic3r/Domain/ModelInstance.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/Preset/Bundle.hpp"
#include "Slic3r/Domain/Project.hpp"
#include "Slic3r/Domain/Workbench.hpp"
#include "Slic3r/Log.hpp"
#include "Slic3r/Semver.hpp"
#include "Slic3r/Version.hpp"

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <algorithm>
#include <chrono>
#include <set>
#include <sstream>
#include <string>
#include <future>
#include <optional>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <ranges>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <boost/algorithm/string.hpp>
#include <boost/filesystem.hpp>
#include <boost/nowide/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <boost/nowide/iostream.hpp>

#include <nlohmann/json.hpp>

namespace fs = boost::filesystem;

using namespace Slic3r;
using namespace Slic3r::Biz;

using Slic3r::Biz::Platform::PlatformServices;
using Slic3r::Biz::Platform::JobManager::IJobManagerStatusChangedListener;
using Slic3r::Biz::Preset::IO::BundlePaths;
using Slic3r::Biz::ResultExport::IResultExportFailedListener;
using Slic3r::Biz::Slicing::SlicingInteractor;
using Slic3r::Domain::BedInstance;
using Slic3r::Domain::ConfigContainer;
using Slic3r::Domain::ConfigPack;
using Slic3r::Domain::ConfigPackFDM;
using Slic3r::Domain::ConfigPackSLA;
using Slic3r::Domain::Model;
using Slic3r::Domain::PrinterTechnology;
using Slic3r::Domain::Project;
using Slic3r::Domain::SelectionId;
using Slic3r::Domain::SlicingId;
using Slic3r::Domain::Preset::Bundle;

namespace Slic3r::App::CLI {

namespace {

std::string format_slicing_errors(
    const std::vector<Slicing::Error>& slicing_errors, const Project& project
)
{
    std::ostringstream error_stream;
    for (const Slicing::Error& slicing_error : slicing_errors) {
        error_stream << to_display_string(slicing_error, project) << "\n";
    }

    if (slicing_errors.empty()) {
        error_stream << "Slicing failed.";
    }

    return error_stream.str();
}

struct PresetUpdaterApprovalListener : public Biz::PresetUpdater::IPresetUpdaterResultListener
{
    std::promise<bool> promise_approved;
    std::atomic<bool> resolved{false};

    void on_preset_updater_error(
        Biz::PresetUpdater::JobId,
        const std::string& body,
        Biz::PresetUpdater::PresetUpdaterReason
    ) override
    {
        if (!resolved.exchange(true)) {
            promise_approved.set_value(false);
        }
    }

    void on_preset_updater_forced_reconfigurations_list(
        Biz::PresetUpdater::JobId,
        const Biz::PresetUpdater::PresetUpdaterReconfigurationList& reconfigurations,
        const std::vector<Biz::PresetUpdater::PresetUpdaterWarning>& warnings) override
    {
        if (!resolved.exchange(true)) {
            promise_approved.set_value(reconfigurations.empty());
        }
    }

    void on_preset_updater_reconfigurations_list(
        Biz::PresetUpdater::JobId,
        const Biz::PresetUpdater::PresetUpdaterReconfigurationList&,
        const std::vector<Biz::PresetUpdater::PresetUpdaterWarning>&,
        Biz::PresetUpdater::VerboseStyle) override
    {
        // Empty on purpose. Only forced reconfigurations matters.
    }

    void on_preset_updater_status(
        Biz::PresetUpdater::JobId,
        const Biz::PresetUpdater::PresetUpdaterProgress&,
        Biz::PresetUpdater::VerboseStyle) override
    {
        // Ignored on purpose. Only forced reconfigurations matters.
    }

    void on_preset_updater_job_finished(
        Biz::PresetUpdater::JobId, Biz::PresetUpdater::JobState state) override
    {
        if (state == Biz::PresetUpdater::JobState::Succeeded) {
            return;
        }
        if (!resolved.exchange(true)) {
            promise_approved.set_value(false);
        }
    }
};

} // namespace

/**
 * @brief Tells whether @p path is an existing directory. A path that cannot be inspected, e.g. in a
 * directory without search permission, is not one: its output file fails later, when it is
 * reserved, after the sequential printing check of a --fail-on-sequential-collision run.
 */
static bool is_output_directory(const fs::path& path)
{
    boost::system::error_code error;
    return fs::is_directory(path, error);
}

static std::string output_filename_and_path(
    const Project& project,
    const ConfigContainer& config_container,
    const std::optional<std::string>& output_path
)
{
    const boost::filesystem::path model_proposed_filename_and_path{
        Algorithms::Model::propose_export_file_name_and_path(project.model())
    };

    const ConfigPack config_pack{config_container.build_print_config()};
    const std::string extension = [&config_pack]() -> std::string
    {
        if (std::holds_alternative<ConfigPackSLA>(config_pack)) {
            return ".sl1";
        } else {
            const ConfigPackFDM& config_pack_fdm = std::get<ConfigPackFDM>(config_pack);
            if (config_pack_fdm.printer.items.opt("binary_gcode").get<bool>()) {
                return ".bgcode";
            } else {
                return ".gcode";
            }
        }
    }();

    const boost::filesystem::path output_dir =
        [&output_path, &model_proposed_filename_and_path]() -> boost::filesystem::path
    {
        if (output_path.has_value()) {
            const boost::filesystem::path path(output_path.value());
            if (is_output_directory(path)) {
                return path;
            } else if (!path.parent_path().empty()) {
                return path.parent_path();
            }
        }

        if (!model_proposed_filename_and_path.parent_path().empty()) {
            return model_proposed_filename_and_path.parent_path();
        }

        return fs::current_path();
    }();

    const std::string filename =
        [&project, &output_path, &model_proposed_filename_and_path]() -> std::string
    {
        if (output_path.has_value()) {
            const boost::filesystem::path path(output_path.value());
            if (!is_output_directory(path) && !path.filename().empty()) {
                return path.filename().string();
            }
        }

        if (!project.file_name().empty()) {
            return project.file_name();
        }

        return model_proposed_filename_and_path.filename().string();
    }();

    return (output_dir / filename).replace_extension(extension).string();
}

namespace {

/**
 * @brief The output file of a bed named by the configuration (the output filename format).
 */
struct ConfiguredOutput
{
    fs::path path;
    /**
     * The extension of the name made from the output filename format, before the printer name or
     * the bed number was appended. It decides the format of the exported data, also when
     * --output names a file without a G-code extension.
     */
    std::string format_extension;
};

/**
 * @brief A bed to slice and export.
 */
struct BedExport
{
    size_t config_container_id{0};
    size_t bed_instance_id{0};
    /** The 1-based number of the bed, as shown in the user interface. */
    size_t bed_number{0};
    /** The name of the printer of the bed in output file names. */
    std::string printer_name;
    /** The bed in messages, as --bed selects it: N, or <printer name>:N with several printers. */
    std::string label;
    /** The failure of the bed. A failed bed is not sliced or exported any further. */
    std::optional<std::string> error;
    /** The bed was sliced, also when the slicing failed: its warnings are known. */
    bool sliced{false};
    /**
     * The output file of the bed cannot be created. The bed is not exported, but it is still
     * sliced with --fail-on-sequential-collision, which checks every bed.
     */
    std::optional<std::string> output_error;
    /**
     * The output file when --output names a file, the printer name and the bed number are
     * appended with several beds.
     */
    std::optional<fs::path> requested_path;
    /**
     * The G-code extension of requested_path, which decides the format of the exported data, as
     * the name of a file chosen in the desktop app does. Nothing for another extension.
     */
    std::optional<std::string> requested_format_extension;
    /**
     * The output file named by the configuration. It is made once: before slicing, or after
     * slicing when the format uses the slicing statistics.
     */
    std::optional<ConfiguredOutput> configured_output;

    /**
     * @brief Returns the file the bed is exported into, nothing while it is not known.
     */
    std::optional<fs::path> export_path() const
    {
        if (requested_path.has_value()) {
            return requested_path;
        }
        if (configured_output.has_value()) {
            return configured_output->path;
        }
        return std::nullopt;
    }

    /**
     * @brief Returns the extension deciding the format of the exported data, known once the
     * output file named by the configuration is.
     */
    std::string format_extension() const
    {
        return requested_format_extension.value_or(configured_output.value().format_extension);
    }
};

/**
 * @brief The beds of one project to slice and export.
 */
struct ProjectExport
{
    SelectionId project_id{0};
    /** Several beds of the project are exported, the output names have to carry the bed number. */
    bool several_beds{false};
    /**
     * The objects of the project are on the beds of several printers, the output names of several
     * beds have to carry the printer name.
     */
    bool several_printers{false};
    std::vector<BedExport> beds;
};

/**
 * @brief A printer (config container) of a project and its beds holding objects.
 */
struct PrinterBeds
{
    const ConfigContainer* config_container{nullptr};
    /** The name of the printer in output file names. */
    std::string name;
    /** The name of the printer given to --bed, see CLIRuntime::input_printer_preset_names(). */
    std::string selection_name;
    std::vector<std::reference_wrapper<const BedInstance>> occupied_beds;
};

} // namespace

/**
 * @brief Names the objects of the given instances, sorted and without duplicates.
 */
static std::string format_object_names(const Domain::ConstModelInstanceList& instances)
{
    std::set<std::string> object_names;
    for (const Domain::ModelInstance* model_instance : instances) {
        object_names.insert(model_instance->get_object()->name);
    }
    return boost::algorithm::join(object_names, ", ");
}

namespace {

/**
 * @brief The G-code format asked for by the file that --output names.
 */
struct RequestedGCodeFormat
{
    /** The G-code extension of the file (.gcode or .bgcode, in any case): it decides the format. */
    std::string extension;
    /**
     * The file names a binary G-code, but the printer does not support binary G-code
     * (binary_gcode): the export is refused.
     */
    bool binary_unsupported{false};
};

} // namespace

/**
 * @brief Returns the G-code format asked for by @p path, which --output names, for the printer of
 * @p config_container. Nothing for another extension or a printer without G-code: the output
 * filename format decides the format of the data then.
 */
static std::optional<RequestedGCodeFormat>
requested_gcode_format(const ConfigContainer& config_container, const fs::path& path)
{
    std::string extension = path.extension().string();
    if (!(boost::iequals(extension, ".gcode") || boost::iequals(extension, ".bgcode"))) {
        return std::nullopt;
    }
    const ConfigPack config_pack{config_container.build_print_config()};
    const ConfigPackFDM* config_pack_fdm = std::get_if<ConfigPackFDM>(&config_pack);
    if (config_pack_fdm == nullptr) {
        return std::nullopt;
    }
    const bool binary_gcode_supported =
        config_pack_fdm->printer.items.opt("binary_gcode").get<bool>();
    // An extension the printer does not support is the one ExportNameParser replaces.
    const bool binary_unsupported =
        ExportNameParser::supported_gcode_extension(extension, binary_gcode_supported) != extension;
    return RequestedGCodeFormat{
        .extension          = std::move(extension),
        .binary_unsupported = binary_unsupported,
    };
}

/**
 * @brief Plans the export of the beds of the selected project selected by --bed, or of all its
 * occupied beds.
 *
 * A bed holding objects partially outside of it is planned with its error, the other beds are
 * still exported.
 * @return The error preventing the export of the project.
 */
static std::optional<std::string>
plan_bed_exports(CLIRuntime& runtime, const MiscParams& misc, ProjectExport& project_export)
{
    const ProjectInteractor& project_interactor = runtime.project_interactor();
    const Project& project                      = project_interactor.selected_project();

    const Domain::ConstModelInstanceList instances_outside_of_beds =
        ResultExport::instances_outside_of_beds(project);
    if (!instances_outside_of_beds.empty()) {
        return "Some objects are not on any bed and would not be printed: "
            + format_object_names(instances_outside_of_beds)
            + ".";
    }

    // The beds of every printer are numbered from 1, the beds of several printers are told apart
    // by the printer name. --bed names the printers as the profile values do: as loaded, before
    // the profile options changed their printer presets. The output files are named by the
    // printers as they are.
    const std::vector<std::string> printer_names = ResultExport::printer_names(project);
    const std::vector<std::string>* const input_preset_names =
        runtime.input_printer_preset_names(project_interactor.selected_project_id());
    const std::vector<std::string> selection_preset_names = input_preset_names != nullptr
            && input_preset_names->size() == project.config_containers().size() ?
        *input_preset_names :
        ResultExport::printer_preset_names(project);
    const std::vector<std::string> selection_names =
        ResultExport::printer_names(selection_preset_names);
    std::vector<PrinterBeds> printers;
    std::vector<std::string> occupied_printer_names;
    for (size_t index = 0; index < project.config_containers().size(); ++index) {
        const ConfigContainer& config_container = *project.config_containers()[index];
        PrinterBeds printer;
        printer.config_container = &config_container;
        printer.name             = printer_names[index];
        printer.selection_name   = selection_names[index];
        printer.occupied_beds    = ResultExport::occupied_beds(config_container);
        if (!printer.occupied_beds.empty()) {
            occupied_printer_names.push_back(printer.selection_name);
        }
        printers.push_back(std::move(printer));
    }
    if (occupied_printer_names.empty()) {
        return "All objects are outside of the print volume.";
    }
    project_export.several_printers = occupied_printer_names.size() > 1;

    // The beds to export, ordered by the printers and their bed numbers.
    std::map<std::pair<size_t, size_t>, std::pair<const PrinterBeds*, const BedInstance*>> beds;
    const auto add_bed = [&printers, &beds](const PrinterBeds& printer, const BedInstance& bed)
    {
        const size_t printer_index = static_cast<size_t>(&printer - printers.data());
        beds.emplace(std::pair{printer_index, bed.index()}, std::pair{&printer, &bed});
    };
    if (misc.beds.empty()) {
        for (const PrinterBeds& printer : printers) {
            for (const BedInstance& bed : printer.occupied_beds) {
                add_bed(printer, bed);
            }
        }
    }
    for (const App::BedSelection& bed_selection : misc.beds) {
        const PrinterBeds* printer = nullptr;
        if (bed_selection.printer_name.has_value()) {
            std::variant<std::size_t, std::string> found = ResultExport::
                find_printer(selection_preset_names, bed_selection.printer_name.value());
            // The only printer is also named as it is after the profile options, as before.
            if (std::holds_alternative<std::string>(found)
                && printers.size() == 1
                && ResultExport::names_printer(project, bed_selection.printer_name.value()))
            {
                found = std::size_t{0};
            }
            if (std::string* error = std::get_if<std::string>(&found)) {
                return std::move(*error);
            }
            printer = &printers.at(std::get<std::size_t>(found));
        } else if (project_export.several_printers) {
            return "The project has objects on the beds of several printers ("
                + boost::algorithm::join(occupied_printer_names, ", ")
                + "). Select a bed as <printer name>:N, e.g. --bed \""
                + occupied_printer_names.front()
                + ":"
                + std::to_string(bed_selection.bed_number)
                + "\".";
        } else {
            printer = &*std::ranges::find_if(
                printers,
                [](const PrinterBeds& project_printer)
                { return !project_printer.occupied_beds.empty(); }
            );
        }

        const std::string bed_label = bed_selection.printer_name.has_value() ?
            printer->selection_name + ":" + std::to_string(bed_selection.bed_number) :
            std::to_string(bed_selection.bed_number);
        const auto bed_it           = std::ranges::find_if(
            printer->config_container->bed_instances(),
            [&bed_selection](const std::unique_ptr<BedInstance>& bed_instance)
            { return bed_instance->index() == bed_selection.bed_number; }
        );
        if (bed_it == printer->config_container->bed_instances().end()) {
            return "Bed "
                + bed_label
                + " does not exist, "
                + (bed_selection.printer_name.has_value() ?
                       "the printer " + printer->selection_name :
                       std::string{"the project"})
                + " has "
                + std::to_string(printer->config_container->bed_instances().size())
                + " bed(s).";
        }
        if (std::ranges::none_of(
                printer->occupied_beds,
                [&bed_it](const BedInstance& bed) { return &bed == bed_it->get(); }
            ))
        {
            return "Bed " + bed_label + " is empty.";
        }
        add_bed(*printer, **bed_it);
    }

    // A directory keeps the names made from the output filename format. An output path that cannot
    // be inspected is neither a directory nor a file name to add the bed suffix to: no bed is
    // exported into it. A path that does not exist is not an error, it is the file to create.
    boost::system::error_code output_lookup_error;
    const fs::file_status output_status = misc.output.has_value() ?
        fs::status(misc.output.value(), output_lookup_error) :
        fs::file_status{};
    if (output_status.type() == fs::file_not_found) {
        output_lookup_error.clear();
    }
    const bool output_is_directory =
        misc.output.has_value() && !output_lookup_error && fs::is_directory(output_status);
    const bool output_is_file =
        misc.output.has_value() && !output_is_directory && !output_lookup_error;
    project_export.several_beds = beds.size() > 1;
    // The format asked for by --output, per printer: it does not depend on the bed.
    std::map<const ConfigContainer*, std::optional<RequestedGCodeFormat>> requested_formats;
    for (const auto& [printer, bed] : beds | std::views::values) {
        BedExport& bed_export          = project_export.beds.emplace_back();
        bed_export.config_container_id = printer->config_container->id().id;
        bed_export.bed_instance_id     = bed->id().id;
        bed_export.bed_number          = bed->index();
        bed_export.printer_name        = printer->name;
        bed_export.label               = project_export.several_printers ?
                          printer->name + ":" + std::to_string(bed->index()) :
                          std::to_string(bed->index());
        if (output_lookup_error) {
            bed_export.output_error = "Cannot use the output path "
                + misc.output.value()
                + ": "
                + output_lookup_error.message()
                + ".";
        }
        if (output_is_file) {
            const fs::path output_path(misc.output.value());
            const auto [format_it, format_missing] =
                requested_formats.try_emplace(printer->config_container);
            if (format_missing) {
                format_it->second = requested_gcode_format(*printer->config_container, output_path);
            }
            const std::optional<RequestedGCodeFormat>& requested_format = format_it->second;
            // A binary G-code for a printer that cannot read it is refused before any output file
            // is reserved or written. The desktop app asks whether to save ASCII G-code instead.
            if (requested_format.has_value() && requested_format->binary_unsupported) {
                return "The output file "
                    + output_path.string()
                    + " is a binary G-code, but the printer "
                    + printer->selection_name
                    + " does not support binary G-code. Name the output with the .gcode "
                      "extension, or give --binary-gcode if the printer reads binary G-code.";
            }
            if (requested_format.has_value()) {
                bed_export.requested_format_extension = requested_format->extension;
            }
            bed_export.requested_path = project_export.several_beds ?
                ResultExport::with_bed_suffix(
                    output_path,
                    project_export.several_printers ?
                        std::optional<std::string_view>{printer->name} :
                        std::nullopt,
                    bed->index()
                ) :
                output_path;
        }

        const Domain::ConstModelInstanceList instances_partially_outside =
            ResultExport::instances_partially_outside(*bed);
        if (!instances_partially_outside.empty()) {
            bed_export.error =
                "Some objects are partially outside of the bed and would not be "
                "printed: "
                + format_object_names(instances_partially_outside)
                + ".";
        }
    }

    return std::nullopt;
}

/**
 * @brief Selects the bed, the output filename format and the configuration are those of the
 * selected bed.
 */
static void select_bed(CLIRuntime& runtime, const BedExport& bed_export)
{
    runtime.project_interactor().scene_interactor().bed_selection().select_one(
        {bed_export.config_container_id, bed_export.bed_instance_id}
    );
}

/**
 * @brief Returns the output file of the selected bed named by the configuration (the output
 * filename format), i.e. without --output naming a file.
 * @param name_data The name made from the output filename format, nothing when it is not known.
 */
static ConfiguredOutput configured_output_path(
    CLIRuntime& runtime,
    const std::optional<std::string>& output_path,
    const ProjectExport& project_export,
    const BedExport& bed_export,
    const std::optional<ExportNameParser::ExportNameData>& name_data
)
{
    const ProjectInteractor& project_interactor = runtime.project_interactor();
    ConfiguredOutput result{
        .path = output_filename_and_path(
            project_interactor.selected_project(),
            project_interactor.selected_config_container(),
            output_path
        )
    };

    const bool has_name = name_data.has_value() && !name_data->filename.empty();
    if (has_name) {
        result.path = result.path.parent_path() / name_data->filename;
    }
    result.format_extension = result.path.extension().string();

    // The format names the printer or the bed itself when it uses its placeholder.
    if (project_export.several_beds) {
        const bool append_printer_name =
            project_export.several_printers && !(has_name && name_data->uses_printer_name);
        const bool append_bed_number = !(has_name && name_data->uses_bed_number);
        std::optional<std::string_view> printer_name;
        if (append_printer_name) {
            printer_name = bed_export.printer_name;
        }
        std::optional<std::size_t> bed_number;
        if (append_bed_number) {
            bed_number = bed_export.bed_number;
        }
        result.path = ResultExport::with_bed_suffix(result.path, printer_name, bed_number);
    }
    return result;
}

/**
 * @brief Returns the output file of the selected bed named by the configuration when it is known
 * before slicing, i.e. when the output filename format does not use the slicing statistics.
 */
static std::optional<ConfiguredOutput> configured_output_path_before_slicing(
    CLIRuntime& runtime,
    const std::optional<std::string>& output_path,
    const ProjectExport& project_export,
    const BedExport& bed_export
)
{
    const std::optional<ExportNameParser::ExportNameData> name_data =
        ExportNameParser::parse_export_name_before_slicing(runtime.project_interactor());
    if (!name_data.has_value()) {
        return std::nullopt;
    }
    return configured_output_path(runtime, output_path, project_export, bed_export, name_data);
}

/**
 * @brief Returns the output file of the selected bed named by the configuration after slicing.
 */
static ConfiguredOutput configured_output_path_after_slicing(
    CLIRuntime& runtime,
    const std::optional<std::string>& output_path,
    const ProjectExport& project_export,
    const BedExport& bed_export
)
{
    std::optional<ExportNameParser::ExportNameData> name_data;
    try {
        name_data = ExportNameParser::parse_export_name(runtime.project_interactor());
    } catch (const Slic3r::PlaceholderParserError& parser_error) {
        boost::nowide::cerr
            << "Failed to parse output filename: "
            << parser_error.what()
            << std::endl;
    }

    return configured_output_path(runtime, output_path, project_export, bed_export, name_data);
}

/**
 * @brief Checks that the known output files of the beds to export are distinct files. A bed whose
 * output file cannot be created fails. The reservations end before this returns, nothing is left
 * behind for the writers.
 * @return The error when two beds would be exported into one file.
 */
static std::optional<std::string> check_output_files(std::vector<ProjectExport>& project_exports)
{
    OutputFileReservations reservations;
    for (ProjectExport& project_export : project_exports) {
        for (BedExport& bed_export : project_export.beds) {
            const std::optional<fs::path> path = bed_export.export_path();
            if (bed_export.error.has_value()
                || bed_export.output_error.has_value()
                || !path.has_value())
            {
                continue;
            }

            const OutputFileReservations::Result result = reservations.reserve(path.value());
            switch (result.status) {
            case OutputFileReservations::Status::Reserved:
                break;
            case OutputFileReservations::Status::Collision:
                return "Several beds or input files would be exported into the same file "
                    + path->string()
                    + ".";
            case OutputFileReservations::Status::Failed:
                bed_export.output_error =
                    "Cannot create the output file " + path->string() + ": " + result.error + ".";
                break;
            }
        }
    }
    return std::nullopt;
}

/**
 * @brief Slices the selected bed and waits for the result.
 * @return The error of slicing.
 */
static std::optional<std::string>
slice_selected_bed(CLIRuntime& runtime, const BedExport& bed_export)
{
    ProjectInteractor& project_interactor = runtime.project_interactor();
    SlicingInteractor& slicing_interactor = project_interactor.slicing_interactor();
    StatusCache& status_cache             = project_interactor.status_cache();

    const SlicingId slicing_id = project_interactor.selected_bed_slicing_id();
    const std::function<bool()> terminal_status_predicate = [&status_cache, slicing_id]()
    {
        const std::optional<Slicing::Status> current_status = status_cache.get_status(slicing_id);
        return current_status.has_value()
            && (current_status->code == Slicing::StatusCode::Empty
                || current_status->code == Slicing::StatusCode::Removed
                || current_status->code == Slicing::StatusCode::Finished
                || current_status->code == Slicing::StatusCode::InvalidData);
    };

    slicing_interactor.slice_bed(slicing_id);
    runtime.wait_until(terminal_status_predicate);

    const Slicing::Status current_status = status_cache.get_status(slicing_id).value();
    if (current_status.code == Slicing::StatusCode::Empty) {
        return "All objects are outside of the print volume.";
    } else if (current_status.code == Slicing::StatusCode::Removed) {
        return "The slicing input of bed " + bed_export.label + " was removed.";
    } else if (current_status.code == Slicing::StatusCode::InvalidData) {
        return format_slicing_errors(current_status.errors, project_interactor.selected_project());
    }

    ASSERT(current_status.code == Slicing::StatusCode::Finished);
    return std::nullopt;
}

/**
 * @brief Prints the warnings of the `on_export` entry points of the post-processors of an export
 * (spec E06, 10).
 */
struct ExportWarningsPrinter final : public Biz::ResultExport::IResultExportWarningsListener
{
    /** "Bed N: " when several beds are exported, empty otherwise. */
    std::string prefix;

    void on_result_export_warnings(const std::vector<std::string>& warnings) override
    {
        for (const std::string& warning : warnings) {
            boost::nowide::cerr
                << "Warning: "
                << prefix
                << "Post-processor "
                << warning
                << std::endl;
        }
    }
};

/**
 * @brief Exports the slicing result of the selected bed into its output file.
 * @param other_outputs The output files of the other beds of the run, which a post-processor must
 * not rename the output to.
 * @param several_beds Several beds are exported, the messages name the bed.
 * @return The error of the export.
 */
static std::optional<std::string> export_selected_bed(
    CLIRuntime& runtime,
    const BedExport& bed_export,
    const std::vector<fs::path>& other_outputs,
    const bool several_beds,
    fs::path& written_path
)
{
    ProjectInteractor& project_interactor = runtime.project_interactor();

    PlatformServices& platform_services = PlatformServices::instance();
    ExportWarningsPrinter warnings_printer;
    if (several_beds) {
        warnings_printer.prefix = "Bed " + bed_export.label + ": ";
    }
    project_interactor.result_export_interactor()
        .add_listener<Biz::ResultExport::IResultExportWarningsListener>(&warnings_printer);
    // A post-processor may rename the output (spec E06, 7.6): --output naming a file wins, another
    // name is used unless another bed is written into it.
    std::optional<fs::path> renamed_path;
    project_interactor.set_renamed_export_policy(
        [&](const fs::path& planned, const fs::path& renamed) -> tl::expected<fs::path, std::string>
        {
            std::vector<std::string> warnings;
            tl::expected<fs::path, std::string> decided = decide_renamed_output(
                planned,
                renamed,
                bed_export.requested_path.has_value(),
                other_outputs,
                warnings
            );
            for (const std::string& warning : warnings) {
                boost::nowide::cerr
                    << "Warning: "
                    << warnings_printer.prefix
                    << warning
                    << std::endl;
            }
            if (decided.has_value()) {
                renamed_path = decided.value();
            }
            return decided;
        }
    );
    ExportFinishedJobManagerStatusListener export_finished_listener;
    platform_services.job_manager().add_listener<IJobManagerStatusChangedListener>(
        &export_finished_listener
    );
    // No export job is started when the result cannot be prepared for the export.
    project_interactor.result_export_interactor().add_listener<IResultExportFailedListener>(
        &export_finished_listener
    );

    // Formats storing their own name inside (SL1) get the one of the requested output, not the one
    // of the output filename format.
    std::string job_name;
    if (bed_export.requested_path.has_value()) {
        job_name = bed_export.requested_path->stem().string();
    }
    // A relative path is relative to the working directory, also when it is a bare file name.
    const fs::path export_path = bed_export.export_path().value();
    project_interactor.do_result_export(
        project_interactor.selected_bed_slicing_id(),
        fs::absolute(export_path),
        job_name,
        // The format of the data follows the G-code extension of the name given by --output,
        // otherwise the configuration. An empty extension is a format too (ASCII G-code), not the
        // lack of one.
        bed_export.format_extension()
    );

    runtime.wait_until([&export_finished_listener]()
                       { return export_finished_listener.export_finished; });
    platform_services.job_manager().remove_listener<IJobManagerStatusChangedListener>(
        &export_finished_listener
    );
    project_interactor.result_export_interactor().remove_listener<IResultExportFailedListener>(
        &export_finished_listener
    );
    project_interactor.result_export_interactor()
        .remove_listener<Biz::ResultExport::IResultExportWarningsListener>(&warnings_printer);
    project_interactor.set_renamed_export_policy(nullptr);

    if (export_finished_listener.export_error.has_value()) {
        return export_finished_listener.export_error;
    }

    // Named as given, relative to the working directory, also after a rename.
    const fs::path exported_path = renamed_path.has_value() ?
        export_path.parent_path() / renamed_path->filename() :
        export_path;
    written_path                 = renamed_path.value_or(fs::absolute(export_path));
    boost::nowide::cout << "Slicing result exported to " << exported_path.string() << std::endl;
    return std::nullopt;
}

static bool has_profile_sharing_action(const InitParams& init_params)
{
    return init_params.action.query_printer_models
        || init_params.action.query_print_tool_filament_profiles;
}

bool has_full_config_from_profiles(const InitParams& init_params)
{
    const InputParams& input = init_params.input;

    const auto has_value = [](const std::vector<std::string>& values)
    {
        return std::ranges::any_of(values, [](const std::string& value) { return !value.empty(); });
    };

    return !has_profile_sharing_action(init_params)
        && (has_value(input.print_profile_presets)
            || !input.material_profile_presets.empty()
            || !input.tool_profile_presets.empty()
            || has_value(input.printer_profile_presets));
}

std::optional<int> process_profiles_sharing(CLIRuntime& runtime, const InitParams& init_params)
{
    if (!has_profile_sharing_action(init_params)) {
        return std::nullopt;
    }

    const Bundle& preset_bundle = runtime.project_interactor().workbench().preset_bundle();

    std::string ret;
    if (init_params.action.query_printer_models) {
        ret = get_json_printer_models(preset_bundle);
    } else if (init_params.action.query_print_tool_filament_profiles) {
        if (init_params.input.printer_profile_presets.size() > 1) {
            boost::nowide::cerr
                << "query-print-tool-filament-profiles error: This action takes one 'printer-profile' option"
                << std::endl;
            return EXIT_FAILURE;
        }
        if (!init_params.input.printer_profile_presets.empty()) {
            const std::string& printer_profile = init_params.input.printer_profile_presets.front();
            ret = get_json_print_tool_filament_profiles(preset_bundle, printer_profile);
            if (ret.empty()) {
                boost::nowide::cerr
                    << "query-print-tool-filament-profiles error: Printer profile '"
                    << printer_profile
                    << "' wasn't found among installed printers."
                    << std::endl
                    << "Or the request can be wrong."
                    << std::endl;
                return EXIT_FAILURE;
            }
        } else {
            boost::nowide::cerr
                << "query-print-tool-filament-profiles error: This action requires set 'printer-profile' option"
                << std::endl;
            return EXIT_FAILURE;
        }
    }

    if (ret.empty()) {
        boost::nowide::cerr << "Wrong request" << std::endl;
        return EXIT_FAILURE;
    }

    // use --output when available
    if (init_params.misc.output.has_value()) {
        const std::string& cmdline_param = init_params.misc.output.value();
        // if we were supplied a directory, use it and append our automatically generated filename
        boost::filesystem::path cmdline_path(cmdline_param);
        boost::filesystem::path proposed_path =
            boost::filesystem::path(resources_dir()) / "out.json";
        if (boost::filesystem::is_directory(cmdline_path)) {
            proposed_path = (cmdline_path / proposed_path.filename());
        } else if (cmdline_path.extension().empty()) {
            proposed_path = cmdline_path.replace_extension("json");
        } else {
            proposed_path = cmdline_path;
        }

        const std::string file = proposed_path.string();
        boost::nowide::ofstream c;
        c.open(file, std::ios::out | std::ios::trunc);
        c << ret << std::endl;
        c.close();
        if (!c) {
            boost::nowide::cerr
                << "Cannot write the output for your request into "
                << file
                << std::endl;
            return EXIT_FAILURE;
        }

        boost::nowide::cout << "Output for your request is written into " << file << std::endl;
    } else {
        boost::nowide::cout << ret;
    }

    return EXIT_SUCCESS;
}

std::optional<int> process_plugin_subcommand(CLIRuntime& runtime, InitParams& init_params)
{
    if (auto* action = std::get_if<PluginInitActionParams>(&init_params.action.subcommand_action)) {
        Lua::plugin_init(*action);
        return EXIT_SUCCESS;
    }
    if (auto* action = std::get_if<PluginKeygenActionParams>(&init_params.action.subcommand_action)) {
        Lua::plugin_keygen(*action);
        return EXIT_SUCCESS;
    }
    if (auto* action = std::get_if<PluginSignActionParams>(&init_params.action.subcommand_action)) {
        Lua::plugin_sign(*action);
        return EXIT_SUCCESS;
    }
    if (const auto* action =
            std::get_if<PluginPostProcessActionParams>(&init_params.action.subcommand_action))
    {
        return plugin_post_process(*action, init_params.misc, runtime.preset_bundle());
    }

    return std::nullopt;
}

namespace IO {
enum ExportFormat : int
{
    OBJ,
    STL,
    // SVG,
    TMF,
    Gcode
};
} // namespace IO

static std::string
output_filepath(const Project& project, IO::ExportFormat format, const std::string& cmdline_param)
{
    std::string ext;
    switch (format) {
    case IO::OBJ:
        ext = ".obj";
        break;
    case IO::STL:
        ext = ".stl";
        break;
    case IO::TMF:
        ext = ".3mf";
        break;
    default:
        assert(false);
        break;
    };

    boost::filesystem::path proposed_path = boost::filesystem::path(
        Algorithms::Model::propose_export_file_name_and_path(project.model(), ext)
    );

    if (!project.file_name().empty() && !proposed_path.parent_path().empty()) {
        proposed_path = proposed_path.parent_path() / (project.file_name() + ext);
    }

    // use --output when available
    if (!cmdline_param.empty()) {
        // if we were supplied a directory, use it and append our automatically generated filename
        boost::filesystem::path cmdline_path(cmdline_param);
        if (boost::filesystem::is_directory(cmdline_path)) {
            proposed_path = cmdline_path / proposed_path.filename();
        } else {
            proposed_path = cmdline_path;
        }
    }

    return proposed_path.string();
}

static bool export_projects(
    CLIRuntime& runtime,
    const std::vector<SelectionId>& project_ids,
    IO::ExportFormat format,
    const std::string& cmdline_param
)
{
    ProjectInteractor& project_interactor = runtime.project_interactor();

    // Several inputs (without --merge) must not be exported into one file. The reservations end
    // before writing, the writers create their files themselves.
    std::vector<std::string> paths;
    {
        OutputFileReservations reservations;
        for (const SelectionId project_id : project_ids) {
            const std::string path =
                output_filepath(project_interactor.project(project_id), format, cmdline_param);
            const OutputFileReservations::Result result = reservations.reserve(path);
            if (result.status == OutputFileReservations::Status::Collision) {
                boost::nowide::cerr
                    << "Several input files would be exported into the same file "
                    << path
                    << ". Nothing was exported."
                    << std::endl;
                return false;
            } else if (result.status == OutputFileReservations::Status::Failed) {
                boost::nowide::cerr
                    << "Cannot create the output file "
                    << path
                    << ": "
                    << result.error
                    << ". Nothing was exported."
                    << std::endl;
                return false;
            }
            paths.push_back(path);
        }
    }

    for (size_t project_index = 0; project_index < project_ids.size(); ++project_index) {
        const SelectionId project_id = project_ids[project_index];
        Project& project             = project_interactor.project(project_id);
        const std::string& path      = paths[project_index];
        bool success                 = false;
        switch (format) {
        case IO::OBJ: {
            success = store_obj(path.c_str(), &project.model());
            break;
        }
        case IO::STL: {
            success = store_stl(path, Algorithms::Model::flatten_to_mesh(project.model()), true);
            break;
        }
        case IO::TMF: {
            project_interactor.select_project(project_id);
            const ProjectSaveResult result = project_interactor.save_selected_project(
                boost::filesystem::path{path},
                Store3mfParam{.fullpath_sources = false}
            );
            success = result.saved;
            if (!success) {
                boost::nowide::cerr << result.error << std::endl;
            }
            break;
        }
        default: {
            assert(false);
            break;
        }
        }

        if (success) {
            boost::nowide::cout << "File exported to " << path << std::endl;
        } else {
            boost::nowide::cerr << "File export to " << path << " failed" << std::endl;
            return false;
        }
    }

    return true;
}

/**
 * @brief Prints the model statistics (--info) of every project.
 */
static bool perform_model_info(CLIRuntime& runtime, const std::vector<SelectionId>& project_ids)
{
    if (project_ids.empty()) {
        boost::nowide::cerr << "Cannot show info for empty projects." << std::endl;
        return false;
    }

    ProjectInteractor& project_interactor = runtime.project_interactor();
    for (const SelectionId project_id : project_ids) {
        Algorithms::Model::print_info(project_interactor.project(project_id).model());
    }

    return true;
}

/**
 * @brief Dumps the configuration model (--dump-json-model) into a JSON file.
 */
static bool perform_config_model_dump(const MiscParams& misc)
{
    const std::string json_path = misc.config_model_json_file.value_or("config-model.json");
    if (!dump_config_model(json_path)) {
        boost::nowide::cerr
            << "Cannot write the configuration schema into "
            << json_path
            << std::endl;
        return false;
    }

    return true;
}

/**
 * @brief Generates the binary preset bundle cache (--generate-preset-cache) in
 * data_dir()/cache/bundle_cache.
 */
static bool perform_preset_cache_generation(CLIRuntime& runtime)
{
    try {
        // Strip build metadata from Slic3r::VERSION so that build server builds produce a cache
        // compatible with local debug builds.
        Semver semver(Slic3r::VERSION);
        semver.set_metadata(nullptr);

        const std::string cache_file =
            fs::path(fs::path(Slic3r::data_dir()) / "cache" / "bundle_cache").string();
        const bool serialized = Preset::IO::serialize_bundle(
            cache_file,
            runtime.project_interactor().workbench().preset_bundle(),
            BundlePaths::make_standard_runtime(),
            semver.to_string()
        );
        if (!serialized) {
            boost::nowide::cerr << "Failed to generate preset cache " << cache_file << std::endl;
            return false;
        }

        boost::nowide::cout << "Preset cache generated: " << cache_file << std::endl;
    } catch (const std::exception& ex) {
        boost::nowide::cerr << "Failed to generate preset cache: " << ex.what() << std::endl;
        return false;
    }

    return true;
}

/**
 * @brief Saves the selected configuration (--save) as the configuration file of PrusaSlicer 3.0,
 * the same file File > Export > Export Config of the desktop application writes (see
 * Biz::Config::write_configuration_file()).
 */
static bool perform_configuration_save(CLIRuntime& runtime, const MiscParams& misc)
{
    const std::string config_save_path =
        misc.output.has_value() ? misc.output.value() : "config.json";

    const tl::expected<void, std::string> written = Config::write_configuration_file(
        runtime.project_interactor().selected_config_container(),
        fs::path(config_save_path)
    );
    if (!written.has_value()) {
        boost::nowide::cerr
            << "Cannot write the configuration into "
            << config_save_path
            << ": "
            << written.error()
            << std::endl;
        return false;
    }

    return true;
}

/**
 * @brief Exports the model of every project (--export-stl/--export-obj/--export-3mf).
 */
static bool perform_model_exports(
    CLIRuntime& runtime,
    const InitParams& init_params,
    const std::vector<SelectionId>& project_ids
)
{
    if (project_ids.empty()) {
        boost::nowide::cerr << "Cannot export empty projects." << std::endl;
        return false;
    }

    const ActionParams& action = init_params.action;
    const std::string output =
        init_params.misc.output.has_value() ? init_params.misc.output.value() : "";

    if (action.export_stl) {
        if (!export_projects(runtime, project_ids, IO::STL, output)) {
            return false;
        }
    }

    if (action.export_obj) {
        if (!export_projects(runtime, project_ids, IO::OBJ, output)) {
            return false;
        }
    }

    if (action.export_3mf) {
        if (!export_projects(runtime, project_ids, IO::TMF, output)) {
            return false;
        }
    }

    return true;
}

/**
 * @brief Passes the model and the configuration of the selected bed to its slicing process.
 * @return The error when the bed cannot be found.
 */
static std::optional<std::string>
update_selected_bed_process(CLIRuntime& runtime, const BedExport& bed_export)
{
    ProjectInteractor& project_interactor = runtime.project_interactor();
    Project& project                      = project_interactor.selected_project();

    const BedInstance* bed_instance = project.find_bed_instance_by_id(
        project_interactor.selected_bed_slicing_id().bed_instance_id
    );
    if (bed_instance == nullptr || bed_instance->id().id != bed_export.bed_instance_id) {
        return "Bed " + bed_export.label + " cannot be selected.";
    }

    const ConfigContainer& config_container = project_interactor.selected_config_container();
    project_interactor.slicing_interactor().update_process(
        project.model(),
        project.metadata(),
        project_interactor
            .slicing_preset_metadata(project_interactor.selected_project_id(), config_container),
        config_container.build_print_config(),
        *bed_instance
    );
    return std::nullopt;
}

/**
 * @brief Prints the sequential collisions, the failures of the sequential collision check, the
 * conflicts of G-code paths of different objects, the warnings of the G-code post-processors and
 * the layer heights and extrusion widths out of the usual range for the nozzle, of the sliced beds,
 * also of those that failed later. The desktop app shows them as slicing warnings.
 * @return Whether there is any sequential collision or failure of its check.
 */
static bool
report_collision_warnings(CLIRuntime& runtime, const std::vector<ProjectExport>& project_exports)
{
    ProjectInteractor& project_interactor = runtime.project_interactor();
    bool found                            = false;
    for (const ProjectExport& project_export : project_exports) {
        project_interactor.select_project(project_export.project_id);
        for (const BedExport& bed_export : project_export.beds) {
            if (!bed_export.sliced) {
                continue;
            }
            select_bed(runtime, bed_export);
            const std::optional<Slicing::Status> status =
                project_interactor.status_cache()
                    .get_status(project_interactor.selected_bed_slicing_id());
            if (!status.has_value()) {
                continue;
            }
            for (const Slicing::Warning& warning : status->warrnings) {
                const bool sequential = warning.code == Slicing::WarningCode::SequentialCollision
                    || warning.code == Slicing::WarningCode::SequentialCollisionCheckFailed;
                if (!sequential
                    && warning.code != Slicing::WarningCode::GCodeConflict
                    && warning.code != Slicing::WarningCode::PostProcessor
                    && warning.code != Slicing::WarningCode::LayerHeightAboveNozzleDiameter
                    && warning.code != Slicing::WarningCode::FirstLayerHeightAboveNozzleDiameter
                    && warning.code != Slicing::WarningCode::ExtrusionWidthAboveUsual)
                {
                    continue;
                }
                found = found || sequential;
                boost::nowide::cerr << "Warning: ";
                if (project_export.several_beds) {
                    boost::nowide::cerr << "Bed " << bed_export.label << ": ";
                }
                boost::nowide::cerr
                    << to_display_string(warning, project_interactor.selected_project())
                    << std::endl;
            }
        }
    }
    return found;
}

/**
 * @brief Slices every project and exports the result (--slice/--export-gcode/
 * --export-sla), one file per bed.
 *
 * Nothing is written before the output files of all beds are known and none of them collide:
 * names known before slicing are checked before slicing, the rest after all beds are sliced.
 */
static int perform_slicing_exports(
    CLIRuntime& runtime,
    const InitParams& init_params,
    const std::vector<SelectionId>& project_ids,
    const std::vector<SelectionId>& arranged_project_ids,
    const std::map<SelectionId, CheckedSequentialArranges>& checked_arranges
)
{
    const ActionParams& action               = init_params.action;
    const TransformParams& transform         = init_params.transform;
    const std::optional<std::string>& output = init_params.misc.output;
    ProjectInteractor& project_interactor    = runtime.project_interactor();

    // Prepare every project and plan its beds first, so that nothing is exported when any of them
    // cannot be exported.
    std::vector<ProjectExport> project_exports;
    for (const SelectionId project_id : project_ids) {
        project_interactor.select_project(project_id);

        // If all objects have defined instances, their relative positions will be
        // honored when printing (they will be only centered, unless --dont-arrange
        // is supplied).
        if (!transform.dont_arrange.has_value() || !transform.dont_arrange.value()) {
            // Every project that arranges sequentially was arranged, or checked, before anything
            // was written, where a failed arrange fails the run with
            // exit_code_sequential_arrange_failed. The model exports may be written by now, so the
            // arrange here must not fail: when it does, it is an internal error.
            const bool allow_rotations{transform.arrange_rotations.value_or(false)};
            bool arranged{true};
            if (const auto checked = checked_arranges.find(project_id);
                checked != checked_arranges.end())
            {
                // The final arrange was checked before anything was written: apply its result
                // instead of solving again, which could fail now. Nothing changed the model since,
                // so the result applies as checked.
                arranged = apply_checked_arrange_and_wait(
                    runtime,
                    project_id,
                    allow_rotations,
                    checked->second
                );
            } else if (std::ranges::find(arranged_project_ids, project_id)
                       == arranged_project_ids.end())
            {
                // The ordinary arrange, which cannot fail.
                arranged = !arranges_sequentially(runtime, project_id)
                    && arrange_and_wait(runtime, project_id, allow_rotations);
            }
            if (!arranged) {
                boost::nowide::cerr
                    << "Internal error: Slicing could not obtain or apply the checked arrange for "
                       "sequential printing. Nothing was sliced."
                    << std::endl;
                return EXIT_FAILURE;
            }
            if (transform.center.has_value()) {
                center_selected_project_beds_around_point(runtime, transform.center.value());
            }
        }

        ProjectExport& project_export = project_exports.emplace_back();
        project_export.project_id     = project_id;
        if (const std::optional<std::string> plan_error =
                plan_bed_exports(runtime, init_params.misc, project_export))
        {
            boost::nowide::cerr << plan_error.value() << std::endl;
            return EXIT_FAILURE;
        }

        // Every bed is sliced with the configuration of its printer.
        for (const BedExport& bed_export : project_export.beds) {
            const ConfigContainer* config_container =
                project_interactor.selected_project()
                    .find_config_container(bed_export.config_container_id);
            ASSERT(config_container != nullptr);
            const PrinterTechnology printer_technology =
                config_container->selected_preset().technology();
            if (action.export_gcode && printer_technology == PrinterTechnology::SLA) {
                boost::nowide::cerr
                    << "Error: Cannot export G-code for an SLA configuration."
                    << std::endl;
                return EXIT_FAILURE;
            } else if (action.export_sla && printer_technology == PrinterTechnology::FFF) {
                boost::nowide::cerr
                    << "Error: Cannot export SLA slices for an FFF configuration."
                    << std::endl;
                return EXIT_FAILURE;
            }
        }

        // The slicing processes know the extruders of their bed, the output filename format may
        // use them.
        for (BedExport& bed_export : project_export.beds) {
            if (bed_export.error.has_value()) {
                continue;
            }
            select_bed(runtime, bed_export);
            bed_export.error = update_selected_bed_process(runtime, bed_export);
            if (!bed_export.error.has_value()) {
                // The name is made once: made again later, it could differ, e.g. by the time.
                bed_export.configured_output = configured_output_path_before_slicing(
                    runtime,
                    output,
                    project_export,
                    bed_export
                );
            }
        }
    }

    // Output files known before slicing. A strict run checks them only after the sequential
    // printing check, so that no output problem hides a collision.
    const bool fail_on_sequential_collision =
        init_params.misc.fail_on_sequential_collision.value_or(false);
    if (!fail_on_sequential_collision) {
        if (const std::optional<std::string> collision = check_output_files(project_exports)) {
            boost::nowide::cerr << collision.value() << " Nothing was exported." << std::endl;
            return EXIT_FAILURE;
        }
    }

    // Slice every bed, a failing bed does not stop the other ones.
    for (ProjectExport& project_export : project_exports) {
        project_interactor.select_project(project_export.project_id);
        for (BedExport& bed_export : project_export.beds) {
            // A strict run also checks a bed that cannot be exported.
            if (bed_export.error.has_value()
                || (bed_export.output_error.has_value() && !fail_on_sequential_collision))
            {
                continue;
            }
            select_bed(runtime, bed_export);
            bed_export.sliced = true;
            bed_export.error  = slice_selected_bed(runtime, bed_export);
            // A bed that failed is not exported, it does not collide with any other one.
            if (!bed_export.error.has_value() && !bed_export.configured_output.has_value()) {
                bed_export.configured_output = configured_output_path_after_slicing(
                    runtime,
                    output,
                    project_export,
                    bed_export
                );
            }
        }
    }

    // A sequential collision is a warning, as in the desktop app, unless the run is strict. It is
    // checked first, so that no other failure of a bed hides it. A conflict of G-code paths is
    // always only a warning.
    if (report_collision_warnings(runtime, project_exports) && fail_on_sequential_collision) {
        boost::nowide::cerr
            << "Nothing was exported because of the sequential printing check "
               "(--fail-on-sequential-collision)."
            << std::endl;
        return exit_code_sequential_collision;
    }

    // All output files are known now.
    if (const std::optional<std::string> collision = check_output_files(project_exports)) {
        boost::nowide::cerr << collision.value() << " Nothing was exported." << std::endl;
        return EXIT_FAILURE;
    }

    // The output files of the beds to export, those already written as they were written (a
    // post-processor may have renamed them), so that no rename overwrites another output.
    std::map<const BedExport*, fs::path> outputs;
    for (const ProjectExport& project_export : project_exports) {
        for (const BedExport& bed_export : project_export.beds) {
            if (!bed_export.error.has_value() && !bed_export.output_error.has_value()) {
                if (const std::optional<fs::path> path = bed_export.export_path()) {
                    outputs.emplace(&bed_export, fs::absolute(path.value()));
                }
            }
        }
    }

    bool success = true;
    for (ProjectExport& project_export : project_exports) {
        project_interactor.select_project(project_export.project_id);

        std::vector<std::string> failed_beds;
        for (BedExport& bed_export : project_export.beds) {
            if (!bed_export.error.has_value()) {
                bed_export.error = bed_export.output_error;
            }
            if (!bed_export.error.has_value()) {
                select_bed(runtime, bed_export);
                std::vector<fs::path> other_outputs;
                for (const auto& [other, path] : outputs) {
                    if (other != &bed_export) {
                        other_outputs.push_back(path);
                    }
                }
                fs::path written_path;
                bed_export.error = export_selected_bed(
                    runtime,
                    bed_export,
                    other_outputs,
                    project_export.several_beds,
                    written_path
                );
                if (bed_export.error.has_value()) {
                    // Nothing was written for the bed.
                    outputs.erase(&bed_export);
                } else {
                    outputs.insert_or_assign(&bed_export, written_path);
                }
            }
            if (!bed_export.error.has_value()) {
                continue;
            }

            if (project_export.several_beds) {
                boost::nowide::cerr << "Bed " << bed_export.label << ": ";
            }
            boost::nowide::cerr << bed_export.error.value() << std::endl;
            failed_beds.push_back(bed_export.label);
        }

        if (!failed_beds.empty()) {
            success = false;
            if (project_export.several_beds) {
                boost::nowide::cerr
                    << "Export of bed(s) "
                    << boost::algorithm::join(failed_beds, ", ")
                    << " failed."
                    << std::endl;
            }
        }
    }

    return success ? EXIT_SUCCESS : EXIT_FAILURE;
}

/**
 * @brief Runs the preset updater actions (--preset-updater-*).
 */
static void perform_preset_updater_actions(
    CLIRuntime& runtime,
    const ActionParams& action,
    const MiscParams& misc
)
{
    if (!misc.loglevel && !log_level_from_env()) {
        Slic3r::set_log_level(Slic3r::LogLevel::Critical);
    }

    const std::string additional_data =
        misc.output.has_value() ? misc.output.value() : std::string();

    // Every method of PresetUpdaterInteractor works only on data in the filesystem.
    PresetUpdaterCLI preset_updater_cli(runtime.project_interactor().preset_updater_interactor());
    preset_updater_cli.start(action, additional_data);
    runtime.wait_until([&preset_updater_cli]() { return preset_updater_cli.has_result(); });
}

int process_actions(
    CLIRuntime& runtime,
    const InitParams& init_params,
    const std::vector<SelectionId>& project_ids
)
{
    if (!init_params.action.has_any_action()) {
        return EXIT_SUCCESS;
    }

    const ActionParams& action = init_params.action;
    const MiscParams& misc     = init_params.misc;

    // These files are written before the slicing, so they would be written also when the slicing
    // finds a collision.
    if (misc.fail_on_sequential_collision.value_or(false)
        && (action.configuration_save
            || action.export_stl
            || action.export_obj
            || action.export_3mf
            || action.dump_json_model
            || action.generate_preset_cache))
    {
        boost::nowide::cerr
            << "Error: --fail-on-sequential-collision cannot be combined with --save, "
               "--export-stl, --export-obj, --export-3mf, --export-config-schema or "
               "--generate-preset-cache."
            << std::endl;
        return EXIT_FAILURE;
    }

    // A failed arrange for sequential printing fails the run without any output
    // (exit_code_sequential_arrange_failed), whatever the actions. So for the projects that
    // arrange sequentially, the final arrange runs here, after all transforms and before anything
    // is written: for the slicing (the arrange before slicing) and for --merge and --duplicate,
    // whose own arrange came before the other transforms and did not decide. Nothing arranges
    // with --dont-arrange (given, or implied by a loaded 3MF).
    //
    // An explicit placement (--center, --align-xy, --duplicate-grid) wins for the model exports:
    // they keep the layout of the transforms, as without the sequential arrange. The final arrange
    // then only checks that the arrange succeeds, changing nothing, and keeps its result. The
    // slicing applies that result after the model exports, where it arranged before, without
    // solving again: the solver has a timeout, so a second solve could fail after the model
    // exports.
    const TransformParams& transform = init_params.transform;
    const bool slicing               = action.slice || action.export_gcode || action.export_sla;
    const bool explicit_placement    = has_explicit_placement(transform);
    std::vector<SelectionId> arranged_project_ids;
    std::map<SelectionId, CheckedSequentialArranges> checked_arranges;
    if (!transform.dont_arrange.value_or(false)
        && (slicing || transform.merge.value_or(false) || transform.duplicate.has_value()))
    {
        Biz::ProjectInteractor& project_interactor = runtime.project_interactor();
        const SelectionId selected_project_id      = project_interactor.selected_project_id();
        const bool allow_rotations                 = transform.arrange_rotations.value_or(false);
        for (const SelectionId project_id : project_ids) {
            if (!arranges_sequentially(runtime, project_id)) {
                continue;
            }
            project_interactor.select_project(project_id);
            if (explicit_placement) {
                std::optional<CheckedSequentialArranges> checked{
                    check_sequential_arrange_and_wait(runtime, project_id, allow_rotations)
                };
                if (!checked) {
                    return exit_code_sequential_arrange_failed;
                }
                checked_arranges.emplace(project_id, std::move(*checked));
                continue;
            }
            if (!arrange_and_wait(runtime, project_id, allow_rotations)) {
                return exit_code_sequential_arrange_failed;
            }
            arranged_project_ids.push_back(project_id);
        }
        if (!project_ids.empty()) {
            project_interactor.select_project(selected_project_id);
        }
        if (const SequentialArrangeTestHooks& hooks{sequential_arrange_test_hooks()};
            hooks.on_gate_passed)
        {
            hooks.on_gate_passed(checked_arranges);
        }
    }

    if (action.model_info) {
        if (!perform_model_info(runtime, project_ids)) {
            return EXIT_FAILURE;
        }
    }

    if (action.dump_json_model) {
        if (!perform_config_model_dump(misc)) {
            return EXIT_FAILURE;
        }
    }

    if (action.generate_preset_cache) {
        if (!perform_preset_cache_generation(runtime)) {
            return EXIT_FAILURE;
        }
    }

    if (action.configuration_save) {
        if (!perform_configuration_save(runtime, misc)) {
            return EXIT_FAILURE;
        }
    }

    if (action.export_stl || action.export_obj || action.export_3mf) {
        if (!perform_model_exports(runtime, init_params, project_ids)) {
            return EXIT_FAILURE;
        }
    }

    if (action.slice || action.export_gcode || action.export_sla) {
        // No input file was given, or none of them could be loaded.
        if (project_ids.empty()) {
            boost::nowide::cerr << "Cannot slice empty projects." << std::endl;
            return EXIT_FAILURE;
        }

        Biz::ProjectInteractor& project_interactor = runtime.project_interactor();
        Biz::Platform::IMainThreadDispatcher& dispatcher = runtime.dispatcher();

        PresetUpdaterApprovalListener approval_listener;
        project_interactor.preset_updater_interactor().add_listener<Biz::PresetUpdater::IPresetUpdaterResultListener>(&approval_listener);

        struct ScopedListenerGuard {
            Biz::PresetUpdater::PresetUpdaterInteractor& interactor;
            PresetUpdaterApprovalListener& listener;
            ~ScopedListenerGuard() {
                interactor.remove_listener<Biz::PresetUpdater::IPresetUpdaterResultListener>(&listener);
            }
        } listener_guard{project_interactor.preset_updater_interactor(), approval_listener};

        project_interactor.preset_updater_interactor().check_forced_reconfigurations();

        std::future<bool> future_approval = approval_listener.promise_approved.get_future();
        bool is_approved = false;

        try {
            const auto timeout_limit = std::chrono::steady_clock::now() + std::chrono::seconds(30);
            bool timed_out = false;

            while (future_approval.wait_for(std::chrono::milliseconds(100)) != std::future_status::ready) {
                dispatcher.dispatch_enqueued();

                if (std::chrono::steady_clock::now() > timeout_limit) {
                    SPDLOG_ERROR("Timeout waiting for preset updater approval. Aborting loop.");
                    timed_out = true;
                    break;
                }
            }

            if (!timed_out) {
                is_approved = future_approval.get();
            }
        } catch (const std::future_error& e) {
            SPDLOG_ERROR("Future error during preset updater check (promise likely abandoned): {}", e.what());
        }

        if (!is_approved) {
            boost::nowide::cerr << "Execution blocked: Pending forced preset reconfigurations or updater error."
                << std::endl
                << "Run --preset-update-list to list these reconfigurations or --preset-update to install."
                << std::endl;
            return EXIT_FAILURE;
        }

        if (const int exit_code = perform_slicing_exports(
                runtime,
                init_params,
                project_ids,
                arranged_project_ids,
                checked_arranges
            );
            exit_code != EXIT_SUCCESS)
        {
            return exit_code;
        }
    }

    if (action.has_preset_updater_action()) {
        perform_preset_updater_actions(runtime, action, misc);
        return EXIT_SUCCESS;
    }

    return EXIT_SUCCESS;
}
} // namespace Slic3r::App::CLI
