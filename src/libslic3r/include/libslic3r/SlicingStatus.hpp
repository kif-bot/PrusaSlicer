#pragma once

#include "Slic3r/Domain/ObjectID.hpp"
#include "Slic3r/Domain/Percentage.hpp"
#include "Slic3r/Domain/PostProcessorEntry.hpp"
#include "Slic3r/Exception.hpp"
#include <array>
#include <cstddef>
#include <optional>
#include <ostream>
#include <string>
#include <variant>
#include <map>


namespace Slic3r::Biz::Slicing {

enum class ProgressInfo : int
{
    // FDM
    None = 0,
    Initializing,
    GeneratingWipeTower,
    GeneratingSkirtAndBrim,
    GeneratingGCode,
    GeneratingPerimeters,
    PreparingInfill,
    MakingInfill,
    SearchingSupportSpots,
    GeneratingSupportMaterial,
    EstimatingCurledExtrusions,
    CalculatingOverhangingPerimeters,
    ProcessingTriangulatedMesh,
    CheckingStability,
    PostProcessingGCode,
    AnalysingPostProcessedGCode,

    // SLA
    AssemblingModel,
    HollowingModel,
    DrillingHoles,
    SlicingModel,
    GeneratingSupportPoints,
    GeneratingSupportTree,
    GeneratingPad,
    SlicingSupports,

    MergingSlicesAndCalculatingStatistics,
    RasterizingLayers
};

enum class ErrorCode
{
    // FDM validate
    None,
    NoExtruders,
    InvalidExtruders,
    InconsistentConfig,
    ToolOverridesInSingleToolPrint,
    InvalidExtruderOffset,
    AvoidCrossingPerimetersAndAvoidCurledOverhangs,
    SpiralVaseMultipleObjects,
    SpiralVaseMultipleMaterials,
    SpiralVasePerimeters,
    SpiralVaseFillDensity,
    SpiralVaseTopSolidLayers,
    SpiralVaseSupportMaterial,
    MachineLimitsWithKlipper,
    ShrinkageCompensationExceedsHeight,
    ObjectExceedsHeight,
    LayerExceedsHeight,
    VariableLayerHeightAndOrganicSupports,
    WipeTowerDifferentExtruderDiameters,
    WipeTowerGCodeFlavor,
    WipeTowerAbsoluteDistances,
    WipeTowerOozePreventionSingleExtruderMultiMaterial,
    WipeTowerVolumetricE,
    WipeTowerSequentialPrint,
    WipeTowerDifferentObjectsLayerHeights,
    WipeTowerDifferentObjectsRaftLayerCounts,
    WipeTowerDifferentObjectsSupportContactDistance,
    WipeTowerDifferentObjectsSlicing,
    WipeTowerDifferentObjectsVariableHeight,
    InsufficientExtrusionWidth,
    ExcesiveExtrusionWidth,
    WipeTowerSoluableUnsynchronizedLayers,
    WipeTowerSupporMaterialExtruderSet,
    OrganicSupportTipTooSmall,
    OrganicSupportBranchDiameterSmallerThanSupportMaterial,
    OrganicSupportBranchDiameterSmallerThanTreeTip,
    FirstLayerHeightTooLarge,
    FirstLayerHeightTooSmall,
    LayerHeightTooLarge,
    LayerHeightTooSmall,
    MissingG92E0,
    FoundG92E0InBeforeLayerGCode,
    FoundG92E0InLayerGCode,
    SettingMustBeEqualForAllExtruders,
    PlaceholderParser,
    MissingHwConfigNozzleDiameter,
    HwConfigLessMaterialsThanTools,
    NoHwConfigTools,
    FailedToParseCustomParameters,
    // A numeric value lies outside of the <min, max> range of its definition.
    ValueOutOfRange,
    // A value that has to be greater than zero is not.
    ValueNotPositive,
    FilamentDiameterTooSmall,
    NozzleDiameterTooSmall,
    FirmwareRetractionGCodeFlavor,
    FirmwareRetractionWithWipe,
    // A full fill density with a sparse fill pattern, which does not fill the volume.
    FillPatternNotSolid,
    // No valid extrusion flow results from the settings.
    InvalidFlow,
    FatalError,

