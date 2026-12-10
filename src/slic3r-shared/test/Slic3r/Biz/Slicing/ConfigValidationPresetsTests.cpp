#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Slicing/BackgroundProcess.hpp"
#include "Slic3r/Biz/Slicing/TestUtils.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Domain/Preset/SelectedPreset.hpp"
#include "Slic3r/TestUtils/AppInstanceMessageHandlerScope.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/ScopedThreadDispatcher.hpp"
#include "Slic3r/TestUtils/TestData.hpp"
#include "libslic3r/ConfigValidation.hpp"
#include "libslic3r/InitPrint.hpp"

#include <boost/filesystem/path.hpp>
#include <fmt/format.h>
#include <fmt/ranges.h>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

using namespace Slic3r;
using Biz::Slicing::ConfigValues;
using Biz::Slicing::Error;
using Domain::Preset::EvaluatedPrinterPreset;
using Domain::Preset::EvaluatedPrintPreset;

namespace {

struct ShippedPresetsFixture
{
    ShippedPresetsFixture()
    {
        set_data_dir(Tests::get_datadir().string());
        // The profile bundles shipped with the application, not the test data.
        project_interactor.preset_interactor().load_preset_bundle(
            Biz::Preset::IO::BundlePaths::
                make_test_runtime(boost::filesystem::path{TEST_RESOURCES_DIR})
        );
    }

    Domain::Workbench workbench;
    App::Platform::StdMainThreadDispatcher dispatcher;
    Tests::AppInstanceMessageHandlerScope app_instance_message_handler_scope{dispatcher};
    Tests::JobManagerScope job_manager_scope{dispatcher};
    App::Plater::ThumbnailImageGenerator thumbnail_image_generator;
    Biz::ProjectInteractor project_interactor{workbench, dispatcher, thumbnail_image_generator};
    Tests::ScopedThreadDispatcher thread_dispatcher{dispatcher};
};

/** @brief The values a preset sets, its items and its overrides. */
ConfigValues values_of(const Domain::ConfigBox& box)
{
    ConfigValues result;
    for (const Domain::ConfigItem& item : box.items.all_items()) {
        result.insert_or_assign(item.name(), item.value());
    }
    for (const Domain::ConfigItem& item : box.overrides.overridden_items()) {
        result.insert_or_assign(item.name(), item.value());
    }
    return result;
}

std::string describe(const std::vector<Error>& errors)
{
    std::string result;
    for (const Error& error : errors) {
        result += fmt::format(" ({}: {})", int(error.code), fmt::join(error.item_keys, ","));
    }
    return result;
}

/**
 * @brief A composite configuration of the printer and the print, with the first tool and
 * material presets.
 */
std::optional<Domain::ConfigPackFDM>
compose(const EvaluatedPrinterPreset& printer, const EvaluatedPrintPreset& print)
{
    Domain::Preset::SelectedPreset selected;
    selected.hw_config       = printer.hw_config;
    selected.printer         = printer.preset;
    selected.print           = print.preset;
    selected.macro_overrides = Domain::MacroOverridesMapFDM{};
    for (const auto& variants : print.tools) {
        if (variants.empty()) {
            return std::nullopt;
        }
        selected.tools.push_back(variants.front().preset);
    }
    if (print.materials.empty()) {
        return std::nullopt;
    }
    for (std::size_t slot{0}; slot < printer.hw_config.material_slot_count(); ++slot) {
        // The material slots of a single tool share its materials.
        const auto& materials{print.materials.at(std::min(slot, print.materials.size() - 1))};
        if (materials.empty()) {
            return std::nullopt;
        }
        selected.materials.push_back(materials.front().preset);
    }
    return std::get<Domain::ConfigPackFDM>(selected.config());
}

/**
 * @brief Callbacks of a print that only runs its update: nothing is sliced, so nothing is reported.
 */
class NoCallbacks : public Biz::Slicing::IProcessCallbacks
{
public:
    void on_fdm_result(Biz::Slicing::FDMResult&&, Domain::SlicingId) override {}

    void on_sla_result(const Domain::SlicingId&, Biz::Slicing::SLAResult&&) override {}

    void on_sla_object(const Domain::SlicingId&, Biz::Slicing::Sla::Object&&) override {}

    void on_status(const Biz::Slicing::StatusUpdate, Domain::SlicingId) override {}

    void on_wipe_tower_geometry(Biz::Slicing::OptWipeTowerGeometry&&, Domain::SlicingId) override {}

