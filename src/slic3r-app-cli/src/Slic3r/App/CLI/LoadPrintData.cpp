#include "Slic3r/App/CLI/LoadPrintData.hpp"

#include "Slic3r/App/CLI/CLIRuntime.hpp"
#include "Slic3r/App/CLI/CLIUtils.hpp"
#include "Slic3r/App/CLI/ConfigOptionSelection.hpp"
#include "Slic3r/App/CLI/ProcessActions.hpp"
#include "Slic3r/App/CLI/ProcessTransform.hpp"
#include "Slic3r/App/CLI/ProfilePresetSelection.hpp"
#include "Slic3r/App/Init.hpp"
#include "Slic3r/Biz/Algorithms/Point.hpp"
#include "Slic3r/Biz/Config/ConfigFile.hpp"
#include "Slic3r/Biz/Config/ConfigLoad.hpp"
#include "Slic3r/Biz/Config/LegacyConfigImport.hpp"
#include "Slic3r/Biz/FileLoadingLogic.hpp"
#include "Slic3r/Biz/IMessageDialogProvider.hpp"
#include "Slic3r/Biz/Format/ResultLoad3mf.hpp"
#include "Slic3r/Biz/Preset/IO/PresetMetadataLegacyLoader.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/Preset/ProjectPresetView.hpp"
#include "Slic3r/Biz/ResultExport/BedExport.hpp"
#include "Slic3r/Domain/Bed.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/Project.hpp"
#include "Slic3r/Domain/TemplateUtils.hpp"
#include "Slic3r/Log.hpp"

#include <algorithm>
#include <cstddef>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <boost/algorithm/string/predicate.hpp>
#include <boost/filesystem.hpp>
#include <boost/nowide/iostream.hpp>

#include <nlohmann/json.hpp>

using Slic3r::Biz::IProjectsChangedListener;
using Slic3r::Biz::ProjectInteractor;
using Slic3r::Biz::Config::PresetAndConfig;
using Slic3r::Biz::Preset::PresetInteractor;
using Slic3r::Domain::BedInstance;
using Slic3r::Domain::BedRef;
using Slic3r::Domain::ConfigContainer;
using Slic3r::Domain::ConfigItem;
using Slic3r::Domain::ConfigLocation;
using Slic3r::Domain::ConfigPack;
using Slic3r::Domain::ConfigPackFDM;
using Slic3r::Domain::ConfigPackSLA;
using Slic3r::Domain::ConstFindResult;
using Slic3r::Domain::FDMConfigLocation;
using Slic3r::Domain::Model;
using Slic3r::Domain::PrinterTechnology;
using Slic3r::Domain::Project;
using Slic3r::Domain::SelectionId;
using Slic3r::Domain::SLAConfigLocation;
using Slic3r::Domain::Vec2d;
using Slic3r::Domain::Preset::HwPrinterConfig;
using Slic3r::Domain::Preset::SelectedPreset;

using namespace Slic3r::Biz;