    // FDM
    NoLayers, // "No layers were detected. You might want to repair your STL file(s) or check their size or thickness and retry.\n"
    NoExtrusionInFirstLayer,
    NoExtrusions,
    EmptyPrint, // "The print is empty. The model is not printable with current print settings."
    InvalidThumbnailRequest,
    PostProcessor,
    InvalidGCodeSubstitutions,

    // SLA
    NoPadGenerated,
    UnprintableObjects,
    UnsupportedOutputFormat,
};

using PlaceholderParserErrorPayload = std::map<std::string, std::string>;
struct InvalidThumbnailRequestPayload {
    bool invalid_format{false};
    bool out_of_range{false};
    bool invalid_ext{false};
};

/**
 * @brief A G-code post-processor failed, or the post-processing could not run.
 */
struct PostProcessorErrorPayload
{
    // Full id of the post-processor, empty if the error is not caused by a single one.
    std::string plugin_id;
    // The config entry of the post-processor, if known.
    std::optional<Domain::PostProcessorEntryRef> entry;
    std::string message;
    // Where the error happened in the plugin (e.g. "main.lua:12"), if known.
    std::string location;
    // What the user can do about it, e.g. install the post-processor or disable its entry.
    Domain::PostProcessorIssueKind kind{Domain::PostProcessorIssueKind::Other};
    // The config value of the entry when the error happened, if known.
    std::string entry_value;
};

/**
 * @brief The G-code substitutions (gcode_substitutions) cannot be applied.
 */
struct InvalidGCodeSubstitutionsPayload
{
    // The number of values when it is not a multiple of four (find, replace, options, notes).
    std::optional<std::size_t> value_count;
    // The 0-based index of the substitution whose regular expression is invalid.
    std::optional<std::size_t> substitution_index;
    // The error of the regular expression.
    std::string message;
};

/**
 * @brief The limits of a value out of range (ErrorCode::ValueOutOfRange).
 */
struct ValueOutOfRangeErrorPayload
{
    std::optional<double> min;
    std::optional<double> max;
};

using ErrorPayload = std::variant<
    std::monostate,
    PlaceholderParserErrorPayload,
    InvalidThumbnailRequestPayload,
    PostProcessorErrorPayload,
    InvalidGCodeSubstitutionsPayload,
    ValueOutOfRangeErrorPayload>;

struct Error {
    ErrorCode code{ErrorCode::None};