    void on_generated_support_points(
        Biz::Slicing::GeneratedSupportPointsSnapshot&&,
        Domain::SlicingId
    ) override
    {}

    Biz::Slicing::StatusCode get_status(const Domain::SlicingId) const override
    {
        return Biz::Slicing::StatusCode::Empty;
    }
};

/**
 * @brief The errors of the gate before slicing, Print::update(), for a cube and @p config: the
 * checks of the configuration on the values of the print, its objects and regions, and the other
 * checks of Print::validate().
 */
std::vector<Error>
update_errors(const Domain::ConfigPackFDM& config, const Domain::Preset::HwPrinterConfig& hw_config)
{
    Domain::Model model{Test::generate_cubes(1, 1)};
    const Domain::Bed bed;
    Domain::BedInstance bed_instance{bed};
    for (Domain::ModelInstance* instance : model.objects.front()->instances) {
        bed_instance.model_instances.push_back(instance);
    }
    const Domain::Preset::SelectedPresetMetadata metadata{
        .hw_config = hw_config,
        .tools     = std::vector<Domain::Preset::EvaluatedPresetMetadata>{hw_config.tool_count},
        .materials =
            std::vector<Domain::Preset::EvaluatedPresetMetadata>{hw_config.material_slot_count()}
    };
    const Domain::ConfigPack config_pack{config};
    const Domain::GCodeMetadata gcode_metadata{
        Biz::Slicing::build_gcode_metadata({}, metadata, config_pack)
    };
    NoCallbacks callbacks;
    const std::unique_ptr<Biz::Slicing::IPrint> print{
        Biz::Slicing::init_print(hw_config.technology, callbacks, Domain::SlicingId{})
    };
    const Biz::Slicing::UpdateResult result{print->update(
        model,
        config_pack,
        bed_instance,
        metadata,
        Biz::Slicing::build_metadata_serializer(gcode_metadata, metadata, config_pack),
        Domain::PostProcessPlan{}
    )};
    if (const auto* invalid{std::get_if<Biz::Slicing::ApplyStatus::InvalidData>(&result.status)}) {
        return invalid->errors;
    }
    return {};
}

} // namespace

// The validation of the configuration before slicing must not reject what the application ships.
// Each preset is checked as it is set, and the composition of each printer with each of its prints
// (with the first variant of each tool and material preset) goes through the gate before slicing.
TEST_CASE_METHOD(
    ShippedPresetsFixture,
    "The shipped FFF presets pass the config validation",
    "[ConfigValidation]"
)
{
    std::set<std::string> failures;
    std::size_t checked_presets{0};
    std::size_t checked_compositions{0};

    const auto check_preset = [&](const auto& preset)
    {
        std::vector<Error> errors;
        Biz::Slicing::validate_config_values(
            values_of(preset.config_box()),
            nullptr,
            std::nullopt,
            Biz::Slicing::ValidationContext{},
            errors
        );
        if (!errors.empty()) {
            failures.insert(preset.id + ":" + describe(errors));
        }
        ++checked_presets;
    };

    for (const auto& [hw_config_id, printers] : workbench.preset_bundle().evaluated_presets) {
        for (const EvaluatedPrinterPreset& printer : printers) {
            if (printer.technology() != Domain::PrinterTechnology::FFF) {
                continue;
            }
            check_preset(printer.preset);
            for (const EvaluatedPrintPreset& print : printer.prints) {
                check_preset(print.preset);
                for (const auto& variants : print.tools) {
                    for (const auto& tool : variants) {
                        check_preset(tool.preset);
                    }
                }
                for (const auto& materials : print.materials) {
                    for (const auto& material : materials) {
                        check_preset(material.preset);
                    }
                }

                const std::optional<Domain::ConfigPackFDM> config{compose(printer, print)};
                if (!config.has_value()) {
                    continue;
                }
                const std::vector<Error> errors{update_errors(*config, printer.hw_config)};
                if (!errors.empty()) {
                    failures.insert(
                        hw_config_id
                        + "/"
                        + printer.preset.id
                        + "/"
                        + print.preset.id
                        + ":"
                        + describe(errors)
                    );
                }
                ++checked_compositions;
            }
        }
    }

    for (const std::string& failure : failures) {
        UNSCOPED_INFO(failure);
    }
    CHECK(failures.empty());
    CHECK(checked_presets > 0);
    CHECK(checked_compositions > 0);
}