namespace Slic3r::App::CLI {

static std::optional<PresetAndConfig> load_config_file(const std::string& file_path)
{
    // Only Config::load_preset_and_config() creates a PresetAndConfig, there is no empty one.
    // Config::load_configuration_file() adds the virtual extruders to it.
    std::optional<tl::expected<PresetAndConfig, std::string>> preset_and_config;
    try {
        std::ifstream file(file_path);
        if (!file.is_open()) {
            boost::nowide::cerr
                << "Error while reading JSON config from "
                << file_path
                << std::endl;
            return std::nullopt;
        }

        nlohmann::ordered_json json_document;
        file >> json_document;
        preset_and_config.emplace(Config::load_configuration_file(json_document));
    } catch (const std::exception& exception) {
        boost::nowide::cerr
            << "Error while reading config file \""
            << file_path
            << "\": "
            << exception.what()
            << std::endl;
        return std::nullopt;
    }

    if (!preset_and_config->has_value()) {
        boost::nowide::cerr << file_path << ": " << preset_and_config->error() << std::endl;
        return std::nullopt;
    }

    return std::move(preset_and_config->value());
}

/**
 * @brief Imports configurations of PrusaSlicer 2.x as one configuration, on the printer of the
 * preset bundle matching their printer model. The values that are not imported as they were are
 * listed on the standard error output.
 */
static std::optional<PresetAndConfig>
load_legacy_config_files(const CLIRuntime& runtime, const std::vector<std::string>& file_paths)
{
    std::optional<LegacyConfigImport> imported;
    try {
        imported.emplace(import_legacy_config_files(file_paths));
    } catch (const std::exception& exception) {
        boost::nowide::cerr
            << "Error while importing the PrusaSlicer 2.x configuration: "
            << exception.what()
            << std::endl;
        return std::nullopt;
    }

    const std::string report{format_legacy_import_report(imported->report)};
    if (!report.empty()) {
        boost::nowide::cerr
            << "The PrusaSlicer 2.x configuration was imported with these differences:\n"
            << report
            << std::flush;
    }

    tl::expected<PresetAndConfig, Biz::Preset::IO::LegacyPresetError> preset_and_config{
        tl::unexpected{Biz::Preset::IO::LegacyPresetError{}}
    };
    std::optional<Biz::Preset::IO::LegacyMmuVariant> mmu_variant;
    try {
        preset_and_config = Biz::Preset::IO::make_legacy_preset_and_config(
            imported->metadata,
            imported->config,
            runtime.preset_bundle(),
            &mmu_variant
        );
    } catch (const std::exception& exception) {
        preset_and_config =
            tl::unexpected{Biz::Preset::IO::LegacyPresetError{.message = exception.what()}};
    }
    if (!preset_and_config.has_value()) {
        const Biz::Preset::IO::LegacyPresetError& error = preset_and_config.error();
        if (error.kind == Biz::Preset::IO::LegacyPresetError::Kind::NoPrinterProfile) {
            // The message names the printer (#658).
            boost::nowide::cerr
                << "Cannot use the PrusaSlicer 2.x configuration: "
                << error.message
                << " "
                << Biz::Preset::IO::legacy_printer_way_out(
                       Biz::Preset::IO::LegacyConfigSource::CommandLineConfiguration
                   )
                << std::endl;
            return std::nullopt;
        }
        boost::nowide::cerr
            << "Cannot use the PrusaSlicer 2.x configuration for the printer model \""
            << imported->metadata.printer_model
            << "\": "
            << error.message
            << std::endl;
        return std::nullopt;
    }
    if (mmu_variant.has_value()) {
        boost::nowide::cerr
            << Biz::Preset::IO::describe_legacy_mmu_variant(imported->metadata, *mmu_variant)
            << std::endl;
    }
    return std::move(preset_and_config.value());
}

/**
 * @brief Loads the configuration files given with --load: one JSON configuration of
 * PrusaSlicer 3.0, or one or more configurations of PrusaSlicer 2.x (told apart by the content).
 */
static std::optional<PresetAndConfig>
load_config_files(const CLIRuntime& runtime, const std::vector<std::string>& file_paths)
{
    std::size_t legacy_count{0};
    for (const std::string& file_path : file_paths) {
        try {
            if (is_legacy_config_file(file_path)) {
                ++legacy_count;
            }
        } catch (const std::exception& exception) {
            boost::nowide::cerr
                << "Error while reading config file \""
                << file_path
                << "\": "
                << exception.what()
                << std::endl;
            return std::nullopt;
        }
    }

    if (legacy_count == file_paths.size()) {
        return load_legacy_config_files(runtime, file_paths);
    }
    if (file_paths.size() > 1) {
        boost::nowide::cerr
            << "A JSON configuration cannot be combined with another --load, only "
               "configurations of PrusaSlicer 2.x can."
            << std::endl;
        return std::nullopt;
    }
    return load_config_file(file_paths.front());
}

/**
 * @brief Creates a new project from a preset built from the given metadata and configuration.
 *
 * @return ID of the created project, or std::nullopt on failure.
 */
static std::optional<SelectionId>
add_project_with_selected_preset(CLIRuntime& runtime, const PresetAndConfig& preset_and_config)
{
    const tl::expected<SelectionId, std::string> project_id =
        runtime.project_interactor().new_project_with_preset(preset_and_config);

    if (!project_id.has_value()) {
        boost::nowide::cerr << project_id.error() << std::endl;
        return std::nullopt;
    }

    return project_id.value();
}

/**
 * @brief Loads the geometry of the given file into a new project.
 *
 * @return ID of the created project, or std::nullopt when the file should be skipped.
 */
static std::optional<SelectionId> load_geometry_project(
    CLIRuntime& runtime,
    const std::string& input_file,
    const std::optional<PresetAndConfig>& base_preset_config
)
{
    ProjectInteractor& project_interactor = runtime.project_interactor();

    tl::expected<Model, std::string> model_data =
        FileLoadingLogic::read_model_from_file(input_file, nullptr);
    if (!model_data.has_value()) {
        boost::nowide::cerr << "Error: " + model_data.error() << std::endl;
        return std::nullopt;
    }

    if (model_data.value().objects.empty()) {
        boost::nowide::cerr << "Error: file is empty: " << input_file << std::endl;
        return std::nullopt;
    }

    std::optional<SelectionId> project_id;
    if (base_preset_config.has_value()) {
        project_id = add_project_with_selected_preset(runtime, base_preset_config.value());
        if (!project_id.has_value()) {
            return std::nullopt;
        }
    } else {
        project_id = project_interactor.new_project();
    }

    project_interactor.scene_interactor().add_new_objects(model_data.value().objects);

    return project_id;
}

/**
 * @brief Applies the preset and configuration to the selected config container.
 *
 * @return False when the presets could not be registered for the selected project.
 */
static bool apply_preset_and_config(CLIRuntime& runtime, const PresetAndConfig& preset_and_config)
{
    ProjectInteractor& project_interactor = runtime.project_interactor();
    PresetInteractor& preset_interactor   = project_interactor.preset_interactor();

    // The presets have to be registered in the project before they can be selected.
    SelectedPreset preset_to_select = preset_and_config.make_selected_preset();
    const tl::expected<void, std::string> registration_result =
        preset_interactor.load_selected_preset_from_3mf(
            project_interactor.selected_project_id(),
            preset_to_select
        );

    if (!registration_result.has_value()) {
        boost::nowide::cerr
            << "Error while applying the loaded configuration: "
            << registration_result.error()
            << std::endl;
        return false;
    }

    preset_interactor
        .select_printer_preset(preset_to_select.hw_config.id, preset_to_select.printer.id);
    preset_interactor.select_print_preset(preset_to_select.print.id);

    for (size_t tool_idx = 0; tool_idx < preset_to_select.tools.size(); ++tool_idx) {
        preset_interactor.select_tool_print_preset(tool_idx, preset_to_select.tools[tool_idx].id);
    }

    for (size_t slot_idx = 0; slot_idx < preset_to_select.materials.size(); ++slot_idx) {
        preset_interactor.select_material_preset(slot_idx, preset_to_select.materials[slot_idx].id);
    }

    // The project settings are not part of the presets, so they are copied separately.
    std::visit(
        Domain::overloaded{
            [&project_interactor](const ConfigPackFDM& config_pack_fdm)
            {
                ConfigContainer& config_container = project_interactor.selected_config_container();
                config_container.project_settings() = config_pack_fdm.project;
                // Those of the configuration file replace those of the project; a file without
                // any keeps those of the project, which its objects may use.
                if (!config_pack_fdm.virtual_extruders.empty()) {
                    config_container.virtual_extruders() = config_pack_fdm.virtual_extruders;
                }
            },
            [&project_interactor](const ConfigPackSLA& config_pack_sla)
            {
                project_interactor.selected_config_container().sla_project_settings() =
                    config_pack_sla.sla_project_settings;
            }
        },
        preset_and_config.config_pack()
    );

    return true;
}

namespace {

/**
 * @brief Prints the notices of loading a project on the error output (e.g. the printer a project of
 * PrusaSlicer 2.x is loaded as). Asks nothing: a question gets no answer, so the loading goes on as
 * without a dialog provider.
 */
class LoadNoticePrinter : public Slic3r::Biz::IMessageDialogProvider
{
public:
    void show_yesno_dialog(const std::string&, const std::string&, const YesNoCallback&) override {}
    void show_rich_yesno_dialog(
        const std::string&,
        const std::string&,
        const std::string&,
        const YesNoCallback&,
        const CheckBoxCheckedCallback&
    ) override
    {}
    void show_yesnocancel_dialog(const std::string&, const std::string&, const Button&, const Button&, const Button&)
        override
    {}
    void show_info_dialog(const std::string& text, const std::string&, bool) override
    {
        boost::nowide::cerr << m_input_file << ": " << text << std::endl;
    }
    void show_warning_dialog(const std::string& text, const std::string&) override
    {
        boost::nowide::cerr << m_input_file << ": " << text << std::endl;
    }
    void show_error_dialog(const std::string&, const std::string&) override {}
    std::optional<Slic3r::Biz::StepLoadDialogResult> show_load_step_dialog(
        const std::string&,
        double linear_precision,
        double angle_precision,
        bool
    ) override
    {
        return Slic3r::Biz::StepLoadDialogResult{
            .linear_precision = linear_precision,
            .angle_precision  = angle_precision,
        };
    }

