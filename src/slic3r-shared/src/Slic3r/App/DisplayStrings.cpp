#include "Slic3r/App/DisplayStrings.hpp"
#include <boost/algorithm/string/join.hpp>
#include "Slic3r/Biz/I18N/I18N.hpp"
#include "Slic3r/Domain/PostProcessorEntry.hpp"
#include "Slic3r/Domain/Project.hpp"

using namespace Slic3r::Biz;

namespace Slic3r::App {

std::string to_display_string(Biz::Slicing::ErrorCode code)
{
    using Biz::Slicing::ErrorCode;

    switch (code) {
    case ErrorCode::None:
        return _u8L("No error.");
    case ErrorCode::FatalError:
        return _u8L("Fatal slicing error, if you see this, please restart the application!");
    case ErrorCode::NoExtruders:
        return _u8L("The supplied settings will cause an empty print.");
    case ErrorCode::InvalidExtruders:
        return _u8L("Some extruder settings refer to non-existent tools.");
    case ErrorCode::InconsistentConfig:
        return _u8L(
            "The supplied config is internally inconsistent. "
            "This can happen if the 3mf or presets are corrupted !"
        );
    case ErrorCode::ToolOverridesInSingleToolPrint:
        return _u8L(
            "There are tool overrides, even though the print is single-tool. "
            "This can happen if the 3MF or presets are corrupted!"
        );
    case ErrorCode::InvalidExtruderOffset:
        return _u8L("The count of extruder offsets does not match the tool count.");
    case ErrorCode::AvoidCrossingPerimetersAndAvoidCurledOverhangs:
        return _u8L(
            "Avoid crossing perimeters option and avoid crossing curled overhangs option cannot be "
            "both enabled together."
        );
    case ErrorCode::SpiralVaseMultipleObjects:
        return _u8L(
            "Only a single object may be printed at a time in Spiral vase mode. Either remove all "
            "but the last object, or enable sequential mode by \"complete_objects\"."
        );
    case ErrorCode::SpiralVaseMultipleMaterials:
        return _u8L(
            "The Spiral vase option can only be used when printing single material objects."
        );
    case ErrorCode::SpiralVasePerimeters:
        return _u8L(
            "Spiral vase mode can only print a single perimeter, so you need to set "
            "Perimeters to 1."
        );
    case ErrorCode::SpiralVaseFillDensity:
        return _u8L(
            "Spiral vase mode can only print hollow objects, so you need to set Fill "
            "density to 0."
        );
    case ErrorCode::SpiralVaseTopSolidLayers:
        return _u8L("Spiral vase mode is not compatible with top solid layers.");
    case ErrorCode::SpiralVaseSupportMaterial:
        return _u8L("Spiral vase mode is not compatible with support material.");
    case ErrorCode::MachineLimitsWithKlipper:
        return _u8L(
            "Machine limits cannot be emitted to G-Code when Klipper firmware flavor is used. "
            "Change the value of machine_limits_usage."
        );
    case ErrorCode::ShrinkageCompensationExceedsHeight:
        return _u8L(
            "While the object itself fits the build volume, it exceeds the maximum build volume "
            "height because of material shrinkage compensation."
        );
    case ErrorCode::ObjectExceedsHeight:
        return _u8L("The object exceeds the maximum build volume height.");
    case ErrorCode::LayerExceedsHeight:
        return _u8L(
            "While the object itself fits the build volume, its last layer exceeds the maximum "
            "build volume height. You might want to reduce the size of your model or change "
            "current print settings and retry."
        );
    case ErrorCode::VariableLayerHeightAndOrganicSupports:
        return _u8L("Variable layer height is not supported with organic supports.");
    case ErrorCode::WipeTowerDifferentExtruderDiameters:
        return _u8L(
            "The wipe tower is only supported if all extruders use filaments of the same diameter."
        );
    case ErrorCode::WipeTowerGCodeFlavor:
        return _u8L(
            "The wipe tower is currently only supported for the Marlin, Klipper, RepRap/Sprinter, "
            "RepRapFirmware and Repetier G-code flavors."
        );
    case ErrorCode::WipeTowerAbsoluteDistances:
        return _u8L(
            "The wipe tower is currently only supported with the relative extruder addressing "
            "(use_relative_e_distances=1)."
        );
    case ErrorCode::WipeTowerOozePreventionSingleExtruderMultiMaterial:
        return _u8L(
            "Ooze prevention is only supported with the wipe tower when "
            "'single_extruder_multi_material' is off."
        );
    case ErrorCode::WipeTowerVolumetricE:
        return _u8L("The wipe tower currently does not support volumetric E (use_volumetric_e=0).");
    case ErrorCode::WipeTowerSequentialPrint:
        return _u8L(
            "The wipe tower is currently not supported for multimaterial sequential prints."
        );
    case ErrorCode::WipeTowerDifferentObjectsLayerHeights:
        return _u8L(
            "The wipe tower is only supported for multiple objects if they have equal layer heights."
        );
    case ErrorCode::WipeTowerDifferentObjectsRaftLayerCounts:
        return _u8L(
            "The wipe tower is only supported for multiple objects if they are printed over an "
            "equal number of raft layers."
        );
    case ErrorCode::WipeTowerDifferentObjectsSupportContactDistance:
        return _u8L(
            "The wipe tower is only supported for multiple objects if they are printed with the "
            "same support_material_contact_distance."
        );
    case ErrorCode::WipeTowerDifferentObjectsSlicing:
        return _u8L(
            "The wipe tower is only supported for multiple objects if they are sliced equally."
        );
    case ErrorCode::WipeTowerDifferentObjectsVariableHeight:
        return _u8L(
            "The wipe tower is only supported if all objects have the same variable layer height."
        );
    case ErrorCode::InsufficientExtrusionWidth:
        return _u8L("Extrusion width is too low to be printable at current layer height.");
    case ErrorCode::ExcesiveExtrusionWidth:
        return _u8L("Extrusion width is too large to be printable with the nozzle diameter.");
    case ErrorCode::WipeTowerSoluableUnsynchronizedLayers:
        return _u8L(
            "For the wipe tower to work with the soluble supports, the support layers need to be "
            "synchronized with the object layers."
        );
    case ErrorCode::WipeTowerSupporMaterialExtruderSet:
        return _u8L(
            "The wipe tower currently supports the non-soluble supports only if they are printed "
            "with the current extruder without triggering a tool change. (both "
            "support_material_extruder and support_material_interface_extruder need to be set to 0)."
        );
    case ErrorCode::OrganicSupportTipTooSmall:
        return _u8L(
            "Organic support tree tip diameter must not be smaller than support material extrusion "
            "width."
        );
    case ErrorCode::OrganicSupportBranchDiameterSmallerThanSupportMaterial:
        return _u8L(
            "Organic support branch diameter must not be smaller than 2x support material "
            "extrusion width."
        );
    case ErrorCode::OrganicSupportBranchDiameterSmallerThanTreeTip:
        return _u8L(
            "Organic support branch diameter must not be smaller than support tree tip diameter."
        );
    case ErrorCode::FirstLayerHeightTooLarge:
        return _u8L("First layer height can't be greater than 1.5 times the nozzle diameter");
    case ErrorCode::FirstLayerHeightTooSmall:
        return _u8L("First layer height too small");
    case ErrorCode::LayerHeightTooLarge:
        return _u8L("Layer height can't be greater than 1.5 times the nozzle diameter");
    case ErrorCode::LayerHeightTooSmall:
        return _u8L("Layer height too small");
    case ErrorCode::MissingG92E0:
        return _u8L(
            "Relative extruder addressing requires resetting the extruder position at each layer "
            "to prevent loss of floating point accuracy. Add \"G92 E0\" to layer_gcode."
        );
    case ErrorCode::FoundG92E0InBeforeLayerGCode:
        return _u8L(
            "\"G92 E0\" was found in before_layer_gcode, which is incompatible with absolute "
            "extruder addressing."
        );
    case ErrorCode::FoundG92E0InLayerGCode:
        return _u8L(
            "\"G92 E0\" was found in layer_gcode, which is incompatible with absolute extruder "
            "addressing."
        );
    case ErrorCode::NoLayers:
        return _u8L(
            "No layers were detected. You might want to repair your STL file(s) or check their "
            "size or thickness and retry."
        );
    case ErrorCode::NoExtrusionInFirstLayer:
        return _u8L("There is an object with no extrusions in the first layer.");
    case ErrorCode::NoExtrusions:
        return _u8L("No extrusions were generated for objects.");
    case ErrorCode::EmptyPrint:
        return _u8L("The print is empty. The model is not printable with current print settings.");
    case ErrorCode::InvalidThumbnailRequest:
        return _u8L("Unable to parse 'thumbnails' config option.");
    case ErrorCode::NoPadGenerated:
        return _u8L("No pad can be generated for this model with the current configuration.");
    case ErrorCode::UnprintableObjects:
        return _u8L(
            "There are unprintable objects. Try to adjust support settings to make the objects "
            "printable."
        );
    case ErrorCode::SettingMustBeEqualForAllExtruders:
        return _u8L("The value needs to be the same for all extruders.");
    case ErrorCode::PlaceholderParser:
        return _u8L("Placeholder parser substitution failed.");
    case ErrorCode::MissingHwConfigNozzleDiameter:
        return _u8L("A tool configuration is missing nozzle diameter in hardware config.");
    case ErrorCode::NoHwConfigTools:
        return _u8L("Invalid hardware configuration, there are no tools");
    case ErrorCode::HwConfigLessMaterialsThanTools:
        return _u8L("Material count is less than tool count");
    case ErrorCode::FailedToParseCustomParameters:
        return _u8L("Unable to parse custom parameters.");
    case ErrorCode::ValueOutOfRange:
        return _u8L("A setting is out of its allowed range.");
    case ErrorCode::ValueNotPositive:
        return _u8L("A setting must be greater than zero.");
    case ErrorCode::FilamentDiameterTooSmall:
        return _u8L("Filament diameter must be at least 1 mm.");
    case ErrorCode::NozzleDiameterTooSmall:
        return _u8L("Nozzle diameter must be at least 0.005 mm.");
    case ErrorCode::FirmwareRetractionGCodeFlavor:
        return _u8L(
            "Firmware retraction is only supported by Marlin, Klipper, Smoothie, RepRapFirmware, "
            "Repetier and Machinekit firmware. Prusa Buddy firmware has no firmware retraction."
        );
    case ErrorCode::FirmwareRetractionWithWipe:
        return _u8L("Firmware retraction is not compatible with wipe while retracting.");
    case ErrorCode::FillPatternNotSolid:
        return _u8L("The selected fill pattern is not supposed to work at 100% density.");
    case ErrorCode::InvalidFlow:
        return _u8L(
            "No valid extrusion flow results from the current settings. Check the extrusion "
            "widths, the layer height and the flow ratios."
        );
    case ErrorCode::UnsupportedOutputFormat:
        return _u8L("Unsupported output format.");
    case ErrorCode::PostProcessor:
        return _u8L("G-code post-processing failed.");
    case ErrorCode::InvalidGCodeSubstitutions:
        return _u8L("Invalid G-code substitutions.");
    }
    return _u8L("Unknown error.");
}

namespace {
// The position of a post-processor entry in its config option (spec E06, D20), e.g.
// "entry 2 of print_post_processors".
std::string entry_position(const std::optional<Domain::PostProcessorEntryRef>& entry)
{
    if (!entry) {
        return {};
    }
    // TRN The first {} is the 1-based position of an entry, the second {} the name of the option.
    return fmt::format(
        fmt::runtime(_u8L("entry {} of {}")),
        entry->index + 1,
        Domain::config_key(entry->list)
    );
}
} // namespace

std::string to_display_string(Biz::Slicing::Error error, const Domain::Project& project)
{
    const Domain::ModelObject* object{
        error.model_object_id ? project.find_object_by_id(error.model_object_id->id) : nullptr
    };

    const std::string item_keys_info{
        !error.item_keys.empty() ?
            _u8L("\nSee config keys: ") + boost::join(error.item_keys, ", ") :
            ""
    };
    const std::string object_info{object != nullptr ? _u8L("\nObject: ") + object->name : ""};
    std::string tool_info;
    if (!error.tool_indices.empty()) {
        std::vector<std::string> tools;
        for (const std::size_t tool_index : error.tool_indices) {
            tools.push_back(std::to_string(tool_index + 1));
        }
        // TRN The numbers of the tools whose settings are invalid, e.g. "Tool: 2" or "Tools: 1, 3".
        const std::string format{tools.size() == 1 ? _u8L("Tool: {}") : _u8L("Tools: {}")};
        tool_info = "\n" + fmt::format(fmt::runtime(format), boost::join(tools, ", "));
    }

    switch (error.code) {
    case Biz::Slicing::ErrorCode::InvalidThumbnailRequest: {
        const auto& payload = std::get<Biz::Slicing::InvalidThumbnailRequestPayload>(error.payload);
        std::string error_str = to_display_string(error.code);
        if (payload.invalid_format)
            // TRN {} is the expected format of thumbnail sizes, "XxY/EXT, XxY/EXT, ..."
            error_str +="\n - " + fmt::format(fmt::runtime(_u8L("Invalid input format. Expected vector of dimensions in the following format: \"{}\"")), "XxY/EXT, XxY/EXT, ...");
        if (payload.out_of_range)
            error_str += "\n - " + _u8L("Input value is out of range");
        if (payload.invalid_ext)
            error_str += "\n - " + _u8L("Some extension in the input is invalid");
        return error_str;
    }
    case Biz::Slicing::ErrorCode::PostProcessor: {
        const auto& payload   = std::get<Biz::Slicing::PostProcessorErrorPayload>(error.payload);
        std::string error_str = to_display_string(error.code);
        if (!payload.plugin_id.empty())
            error_str += "\n" + _u8L("Post-processor") + ": " + payload.plugin_id;
        if (!payload.location.empty())
            error_str += " (" + payload.location + ")";
        if (payload.entry)
            error_str += "\n" + _u8L("Config") + ": " + entry_position(payload.entry);
        if (!payload.message.empty())
            error_str += "\n" + payload.message;
        return error_str + item_keys_info;
    }
    case Biz::Slicing::ErrorCode::InvalidGCodeSubstitutions: {
        const auto& payload =
            std::get<Biz::Slicing::InvalidGCodeSubstitutionsPayload>(error.payload);
        std::string error_str = to_display_string(error.code);
        if (payload.value_count.has_value()) {
            error_str +=
                "\n"
                + fmt::format(
                    // TRN {} is the number of values of the G-code substitutions option.
                    fmt::runtime(_u8L(
                        "Each substitution needs four values (find, replace, options and notes), "
                        "but the number of values is {}."
                    )),
                    payload.value_count.value()
                );
        }
        if (payload.substitution_index.has_value()) {
            error_str +=
                "\n"
                + fmt::format(
                    // TRN {} is the 1-based position of a G-code substitution.
                    fmt::runtime(_u8L("The regular expression of substitution {} is invalid:")),
                    payload.substitution_index.value() + 1
                );
            error_str += " " + payload.message;
        }
        return error_str + item_keys_info;
    }
    case Biz::Slicing::ErrorCode::ValueOutOfRange: {
        std::string error_str = to_display_string(error.code);
        if (const auto* payload =
                std::get_if<Biz::Slicing::ValueOutOfRangeErrorPayload>(&error.payload))
        {
            if (payload->min && payload->max) {
                // TRN The limits of a setting, e.g. "Allowed range: 0 to 2".
                error_str +=
                    "\n"
                    + fmt::format(
                        fmt::runtime(_u8L("Allowed range: {} to {}")),
                        *payload->min,
                        *payload->max
                    );
            } else if (payload->min) {
                // TRN The lower limit of a setting, e.g. "Minimum: 0".
                error_str += "\n" + fmt::format(fmt::runtime(_u8L("Minimum: {}")), *payload->min);
            } else if (payload->max) {
                // TRN The upper limit of a setting, e.g. "Maximum: 2".
                error_str += "\n" + fmt::format(fmt::runtime(_u8L("Maximum: {}")), *payload->max);
            }
        }
        return error_str + item_keys_info + object_info + tool_info;
    }
    default:
        return to_display_string(error.code) + item_keys_info + object_info + tool_info;
    }
}

std::string to_display_string(Biz::Slicing::Warning warning, const Domain::Project& project)
{
    using Biz::Slicing::CustomGCodeReservedKeywordsWarningPayload;
    using Biz::Slicing::EmptyLayersWarningPayload;
    using Biz::Slicing::InvalidToolchangeWarningPayload;
    using Biz::Slicing::StabilityWarningPayload;
    using Biz::Slicing::WarningCode;

    const Domain::ModelObject* object{
        warning.model_object_id ? project.find_object_by_id(warning.model_object_id->id) : nullptr
    };

    std::string message;

    switch (warning.code) {
    case WarningCode::StabilityIssues: {
        auto payload = std::get_if<StabilityWarningPayload>(&warning.payload);
        ASSERT(payload != nullptr, "Expected StabilityWarningPayload for StabilityIssues warning");
        message = _u8L("Detected print stability issues") + ":\n" + payload->recommendations;
        break;
    }

    case WarningCode::EmptyLayers: {
        auto payload = std::get_if<EmptyLayersWarningPayload>(&warning.payload);
        ASSERT(payload != nullptr, "Expected EmptyLayersWarningPayload for EmptyLayers warning");
        size_t shown = std::min(payload->ranges.size(), size_t(3));
        for (size_t i = 0; i < shown; ++i) {
            message += fmt::format(
                           fmt::runtime(_u8L("Empty layers between {0:.2f} and {1:.2f}.")),
                           payload->ranges[i].first,
                           payload->ranges[i].second
                       )
                + "\n";
        }
        if (shown < payload->ranges.size()) {
            message += _u8L("(Some lines not shown)") + std::string("\n");
        }
        message += "\n"
            + _u8L("Make sure the object is printable. "
                   "This is usually caused by negligibly small extrusions or by a faulty model. "
                   "Try to repair the model or change its orientation on the bed.");
        break;
    }

    case WarningCode::CustomGCodeReservedKeywords: {
        auto payload = std::get_if<CustomGCodeReservedKeywordsWarningPayload>(&warning.payload);
        ASSERT(payload != nullptr, "Expected CustomGCodeReservedKeywordsWarningPayload");
        message = fmt::format(
            fmt::runtime(_u8L(
                // TRN {} is list of found reserved keywords
                "In the custom G-code were found reserved keywords:\n"
                "{} \n"
                "This may cause problems in g-code visualization and printing time estimation."
            )),
            payload->reports
        );
        break;
    }

    case WarningCode::InvalidToolchange: {
        auto payload = std::get_if<InvalidToolchangeWarningPayload>(&warning.payload);
        ASSERT(payload != nullptr, "Expected InvalidToolchangeWarningPayload");
        message = fmt::format(
            fmt::runtime(_u8L(
                // TRN {} is a custom G-code
                "G-code post-processor encountered an invalid toolchange, maybe from a custom G-code: {}\n"
                "Generating M104 lines for it was skipped."
            )),
            payload->gcode_line
        );
        break;
    }

    case WarningCode::CloseToPrimingRegions:
        message = _u8L(
            "Your print is very close to the priming regions. "
            "Make sure there is no collision."
        );
        break;

    case WarningCode::SupportsTurnedOff:
        message = _u8L(
            "An object has custom support enforcers which will not be used "
            "because supports are disabled.\n"
        );
        break;

    case WarningCode::BedTempsChanged: [[fallthrough]];
    case WarningCode::BedTempsDiffer:
        message = _u8L(
            "Bed temperatures for the used filaments differ significantly.\n"
            "For multi-material prints it is recommended to set the 'Bed temperature by extruder' "
            "and 'Wipe tower extruder'."
        );
        break;

    case WarningCode::FilamentShrinkageDiffer:
        message = _u8L(
            "Filament shrinkage will not be used because filament shrinkage "
            "for the used filaments differs significantly."
        );
        break;

    case WarningCode::WipeTowerNozzleDiameterDiffer:
        message = _u8L(
            "Using the wipe tower for extruders with different nozzle diameters "
            "is experimental, so proceed with caution."
        );
        break;

    case WarningCode::SupportNozzleDiameterDiffer:
        message = _u8L(
            "Printing supports with different nozzle diameters is experimental. "
            "For best results, switch to organic supports and assign a specific extruder "
            "for supports."
        );
        break;
    case WarningCode::ToolpathOutsideBuildVolume:
        message = _u8L("A toolpath outside the print area was detected.");
        break;

    case WarningCode::GCodeConflict: {
        const auto& detail = std::get<Biz::Slicing::GCodeConflictWarningPayload>(warning.payload);
        // TRN {1} is name of Object1, {2} is name of Object2
        return fmt::format(fmt::runtime(_u8L("Conflicts in G-code paths have been detected at "
            "print height {0:.2f} mm. Please reposition the conflicting objects ({1} <-> {2}) further apart.")),
            detail.height, detail.object_names[0], detail.object_names[1]);
    }

    case WarningCode::SequentialCollision: {
        const auto& detail =
            std::get<Biz::Slicing::SequentialCollisionWarningPayload>(warning.payload);
        // TRN: Placeholders contain names of the colliding objects.
        return fmt::format(
            fmt::runtime(_u8L("Extruder will crash into {0} while printing {1}.")),
            detail.object_names[0],
            detail.object_names[1]
        );
    }

    case WarningCode::SequentialCollisionCheckFailed:
        if (const auto* detail = std::get_if<
                Biz::Slicing::SequentialCheckOutOfRangeWarningPayload>(&warning.payload))
        {
            // TRN: Placeholder contains the name of the object.
            return fmt::format(
                fmt::runtime(_u8L(
                    "Sequential printing could not be checked for collisions: {0} with the "
                    "extruder and gantry, or its position relative to the origin of its mesh, "
                    "exceeds the coordinate range of the check."
                )),
                detail->object_name
            );
        }
        return _u8L(
            "Sequential printing could not be checked for collisions of the extruder with the "
            "printed objects. Check that every object fits the bed."
        );

    case WarningCode::XYSizeCompensationIgnoredMultiMaterialPainting:
        message = _u8L(
            "An object has enabled XY size compensation which will not be used "
            "because it is also multi-material painted.\n"
            "XY size compensation cannot be combined with multi-material painting."
        );
        break;

    case WarningCode::XYSizeCompensationIgnoredFuzzySkinPainting:
        message = _u8L(
            "An object has enabled XY size compensation which will not be used "
            "because it is also fuzzy skin painted.\n"
            "XY size compensation cannot be combined with fuzzy skin painting."
        );
        break;

    case WarningCode::PostProcessor: {
        const auto& payload = std::get<Biz::Slicing::PostProcessorWarningPayload>(warning.payload);
        message             = payload.plugin_id.empty() ?
                        payload.message :
                        _u8L("Post-processor") + " " + payload.plugin_id + ": " + payload.message;
        if (payload.entry)
            message += " (" + entry_position(payload.entry) + ")";
        break;
    }

    case WarningCode::VirtualExtruderMixesFilamentTypes:
        message = _u8L(
            "A virtual extruder used in the print mixes different filament types. "
            "Different materials usually need different temperatures and may not stick to each "
            "other, so the print may fail."
        );
        break;

    case WarningCode::LayerHeightAboveNozzleDiameter:
        // TRN Slicing warning. The layer height is 1 to 1.5 times the nozzle diameter.
        message = _u8L(
            "Layer height is greater than the nozzle diameter. The layers may not bond well, "
            "check that this is intended."
        );
        break;

    case WarningCode::FirstLayerHeightAboveNozzleDiameter:
        // TRN Slicing warning. The first layer height is 1 to 1.5 times the nozzle diameter.
        message = _u8L(
            "First layer height is greater than the nozzle diameter. The first layer may not be "
            "pressed well onto the bed, check that this is intended."
        );
        break;

    case WarningCode::ExtrusionWidthAboveUsual:
        // TRN Slicing warning, followed by the list of the extrusion width settings.
        message = _u8L(
            "Extrusion width is unusually large for the nozzle diameter (3 times the nozzle "
            "diameter or more, 10 times for the first layer). The extrusions may come out "
            "uneven, check that this is intended."
        );
        break;

    case WarningCode::None:
        message = _u8L("Warning: unspecified issue detected.");
        break;
    }

    if (!warning.item_keys.empty())
        message += "\n" + _u8L("See config keys") + ": " + boost::join(warning.item_keys, ", ");

    if (object != nullptr)
        message += "\n" + _u8L("Object") + ": " + object->name;

    return message;
}

std::string to_display_string(Biz::Slicing::ProgressInfo info)
{
    using Biz::Slicing::ProgressInfo;

    switch (info) {
    case ProgressInfo::None:
        return _u8L("Idle");
    case ProgressInfo::Initializing:
        return _u8L("Initializing slicing");
    case ProgressInfo::GeneratingWipeTower:
        return _u8L("Generating wipe tower");
    case ProgressInfo::GeneratingSkirtAndBrim:
        return _u8L("Generating skirt and brim");
    case ProgressInfo::GeneratingGCode:
        return _u8L("Generating G-code");
    case ProgressInfo::GeneratingPerimeters:
        return _u8L("Generating perimeters");
    case ProgressInfo::PreparingInfill:
        return _u8L("Preparing infill");
    case ProgressInfo::MakingInfill:
        return _u8L("Generating infill");
    case ProgressInfo::SearchingSupportSpots:
        return _u8L("Searching for support spots");
    case ProgressInfo::GeneratingSupportMaterial:
        return _u8L("Generating support material");
    case ProgressInfo::EstimatingCurledExtrusions:
        return _u8L("Estimating curled extrusions");
    case ProgressInfo::CalculatingOverhangingPerimeters:
        return _u8L("Calculating overhanging perimeters");
    case ProgressInfo::ProcessingTriangulatedMesh:
        return _u8L("Processing triangulated mesh");
    case ProgressInfo::CheckingStability:
        return _u8L("Checking stability");
    case ProgressInfo::PostProcessingGCode:
        return _u8L("Post-processing G-code");
    case ProgressInfo::AnalysingPostProcessedGCode:
        return _u8L("Analysing post-processed G-code");

    case ProgressInfo::AssemblingModel:
        return _u8L("Assembling model");
    case ProgressInfo::HollowingModel:
        return _u8L("Hollowing model");
    case ProgressInfo::DrillingHoles:
        return _u8L("Drilling holes");
    case ProgressInfo::SlicingModel:
        return _u8L("Slicing model");
    case ProgressInfo::GeneratingSupportPoints:
        return _u8L("Generating support points");
    case ProgressInfo::GeneratingSupportTree:
        return _u8L("Generating support tree");
    case ProgressInfo::GeneratingPad:
        return _u8L("Generating pad");
    case ProgressInfo::SlicingSupports:
        return _u8L("Slicing supports");

    case ProgressInfo::MergingSlicesAndCalculatingStatistics:
        return _u8L("Merging slices and calculating statistics");
    case ProgressInfo::RasterizingLayers:
        return _u8L("Rasterizing layers");
    }
    return _u8L("Unknown progress");
}

std::string sequential_arrange_out_of_range_text(const std::string& object_name)
{
    // TRN: Placeholder contains the name of the object.
    return fmt::format(
        fmt::runtime(_u8L(
            "{0} with the extruder and gantry, or its position relative to the origin of its "
            "mesh, exceeds the coordinate range of the arrange for sequential print."
        )),
        object_name
    );
}

std::string to_display_string(Biz::SequentialArrangeError error)
{
    using Biz::SequentialArrangeError;

    switch (error) {
    case SequentialArrangeError::InstancesOnOtherBeds:
        return _u8L(
            "Sequential arrange for a single bed is only allowed when all instances of the "
            "affected objects are on the same bed."
        );
    case SequentialArrangeError::ScattersObject:
        return _u8L(
            "The result of the single-bed arrange would scatter instances of a single object "
            "between several beds, possibly affecting order of printing of the non-selected beds. "
            "Consider using global arrange across all beds."
        );
    case SequentialArrangeError::ObjectTooLarge:
        return _u8L("One of the objects is too large to fit the bed.");
    case SequentialArrangeError::ObjectOutOfRange:
        return _u8L(
            "One of the objects with the extruder and gantry, or its position relative to the "
            "origin of its mesh, exceeds the coordinate range of the arrange for sequential print."
        );
    case SequentialArrangeError::OutsideBed:
        return _u8L(
            "The arrange for sequential print cannot place the objects inside the shape of this "
            "bed."
        );
    case SequentialArrangeError::OtherPrinterOrder:
        return _u8L(
            "The arrange would change the print order of objects that are also on the beds of "
            "another printer."
        );
    case SequentialArrangeError::Failed:
        return _u8L("The arrange for sequential print failed.");
    }
    return _u8L("The arrange for sequential print failed.");
}

std::string sequential_arrange_kept_other_printers_text()
{
    return _u8L(
        "Some objects also have instances on the beds of another printer. Only the instances on "
        "the beds of this printer were arranged."
    );
}
} // namespace Slic3r::App