    // Empty means general error.
    std::vector<std::string> item_keys;
    std::optional<Domain::ObjectID> model_object_id;
    ErrorPayload payload;
    // The 0-based tools whose values are invalid, empty if the error is not about some tools.
    std::vector<std::size_t> tool_indices;
};

enum class WarningCode
{
    None,
    BedTempsDiffer,
    BedTempsChanged,
    FilamentShrinkageDiffer,
    WipeTowerNozzleDiameterDiffer,
    SupportNozzleDiameterDiffer,
    SupportsTurnedOff,
    StabilityIssues,
    EmptyLayers,
    CustomGCodeReservedKeywords,
    InvalidToolchange,
    CloseToPrimingRegions,
    ToolpathOutsideBuildVolume,
    GCodeConflict,
    XYSizeCompensationIgnoredMultiMaterialPainting,
    XYSizeCompensationIgnoredFuzzySkinPainting,
    VirtualExtruderMixesFilamentTypes,
    PostProcessor,
    SequentialCollision,
    // The sequential collision check could not be done, e.g. for an object larger than the bed.
    // With SequentialCheckOutOfRangeWarningPayload when an object was out of the range of the
    // check.
    SequentialCollisionCheckFailed,
    // The layer height, resp. the first layer height, is above the nozzle diameter, but not so
    // much that it cannot be printed.
    LayerHeightAboveNozzleDiameter,
    FirstLayerHeightAboveNozzleDiameter,
    // An extrusion width is at least three times the nozzle diameter, ten times for the first
    // layer. The item keys are the widths.
    ExtrusionWidthAboveUsual
};

struct StabilityWarningPayload {
    bool recommend_brim{false};
    std::string recommendations;
};

struct EmptyLayersWarningPayload {
    std::vector<std::pair<double, double>> ranges;
};

struct CustomGCodeReservedKeywordsWarningPayload {
    std::string reports;
};

struct InvalidToolchangeWarningPayload {
    std::string gcode_line;
};

struct GCodeConflictWarningPayload {
    std::array<std::string, 2> object_names;
    double height{0.};
};

/**
 * @brief A warning of a G-code post-processor or of the post-processing.
 */
struct PostProcessorWarningPayload
{
    // Full id of the post-processor, empty if the warning is not caused by a single one.
    std::string plugin_id;
    // The config entry of the post-processor, if known.
    std::optional<Domain::PostProcessorEntryRef> entry;
    std::string message;
};

// Sequential printing: the extruder hits the first object while it prints the second one.
struct SequentialCollisionWarningPayload
{
    std::array<std::string, 2> object_names;
};

// Sequential printing: the collision check could not be done because the object with the extruder
// and gantry is larger than the range of coordinates of the check, although it may fit the bed.
struct SequentialCheckOutOfRangeWarningPayload
{
    std::string object_name;
};

using WarningPayload = std::variant<
    std::monostate,
    StabilityWarningPayload,
    EmptyLayersWarningPayload,
    CustomGCodeReservedKeywordsWarningPayload,
    InvalidToolchangeWarningPayload,
    GCodeConflictWarningPayload,
    PostProcessorWarningPayload,
    SequentialCollisionWarningPayload,
    SequentialCheckOutOfRangeWarningPayload>;

enum class WarningSeverity {
    LOW,
    HIGH
};

struct Warning {
    WarningCode code{WarningCode::None};

    // Empty means general warning.
    std::vector<std::string> item_keys;
    std::optional<Domain::ObjectID> model_object_id;
    WarningPayload payload;
    WarningSeverity severity{WarningSeverity::LOW}; // only for UI-purposes
};

class Exception : public Slic3r::Exception
{
public:
    Exception(Error error) : Slic3r::Exception{"Slicing exception"}, m_error{std::move(error)} {}

    const Error& error() const
    {
        return m_error;
    }

private:
    Error m_error;
};

std::ostream& operator<<(std::ostream& output, const Error& error);

struct Progress {
    Domain::Percentage progress{0.0};
    ProgressInfo progress_info;
    // Detail of the phase shown with it, e.g. the title of the running G-code post-processor.
    std::string detail;
};
std::ostream& operator<<(std::ostream& output, const Progress& progress);

enum class StatusCode
{
    Empty,
    Updating,
    Running,
    Finished,
    Modified,
    Stopping,
    Removed,
    InvalidData
};

std::ostream& operator<<(std::ostream& output, const StatusCode& status_code);

struct Status {
    StatusCode code;

    std::vector<Biz::Slicing::Error> errors;
    std::vector<Biz::Slicing::Warning> warrnings;

    std::optional<Biz::Slicing::Progress> progress;
};

struct StatusUpdate {
    std::optional<StatusCode> code;
    bool clear_errors{false};
    std::vector<Biz::Slicing::Error> errors_to_append;
    bool clear_warnings{false};
    std::vector<Biz::Slicing::Warning> warnings_to_append;
    bool clear_progress{false};
    std::optional<Biz::Slicing::Progress> progress;
};

std::ostream& operator<<(std::ostream& output, const StatusUpdate& status);

} // namespace Slic3r::Domain