    explicit LoadNoticePrinter(std::string input_file) : m_input_file{std::move(input_file)} {}

private:
    std::string m_input_file;
};

} // namespace

/**
 * @brief Loads the geometry and configuration of the given 3MF file into a new project.
 *
 * @param base_preset_config Preset and configuration applied over the configuration of the loaded project.
 * @return ID of the loaded project, or std::nullopt on failure.
 */
static std::optional<SelectionId> load_3mf_project(
    CLIRuntime& runtime,
    const std::string& input_file,
    const std::optional<PresetAndConfig>& base_preset_config
)
{
    ProjectInteractor& project_interactor = runtime.project_interactor();

    SPDLOG_INFO("Loading project from the 3MF file {}.", input_file);

    ProjectLoadResultListener load_result_listener;
    project_interactor.add_listener<IProjectsChangedListener>(&load_result_listener);

    // The CLI has no dialog provider; the notices of this loading are printed.
    LoadNoticePrinter load_notice_printer{input_file};
    project_interactor.set_dialog_provider(&load_notice_printer);
    project_interactor.load_project(boost::filesystem::path{input_file});
    runtime.wait_until([&load_result_listener]() { return load_result_listener.finished(); });
    project_interactor.set_dialog_provider(nullptr);

    project_interactor.remove_listener<IProjectsChangedListener>(&load_result_listener);

    if (load_result_listener.load_error.has_value()) {
        boost::nowide::cerr
            << input_file
            << ": "
            << load_result_listener.load_error.value()
            << std::endl;
        return std::nullopt;
    }

    SPDLOG_INFO(
        "Project from the 3MF file {} was loaded as project {}.",
        input_file,
        load_result_listener.loaded_project_id.value()
    );

    if (base_preset_config.has_value()) {
        // The configuration options name the printers of the file, not the one of --load.
        runtime.set_loaded_printer_preset_names(
            load_result_listener.loaded_project_id.value(),
            ResultExport::printer_preset_names(
                project_interactor.project(load_result_listener.loaded_project_id.value())
            )
        );
        if (!apply_preset_and_config(runtime, base_preset_config.value())) {
            return std::nullopt;
        }
    }

    return load_result_listener.loaded_project_id;
}

/**
 * @brief Reads the project of a 3MF file without loading it, to see its printers.
 *
 * @param declared_printer_count Set to the number of printers the file declares when the file
 * can be read, also when it then fails to convert to a project.
 * @param error Set to the error when the file cannot be read as a project.
 * @return Nothing when the file cannot be read as a project.
 */
static std::optional<Project> read_input_project(
    CLIRuntime& runtime,
    const std::string& input_file,
    std::optional<std::size_t>& declared_printer_count,
    std::string& error
)
{
    try {
        return FileLoadingLogic::load_file_as_project(
            boost::filesystem::path{input_file},
            runtime.project_interactor().workbench().preset_bundle(),
            nullptr,
            declared_printer_count
        );
    } catch (const Loaded3MFException& exception) {
        error = exception.issue.msg;
    } catch (const std::exception& exception) {
        error = exception.what();
    } catch (...) {
        error = "Unknown error.";
    }
    SPDLOG_INFO("The 3MF file {} is not read as a project: {}", input_file, error);
    return std::nullopt;
}

/**
 * @brief Returns the printer preset name of the printer of @p config_container, read from a
 * project file, as loading the project names it: by the installed printer configuration of the
 * same values, if there is one (see PresetInteractor::load_selected_preset_from_3mf()).
 */
static std::string
loaded_printer_preset_name(CLIRuntime& runtime, const ConfigContainer& config_container)
{
    HwPrinterConfig hw_config = config_container.selected_preset().hw_config;
    if (!runtime.project_interactor().preset_interactor().migrate_hw_config(hw_config).has_value())
    {
        // Loading the project fails too.
        return hw_config.name;
    }
    // A loaded project has no printer configurations of its own yet.
    const Biz::Preset::RuntimePresets no_runtime_presets;
    const Biz::Preset::HwPrinterConfigProjectView
        printer_configs{runtime.preset_bundle(), no_runtime_presets};
    const HwPrinterConfig* same_hw_config = printer_configs.find_with_same_values(hw_config);
    return same_hw_config != nullptr ? same_hw_config->name : hw_config.name;
}

/**
 * @brief Assigns the profile options to the printers of @p project.
 *
 * @param project The project whose printers the profile options may name, nullptr for an input
 * without printers.
 * @param printer_preset_names The printer preset names the profile options name the printers of
 * @p project by.
 * @param selected_printer The index of the selected printer of @p project.
 * @return Nothing when the profile options are wrong, the error is printed. The warnings about
 * values naming a printer holding no objects are printed.
 */
static std::optional<std::vector<PrinterProfilePresets>> assign_profiles(
    const InitParams& init_params,
    const Project* project,
    const std::vector<std::string>& printer_preset_names,
    const std::size_t selected_printer
)
{
    std::vector<std::string> warnings;
    tl::expected<std::vector<PrinterProfilePresets>, std::string> assigned =
        App::assign_profile_presets(
            init_params.input,
            project,
            printer_preset_names,
            selected_printer,
            &warnings
        );
    if (!assigned.has_value()) {
        boost::nowide::cerr
            << "Error while loading config from profiles: "
            << assigned.error()
            << std::endl;
        return std::nullopt;
    }
    for (const std::string& warning : warnings) {
        boost::nowide::cerr << "Warning: " << warning << std::endl;
    }
    return std::move(assigned.value());
}

/**
 * @brief Loads the input files, a project for every file.
 *
 * @param profile_presets The profile presets of every loaded project, when profiles are given.
 */
static bool process_input_files(
    CLIRuntime& runtime,
    std::vector<SelectionId>& project_ids,
    std::vector<std::vector<PrinterProfilePresets>>& profile_presets,
    const InitParams& init_params,
    const std::optional<PresetAndConfig>& base_preset_config
)
{
    const bool profiles_requested = has_full_config_from_profiles(init_params);

    for (const std::string& input_file : init_params.input.input_files) {
        if (boost::starts_with(input_file, "prusaslicer://")) {
            continue;
        }

        if (!boost::filesystem::exists(input_file)) {
            boost::nowide::cerr << "No such file: " << input_file << std::endl;
            return false;
        }

        try {
            const bool is_project_file = FileLoadingLogic::is_project_file(input_file);

            // With profiles, a project of several printers keeps its printers, the profiles are
            // given per printer. A project of one printer is loaded as geometry with the printer
            // of the profiles, as is a 3MF whose printers cannot be read.
            std::optional<Project> input_project;
            if (profiles_requested && is_project_file) {
                std::optional<std::size_t> declared_printer_count;
                std::string read_error;
                input_project =
                    read_input_project(runtime, input_file, declared_printer_count, read_error);
                if (!input_project.has_value() && declared_printer_count.value_or(0) > 1) {
                    // Loading the geometry would drop the printers of the project.
                    boost::nowide::cerr << input_file << ": " << read_error << std::endl;
                    return false;
                }
            }
            const bool keeps_printers =
                input_project.has_value() && input_project->config_containers().size() > 1;

            std::optional<SelectionId> project_id;
            std::optional<std::vector<PrinterProfilePresets>> project_profile_presets;
            if (profiles_requested && !keeps_printers) {
                // The values and --bed name the printer read from the file as the loaded project
                // names it, also after the profiles changed it.
                std::optional<std::vector<std::string>> input_printer_preset_names;
                if (input_project.has_value() && input_project->config_containers().size() == 1) {
                    const std::string name = loaded_printer_preset_name(
                        runtime,
                        *input_project->config_containers().front()
                    );
                    input_printer_preset_names = std::vector<std::string>{name};
                }
                // The values may name the printer read from the file, which is the selected one.
                project_profile_presets = assign_profiles(
                    init_params,
                    input_printer_preset_names.has_value() ? &input_project.value() : nullptr,
                    input_printer_preset_names.value_or(std::vector<std::string>{}),
                    0
                );
                if (!project_profile_presets.has_value()) {
                    return false;
                }
                // Released before the file is read again.
                input_project.reset();

                // We have a full bunch of options from profiles set, so just load a geometry.
                project_id = load_geometry_project(runtime, input_file, base_preset_config);
                if (!project_id.has_value()) {
                    continue;
                }
                if (input_printer_preset_names.has_value()) {
                    runtime.set_input_printer_preset_names(
                        project_id.value(),
                        std::move(input_printer_preset_names.value())
                    );
                }
            } else if (!is_project_file) {
                project_id = load_geometry_project(runtime, input_file, base_preset_config);
                if (!project_id.has_value()) {
                    continue;
                }
            } else {
                // Released before the file is read again.
                input_project.reset();

                project_id = load_3mf_project(runtime, input_file, base_preset_config);
                if (!project_id.has_value()) {
                    return false;
                }
                ProjectInteractor& project_interactor = runtime.project_interactor();
                const Project& project = project_interactor.project(project_id.value());
                // The values and --bed name the printers of the loaded project (with the printer
                // presets matched to the installed ones), before the profiles change them.
                runtime.set_input_printer_preset_names(
                    project_id.value(),
                    ResultExport::printer_preset_names(project)
                );
                if (keeps_printers) {
                    project_interactor.select_project(project_id.value());
                    const auto selected_it = std::ranges::find_if(
                        project.config_containers(),
                        [&project_interactor](const std::unique_ptr<ConfigContainer>& container)
                        {
                            return container->id().id
                                == project_interactor.selected_config_container().id().id;
                        }
                    );
                    project_profile_presets = assign_profiles(
                        init_params,
                        &project,
                        ResultExport::printer_preset_names(project),
                        static_cast<std::size_t>(selected_it - project.config_containers().begin())
                    );
                    if (!project_profile_presets.has_value()) {
                        return false;
                    }
                }
            }

            project_ids.push_back(project_id.value());
            if (project_profile_presets.has_value()) {
                profile_presets.push_back(std::move(project_profile_presets.value()));
            }
        } catch (const std::exception& exception) {
            boost::nowide::cerr << input_file << ": " << exception.what() << std::endl;
            return false;
        }
    }

    return true;
}

/**
 * @brief Selects the profile presets for the printers of the selected project.
 */
static bool apply_profile_presets(
    CLIRuntime& runtime,
    const std::vector<PrinterProfilePresets>& profile_presets
)
{
    ProjectInteractor& project_interactor = runtime.project_interactor();
    const SelectionId selected_config_container_id =
        project_interactor.selected_config_container().id().id;
    const bool several_printers =
        project_interactor.selected_project().config_containers().size() > 1;

    for (const PrinterProfilePresets& printer_profile_presets : profile_presets) {
        if (printer_profile_presets.printer_index.has_value()) {
            project_interactor.select_config_container(
                project_interactor.selected_project()
                    .config_containers()
                    .at(printer_profile_presets.printer_index.value())
                    ->id()
                    .id
            );
        }
        const std::optional<std::string> selection_error = select_profile_presets_by_name(
            project_interactor.preset_interactor(),
            printer_profile_presets.request
        );
        project_interactor.select_config_container(selected_config_container_id);

        if (selection_error.has_value()) {
            boost::nowide::cerr
                << "Error while loading config from profiles"
                << (several_printers && printer_profile_presets.printer_index.has_value() ?
                        " for the printer " + printer_profile_presets.printer_name :
                        std::string{})
                << ": "
                << selection_error.value()
                << std::endl;
            return false;
        }
    }

    return true;
}

static void apply_overriding_config_value(
    PresetInteractor& preset_interactor,
    const ConfigItem& config_item_override,
    const ConfigLocation& override_location,
    const size_t slot_idx
)
{
    ConfigItem override_item{config_item_override.def(), override_location};
    preset_interactor.set_item_value(override_item, config_item_override.value(), {slot_idx});
    preset_interactor.set_item_override(override_item, true, slot_idx);
}

static size_t
overriding_config_slot_count(const ConfigLocation& location, const HwPrinterConfig& hw_config)
{
    if (const FDMConfigLocation* fdm_location = std::get_if<FDMConfigLocation>(&location)) {
        if (*fdm_location == FDMConfigLocation::Tool) {
            return hw_config.tool_count;
        }
        if (*fdm_location == FDMConfigLocation::Filament) {
            return hw_config.material_slot_count();
        }
    } else if (const SLAConfigLocation* sla_location = std::get_if<SLAConfigLocation>(&location)) {
        if (*sla_location == SLAConfigLocation::Material) {
            return 1;
        }
    }

    return 0;
}

static bool
apply_config_overrides(CLIRuntime& runtime, const std::vector<ConfigItem>& config_overrides)
{
    ProjectInteractor& project_interactor = runtime.project_interactor();
    PresetInteractor& preset_interactor   = project_interactor.preset_interactor();
    ConfigContainer& config_container     = project_interactor.selected_config_container();

    const PrinterTechnology selected_technology = config_container.selected_preset().technology();

    for (const ConfigItem& config_item_override : config_overrides) {
        const ConfigLocation& location = config_item_override.def().location;
        const std::string& option_name = config_item_override.def().name;

        // Tool/Filament overrides are applied to every slot.
        size_t slot_count = 1;

        if (selected_technology == PrinterTechnology::FFF) {
            if (!std::holds_alternative<FDMConfigLocation>(location)) {
                boost::nowide::cerr
                    << "Error: PrinterTechnology::FFF doesn't contains configuration key: "
                        + option_name
                    << std::endl;
                continue;
            }

            const FDMConfigLocation& fdm_location = std::get<FDMConfigLocation>(location);
            if (fdm_location == FDMConfigLocation::Project) {
                config_container.project_settings()
                    .items.opt(option_name)
                    .set(config_item_override.value());
                continue;
            }

            if (fdm_location != FDMConfigLocation::Printer
                && fdm_location != FDMConfigLocation::Print
                && fdm_location != FDMConfigLocation::Tool
                && fdm_location != FDMConfigLocation::Filament)
            {
                boost::nowide::cerr
                    << "Error: Unsupported location of configuration key: " + option_name
                    << std::endl;
                continue;
            }

            const HwPrinterConfig& hw_config = config_container.selected_preset().hw_config;
            if (fdm_location == FDMConfigLocation::Tool) {
                slot_count = hw_config.tool_count;
            } else if (fdm_location == FDMConfigLocation::Filament) {
                slot_count = hw_config.material_slot_count();
            }
        } else {
            if (!std::holds_alternative<SLAConfigLocation>(location)) {
                boost::nowide::cerr
                    << "Error: PrinterTechnology::SLA doesn't contains configuration key: "
                        + option_name
                    << std::endl;
                continue;
            }

            const SLAConfigLocation& sla_location = std::get<SLAConfigLocation>(location);
            if (sla_location == SLAConfigLocation::Project) {
                config_container.sla_project_settings()
                    .items.opt(option_name)
                    .set(config_item_override.value());
                continue;
            }

            if (sla_location != SLAConfigLocation::Printer
                && sla_location != SLAConfigLocation::Print
                && sla_location != SLAConfigLocation::Material)
            {
                boost::nowide::cerr
                    << "Error: Unsupported location of configuration key: " + option_name
                    << std::endl;
                continue;
            }
        }

        for (size_t slot_idx = 0; slot_idx < slot_count; ++slot_idx) {
            preset_interactor
                .set_item_value(config_item_override, config_item_override.value(), {slot_idx});
        }

        const HwPrinterConfig& hw_config = config_container.selected_preset().hw_config;
        const bool multi_extruder =
            Domain::Preset::get_feature<bool>(hw_config.features, "multi_extruder").value_or(false);
        for (const ConfigLocation& override_location : config_item_override.def().overrides_in) {
            if (!multi_extruder && override_location == ConfigLocation{FDMConfigLocation::Tool}) {
                continue;
            }
            const size_t override_slot_count =
                overriding_config_slot_count(override_location, hw_config);
            for (size_t slot_idx = 0; slot_idx < override_slot_count; ++slot_idx) {
                apply_overriding_config_value(
                    preset_interactor,
                    config_item_override,
                    override_location,
                    slot_idx
                );
            }
        }
    }

    return true;
}

/**
 * @brief Converts the configuration options given for the selected printer (config container) for
 * its technology and applies them to it.
 *
 * A value naming the printer is an error when the printer has no such option. Without a printer
 * name, an option of the other technology is skipped.
 * @param printer_name The name of the printer for messages, empty to name none.
 */
static bool apply_printer_config_options(
    CLIRuntime& runtime,
    const std::vector<AssignedConfigOption>& config_options,
    const std::string& printer_name
)
{
    const PrinterTechnology technology =
        runtime.project_interactor().selected_config_container().selected_preset().technology();

    std::vector<ConfigItem> config_items;
    for (const AssignedConfigOption& config_option : config_options) {
        const ConfigOptionConversion& convert = *config_option.option->convert;
        const tl::expected<std::optional<ConfigItem>, std::string> converted =
            convert(technology, config_option.arguments, config_option.named_printer);
        if (!converted.has_value()) {
            boost::nowide::cerr
                << "Error"
                << (printer_name.empty() ? std::string{} : " for the printer " + printer_name)
                << ": "
                << converted.error()
                << std::endl;
            return false;
        }
        if (!converted->has_value()) {
            const std::string technology_name = technology == PrinterTechnology::FFF ?
                "PrinterTechnology::FFF" :
                "PrinterTechnology::SLA";
            if (config_option.named_printer) {
                // The value is given for this printer, which cannot take it.
                boost::nowide::cerr
                    << "Error for the printer "
                    << printer_name
                    << ": "
                    << technology_name
                    << " doesn't contains configuration key: "
                    << config_option.option->key
                    << std::endl;
                return false;
            }
            boost::nowide::cerr
                << "Error: "
                << technology_name
                << " doesn't contains configuration key: "
                << config_option.option->key
                << std::endl;
            continue;
        }
        config_items.push_back(std::move(converted->value()));
    }
    return apply_config_overrides(runtime, config_items);
}

/**
 * @brief Selects the printers of the selected project the configuration options given on the
 * command line are for.
 *
 * The values name the printers of a project read from the input as it is loaded, before the
 * profiles or --load change them (see CLIRuntime::config_option_printer_preset_names()). The
 * values for a project whose printers do not come from the input, a model file or the
 * configuration only, name no printer, whether its printer is given by the profiles or by --load.
 * @return The options of the printers, nothing when the options are wrong, the error is printed.
 */
static std::optional<AssignedConfigOptions> assign_project_config_options(
    CLIRuntime& runtime,
    const InitParams& init_params,
    const SelectionId project_id
)
{
    ProjectInteractor& project_interactor = runtime.project_interactor();
    const Project& project                = project_interactor.project(project_id);
    const auto& config_containers         = project.config_containers();
    const SelectionId selected_config_container_id =
        project_interactor.selected_config_container().id().id;
    const auto selected_it = std::ranges::find_if(
        config_containers,
        [selected_config_container_id](const std::unique_ptr<ConfigContainer>& config_container)
        { return config_container->id().id == selected_config_container_id; }
    );

    std::vector<std::string> printer_preset_names;
    const std::vector<std::string>* input_names =
        runtime.config_option_printer_preset_names(project_id);
    if (input_names != nullptr && input_names->size() == config_containers.size()) {
        printer_preset_names = *input_names;
    }

    tl::expected<AssignedConfigOptions, std::string> assigned = App::assign_config_options(
        init_params.config_options,
        printer_preset_names,
        printers_holding_objects(project),
        static_cast<std::size_t>(selected_it - config_containers.begin())
    );
    if (!assigned.has_value()) {
        boost::nowide::cerr << "Error: " << assigned.error() << std::endl;
        return std::nullopt;
    }
    for (const std::string& warning : assigned->warnings) {
        boost::nowide::cerr << "Warning: " << warning << std::endl;
    }
    return std::move(assigned.value());
}

/**
 * @brief Applies the configuration options given on the command line to the printers (config
 * containers) of the selected project they are given for.
 *
 * Output file names are job-wide: one command line exports the beds of every printer, and one
 * format (e.g. using [printer_name]) names all of them. The other options, such as gcode_flavor
 * or start_gcode, belong to a printer: they are applied to the printer they are given for only,
 * not copied to the other printers, which may be different ones.
 */
static bool apply_config_options(CLIRuntime& runtime, const AssignedConfigOptions& config_options)
{
    ProjectInteractor& project_interactor = runtime.project_interactor();
    const SelectionId selected_config_container_id =
        project_interactor.selected_config_container().id().id;
    const auto& config_containers = project_interactor.selected_project().config_containers();
    const bool several_printers   = config_containers.size() > 1;

    bool result = true;
    for (const PrinterConfigOptions& printer_config_options : config_options.printers) {
        if (printer_config_options.printer_index.has_value()) {
            project_interactor.select_config_container(
                config_containers.at(printer_config_options.printer_index.value())->id().id
            );
        }
        // Named as the values name it, also the only printer of a project.
        result = apply_printer_config_options(
            runtime,
            printer_config_options.options,
            printer_config_options.printer_name
        );
        project_interactor.select_config_container(selected_config_container_id);
        if (!result) {
            return false;
        }
    }

    if (!config_options.job_wide.empty()) {
        const std::vector<std::string> printer_names =
            ResultExport::printer_names(project_interactor.selected_project());
        for (std::size_t index = 0; index < config_containers.size() && result; ++index) {
            project_interactor.select_config_container(config_containers[index]->id().id);
            result = apply_printer_config_options(
                runtime,
                config_options.job_wide,
                several_printers ? printer_names[index] : std::string{}
            );
        }
        project_interactor.select_config_container(selected_config_container_id);
    }
    return result;
}

/**
 * @brief Centers every given project on its selected bed.
 */
static void
center_projects_on_selected_bed(CLIRuntime& runtime, const std::vector<SelectionId>& project_ids)
{
    ProjectInteractor& project_interactor = runtime.project_interactor();

    for (const SelectionId project_id : project_ids) {
        project_interactor.select_project(project_id);

        const BedRef selected_bed_ref =
            project_interactor.scene_interactor().bed_selection().last_selected_bed();
        const ConfigContainer* config_container =
            project_interactor.selected_project().find_config_container(
                selected_bed_ref.config_container_id
            );
        if (config_container == nullptr) {
            continue;
        }

        const BedInstance& selected_bed_instance =
            config_container->find_bed_instance(selected_bed_ref.instance_id);
        const Vec2d bed_center = config_container->bed().center()
            + Algorithms::Point::to_2d(selected_bed_instance.transformation.get_offset());

        center_selected_project_around_point(runtime, bed_center);
    }
}

bool load_print_data(
    CLIRuntime& runtime,
    std::vector<SelectionId>& project_ids,
    const InitParams& init_params
)
{
    const bool profiles_requested         = has_full_config_from_profiles(init_params);
    ProjectInteractor& project_interactor = runtime.project_interactor();

    std::optional<PresetAndConfig> base_preset_config;
    if (!profiles_requested && !init_params.input.config_files.empty()) {
        std::vector<std::string> config_file_paths;
        for (const std::string& config_file_path : init_params.input.config_files) {
            if (boost::filesystem::exists(config_file_path)) {
                config_file_paths.push_back(config_file_path);
            } else if (!init_params.misc.ignore_nonexistent_config.value_or(false)) {
                boost::nowide::cerr << "No such file: " << config_file_path << std::endl;
                return false;
            }
        }
        if (!config_file_paths.empty()) {
            base_preset_config = load_config_files(runtime, config_file_paths);
            if (!base_preset_config.has_value()) {
                return false;
            }
        }
    }

    std::vector<std::vector<PrinterProfilePresets>> profile_presets;
    if (!process_input_files(
            runtime,
            project_ids,
            profile_presets,
            init_params,
            base_preset_config
        ))
    {
        return false;
    }

    std::vector<SelectionId> projects_to_configure = project_ids;
    if (projects_to_configure.empty()) {
        if (profiles_requested) {
            std::optional<std::vector<PrinterProfilePresets>> config_holder_profile_presets =
                assign_profiles(init_params, nullptr, {}, 0);
            if (!config_holder_profile_presets.has_value()) {
                return false;
            }
            profile_presets.push_back(std::move(config_holder_profile_presets.value()));
        }
        if (base_preset_config.has_value()) {
            const std::optional<SelectionId> config_holder_project_id =
                add_project_with_selected_preset(runtime, base_preset_config.value());

            if (!config_holder_project_id.has_value()) {
                return false;
            }

            projects_to_configure.push_back(config_holder_project_id.value());
        } else {
            projects_to_configure.push_back(project_interactor.new_project());
        }
    }

    for (std::size_t index = 0; index < projects_to_configure.size(); ++index) {
        project_interactor.select_project(projects_to_configure[index]);

        // The options name the printers before the profiles change them.
        const std::optional<AssignedConfigOptions> config_options =
            assign_project_config_options(runtime, init_params, projects_to_configure[index]);
        if (!config_options.has_value()) {
            return false;
        }

        if (profiles_requested) {
            if (!apply_profile_presets(runtime, profile_presets.at(index))) {
                return false;
            }
        }

        if (!apply_config_options(runtime, config_options.value())) {
            return false;
        }
    }

    if (!init_params.transform.dont_arrange.value_or(false)) {
        center_projects_on_selected_bed(runtime, project_ids);
    }

    return true;
}

bool
is_needed_post_processing(const CLIRuntime& runtime, const std::vector<SelectionId>& project_ids)
{
    const ProjectInteractor& project_interactor = runtime.project_interactor();

    std::vector<std::string> post_process_scripts;
    for (const SelectionId project_id : project_ids) {
        const Project& project = project_interactor.project(project_id);
        for (const std::unique_ptr<ConfigContainer>& config_container : project.config_containers())
        {
            const ConfigPack config_pack = config_container->build_print_config();
            if (!std::holds_alternative<ConfigPackFDM>(config_pack)) {
                continue;
            }

            const ConstFindResult result =
                std::get<ConfigPackFDM>(config_pack).print.find("post_process");
            if (result.item == nullptr) {
                continue;
            }

            for (const std::string& script : result.item->get<std::vector<std::string>>()) {
                if (std::find(post_process_scripts.begin(), post_process_scripts.end(), script)
                    == post_process_scripts.end())
                {
                    post_process_scripts.push_back(script);
                }
            }
        }
    }

    if (post_process_scripts.empty()) {
        return false;
    }

    boost::nowide::cout << "\nA post-processing script has been detected in the config data:\n\n";
    for (const std::string& post_process_script : post_process_scripts) {
        boost::nowide::cout << "> " << post_process_script << "\n";
    }

    boost::nowide::cout << "\nContinue(Y/N) ? ";

    char user_answer = 0;
    boost::nowide::cin >> user_answer;

    return user_answer != 'Y' && user_answer != 'y';
}

} // namespace Slic3r::App::CLI
