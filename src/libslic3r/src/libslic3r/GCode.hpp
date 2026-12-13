#ifndef slic3r_GCode_hpp_
#define slic3r_GCode_hpp_

#include "Slic3r/Biz/libpgcode/LineContext.hpp"
#include "Slic3r/Biz/libpgcode/LineContextCollector.hpp"
#include "Slic3r/Biz/libpgcode/Processor.hpp"
#include "libslic3r/GCode/ExtrusionOrder.hpp"
#include "libslic3r/GCode/ExtrusionProcessor.hpp"
#include "libslic3r/GCode/PostProcessHook.hpp"
#include "libslic3r/FDMResultPayload.hpp"
#include "libslic3r/JumpPointSearch.hpp"
#include "libslic3r/libslic3r.h"
#include "libslic3r/ExPolygon.hpp"
#include "libslic3r/Layer.hpp"
#include "libslic3r/Point.hpp"
#include "Slic3r/Biz/Parser/PlaceholderParser.hpp"
#include "Geometry/ArcWelder.hpp"
#include "libslic3r/GCode/AvoidCrossingPerimeters.hpp"
#include "libslic3r/GCode/CoolingBuffer.hpp"
#include "libslic3r/GCode/FindReplace.hpp"
#include "libslic3r/GCode/GCodeWriter.hpp"
#include "libslic3r/GCode/LabelObjects.hpp"
#include "libslic3r/GCode/PressureEqualizer.hpp"
#include "libslic3r/GCode/RetractWhenCrossingPerimeters.hpp"
#include "libslic3r/GCode/SmoothPath.hpp"
#include "libslic3r/GCode/SpiralVase.hpp"
#include "libslic3r/GCode/ToolOrdering.hpp"
#include "libslic3r/GCode/Wipe.hpp"
#include "libslic3r/GCode/WipeTowerIntegration.hpp"
#include "libslic3r/GCode/SeamPlacer.hpp"
#include "libslic3r/GCode/Travels.hpp"
#include "EdgeGrid.hpp"
#include "libslic3r/ConfigViews.hpp"
#include "libslic3r/ExtrudeConfig.hpp"

#include <memory>
#include <map>
#include <string>
#include <unordered_map>

//#include "GCode/PressureEqualizer.hpp"

namespace Slic3r {

// Forward declarations.
class GCodeGenerator;
struct WipeTowerData;

class PrintInstance;

class OozePrevention {
public:
    bool enable;
    
    OozePrevention() : enable(false) {}
    std::string pre_toolchange(GCodeGenerator &gcodegen, const Domain::ConfigView& config);
    std::string post_toolchange(GCodeGenerator &gcodegen, const Domain::ConfigView& config);
    
private:
    int _get_temp(const GCodeGenerator &gcodegen, const Domain::ConfigView& config) const;
};

class ColorPrintColors
{
    static const std::vector<std::string> Colors;
public:
    static const std::vector<std::string>& get() { return Colors; }
};

struct LayerResult {
    std::string gcode;
    size_t      layer_id;
    // Is spiral vase post processing enabled for this layer?
    bool        spiral_vase_enable { false };
    // Should the cooling buffer content be flushed at the end of this layer?
    bool        cooling_buffer_flush { false };
    // Is indicating if this LayerResult should be processed, or it is just inserted artificial LayerResult.
    // It is used for the pressure equalizer because it needs to buffer one layer back.
    bool        nop_layer_result { false };

    static LayerResult make_nop_layer_result() { return {"", std::numeric_limits<coord_t>::max(), false, false, true}; }
};

namespace GCode {
struct PrintObjectInstance
{
    const PrintObject *print_object = nullptr;
    int                instance_idx = -1;

    bool operator==(const PrintObjectInstance &other) const {return print_object == other.print_object && instance_idx == other.instance_idx; }
    bool operator!=(const PrintObjectInstance &other) const { return !(*this == other); }
};

// Enables or disables the emission of the line context markers by the G-code generator, enabled by
// default. Intended for tests only: the exported G-code text does not depend on the markers, only
// the line contexts attached to it do.
void set_line_context_markers_enabled(bool enabled);

// The configuration of the analysis of the G-code of a print with the configuration @p config, as
// the export of the G-code analyses it.
Biz::libpgcode::ProcessorConfig make_processor_config(const Domain::ConfigView& config);

} // namespace GCode

class GCodeGenerator {

public:
    GCodeGenerator(const Print* print);
    ~GCodeGenerator() = default;

    // throws std::runtime_exception on error,
    // throws CanceledException through print->throw_if_canceled().
    // Runs the G-code post-processors of the plan of the print, if any.
    Biz::Slicing::FDMResultPayload
    do_export(Print* print, const Biz::Slicing::SerializedConfig& serialized_config);

    // Exported for the helper classes (OozePrevention, Wipe) and for the Perl binding for unit tests.
    const Vec2d&    origin() const { return m_origin; }
    void            set_origin(const Vec2d &pointf);
    void            set_origin(const double x, const double y) { this->set_origin(Vec2d(x, y)); }
    // Convert coordinates of the active object to G-code coordinates, possibly adjusted for extruder offset.
    template<typename Derived>
    Eigen::Matrix<double, Derived::SizeAtCompileTime, 1, Eigen::DontAlign> point_to_gcode(const Eigen::MatrixBase<Derived> &point) const {
        static_assert(
            Derived::IsVectorAtCompileTime,
            "GCodeGenerator::point_to_gcode(): first parameter is not a vector"
        );
        static_assert(
            int(Derived::SizeAtCompileTime) == 2 || int(Derived::SizeAtCompileTime) == 3,
            "GCodeGenerator::point_to_gcode(): first parameter is not a 2D or 3D vector"
        );

        if constexpr (Derived::SizeAtCompileTime == 2) {
            return Vec2d(unscaled<double>(point.x()), unscaled<double>(point.y())) + m_origin
                - m_extruder_offset.at(m_writer.extruder()->id());
        } else {
            const Vec2d gcode_point_xy{this->point_to_gcode(point.template head<2>())};
            return to_3d(gcode_point_xy, unscaled(point.z()));
        }
    }

    // Convert coordinates of the active object to G-code coordinates, possibly adjusted for extruder offset and quantized to G-code resolution.
    template<typename Derived>
    Vec2d           point_to_gcode_quantized(const Eigen::MatrixBase<Derived> &point) const {
        static_assert(Derived::IsVectorAtCompileTime && int(Derived::SizeAtCompileTime) == 2, "GCodeGenerator::point_to_gcode_quantized(): first parameter is not a 2D vector");
        Vec2d p = this->point_to_gcode(point);
        return { GCodeFormatter::quantize_xyzf(p.x()), GCodeFormatter::quantize_xyzf(p.y()) };
    }
    Point           gcode_to_point(const Vec2d &point) const;
    const Layer*    layer() const { return m_layer; }
    GCodeWriter&    writer() { return m_writer; }
    const GCodeWriter& writer() const { return m_writer; }
    Biz::Parser::PlaceholderParser& placeholder_parser() { return m_placeholder_parser_integration.parser; }
    const Biz::Parser::PlaceholderParser& placeholder_parser() const { return m_placeholder_parser_integration.parser; }

    // Process a template through the placeholder parser, collect error messages to be reported
    // inside the generated string and after the G-code export finishes.
    std::string placeholder_parser_process(
        const std::string& name,
        const std::string& templ,
        unsigned int current_extruder_id,
        const Biz::Parser::IO::Config* config_override = nullptr
    );

    bool            enable_cooling_markers() const { return m_enable_cooling_markers; }

    void            set_layer_count(unsigned int value) { m_layer_count = value; }

    using ObjectLayerToPrint  = GCode::ObjectLayerToPrint;
    using ObjectsLayerToPrint = GCode::ObjectsLayerToPrint;

    std::optional<Point> last_position;

private:
    using InstanceToPrint = GCode::InstanceToPrint;
    using InfillRange = GCode::ExtrusionOrder::InfillRange;
    using SliceExtrusions = GCode::ExtrusionOrder::SliceExtrusions;
    using IslandExtrusions = GCode::ExtrusionOrder::IslandExtrusions;

    class GCodeOutputStream {
    public:
      GCodeOutputStream(Biz::libpgcode::Processor& processor) : m_processor(processor) {}

        // Set a find-replace post-processor to modify the G-code before GCodePostProcessor.
        // It is being set to null inside process_layers(), because the find-replace process
        // is being called on a secondary thread to improve performance.
        void set_find_replace(GCodeFindReplace *find_replace, bool enabled) { m_find_replace_backup = find_replace; m_find_replace = enabled ? find_replace : nullptr; }
        void find_replace_enable() { m_find_replace = m_find_replace_backup; }
        void find_replace_supress() { m_find_replace = nullptr; }

        // Write a string into a file.
        void write(const std::string& what) { this->write(what.c_str()); }
        void write(const char* what);

        // Write a string into a file. 
        // Add a newline, if the string does not end with a newline already.
        // Used to export a custom G-code section processed by the PlaceholderParser.
        void writeln(const std::string& what);

        // Formats and write into a file the given data. 
        void write_format(const char* format, ...);

        // Writes line context markers which are not part of any G-code write. They bypass the
        // find-replace post-processor, which would otherwise see an additional (empty) write.
        void write_line_context(std::string markers);

        // Line contexts of the lines written so far, the markers are removed from the written text.
        Biz::libpgcode::LineContextCollector& line_contexts()
        {
            return m_line_contexts;
        }

    private:
        // Find-replace post-processor to be called before GCodePostProcessor.
        GCodeFindReplace *m_find_replace { nullptr };
        // If suppressed, the backoup holds m_find_replace.
        GCodeFindReplace *m_find_replace_backup { nullptr };
        Biz::libpgcode::Processor& m_processor;
        Biz::libpgcode::LineContextCollector m_line_contexts;
    };

    Domain::ExtraPrintStatistics _do_export(
        Print& print,
        GCodeOutputStream& file,
        const Biz::Slicing::SerializedConfig& serialized_config
    );

    static ObjectsLayerToPrint         		                     collect_layers_to_print(const PrintObject &object);
    static std::vector<std::pair<double, ObjectsLayerToPrint>> collect_layers_to_print(const Print &print);

    Polyline get_layer_change_xy_path(const Vec3d &from, const Vec3d &to, const Biz::Slicing::ExtrudeConfig& object_config);

    /** @brief G-code of a ramping layer change, split before its last move. */
    struct RampingLayerChange
    {
        // The moves up to the one before the last.
        std::string travel;
        // The last move, which ends above the first point of the layer.
        std::string last_move;
    };

    RampingLayerChange get_ramping_layer_change_gcode(
        const Vec3d& from, const Vec3d& to, const unsigned extruder_id, const Biz::Slicing::ExtrudeConfig& config
    );

    /** @brief Generates ramping travel gcode for layer change. */
    RampingLayerChange generate_ramping_layer_change_gcode(
        const Polyline &xy_path,
        const double initial_elevation,
        const GCode::Impl::Travels::ElevatedTravelParams &elevation_params
    );

    /**
     * @brief The deferred last move of a ramping layer change, see m_pending_layer_change_move. Empty if there is
     * none. Once taken, it is no longer pending.
     */
    std::string take_pending_layer_change_move();

    std::vector<GCode::ExtrusionOrder::ExtruderExtrusions> get_sorted_extrusions(
        const Print &print,
        const ObjectsLayerToPrint &layers,
        const LayerTools &layer_tools,
        const std::vector<InstanceToPrint> &instances_to_print,
        const GCode::SmoothPathCaches &smooth_path_caches,
        const bool first_layer
    );

    LayerResult process_layer(
        const Print                     &print,
        // Set of object & print layers of the same PrintObject and with the same print_z.
        const ObjectsLayerToPrint       &layers,
        const LayerTools  				&layer_tools,
        const GCode::SmoothPathCaches   &smooth_path_caches,
        const bool                       last_layer,
		// Pairs of PrintObject index and its instance index.
		const std::vector<const PrintInstance*> *ordering,
        // If set to size_t(-1), then print all copies of all objects.
        // Otherwise print a single copy of a single object.
        const size_t                     single_object_idx = size_t(-1));

    // Process all layers of all objects (non-sequential mode) with a parallel pipeline:
    // Generate G-code, run the filters (vase mode, cooling buffer), run the G-code analyser
    // and export G-code into file.
    void process_layers(
        const Print                                                   &print,
        const ToolOrdering                                            &tool_ordering,
        const std::vector<const PrintInstance*>                       &print_object_instances_ordering,
        const std::vector<std::pair<double, ObjectsLayerToPrint>>   &layers_to_print,
        const GCode::SmoothPathCache                                  &smooth_path_cache_global,
        GCodeOutputStream                                             &output_stream);
    // Process all layers of a single object instance (sequential mode) with a parallel pipeline:
    // Generate G-code, run the filters (vase mode, cooling buffer), run the G-code analyser
    // and export G-code into file.
    void process_layers(
        const Print                             &print,
        const ToolOrdering                      &tool_ordering,
        ObjectsLayerToPrint                      layers_to_print,
        const size_t                             single_object_idx,
        const GCode::SmoothPathCache            &smooth_path_cache_global,
        GCodeOutputStream                       &output_stream);

    void            set_extruders(const std::vector<unsigned int> &extruder_ids, const PrintConfigView& config);
    std::string     preamble(const double z_offset);
    // The progress command of the flavor (GCodeWriter::update_progress()), or its placeholder.
    std::string progress_line(unsigned int num, unsigned int count, bool allow_100 = false) const;
    std::string change_layer(
        double previous_layer_z,
        double print_z,
        bool vase_mode,
        const std::optional<Point> first_point,
        const bool first_layer,
        const Biz::Slicing::ExtrudeConfig& config,
        const bool continues_spiral = false
    );
    std::string extrude_smooth_path(
        const GCode::SmoothPath &smooth_path,
        const bool is_loop,
        const std::string_view description,
        const double speed,
        const Biz::Slicing::ExtrudeConfig& config,
        const std::size_t wipe_offset = 0,
        // The speed is the small perimeter speed of the region printing the path.
        const bool is_small_perimeter = false
    );
    // The region whose speeds apply to the path, nullptr for the region printing the path.
    // See split_extrusions_by_speed_regions().
    const PrintRegion* speed_region(const ExtrusionAttributes& path_attributes) const;
    const Biz::Slicing::ExtrudeConfig& speed_region_config(const PrintRegion& region);
    std::string extrude_skirt(
        GCode::SmoothPath smooth_path,
        const ExtrusionFlow& extrusion_flow_override,
        const Biz::Slicing::ExtrudeConfig& config
    );

    std::vector<InstanceToPrint> sort_print_object_instances(
        // Object and Support layers for the current print_z, collected for a single object, or for possibly multiple objects with multiple instances.
        const std::vector<ObjectLayerToPrint>           &layers,
        // Ordering must be defined for normal (non-sequential print).
        const std::vector<const PrintInstance*>         *ordering,
        // For sequential print, the instance of the object to be printing has to be defined.
        const size_t                                     single_object_instance_idx);

    std::string extrude_perimeters(
        const PrintRegion &region,
        const std::vector<GCode::ExtrusionOrder::Perimeter> &perimeters,
        const InstanceToPrint &print_instance
    );

    std::string extrude_infill_ranges(
        const std::vector<InfillRange> &infill_ranges,
        const std::string &commment
    );

    void initialize_instance(
        const InstanceToPrint &print_instance,
        const ObjectLayerToPrint &layer_to_print,
        const bool is_first
    );

    std::string extrude_slices(
        const InstanceToPrint &print_instance,
        const ObjectLayerToPrint &layer_to_print,
        const std::vector<SliceExtrusions> &slices_extrusions
    );

    std::string extrude_support(
        const std::vector<GCode::ExtrusionOrder::SupportPath>& support_extrusions,
        const Biz::Slicing::ExtrudeConfig& config
    );

    enum class EnforceFirstZ {
        False,
        True
    };

    std::string generate_travel_gcode(
        const Points3& travel,
        const std::string& comment,
        const std::function<std::string()>& insert_gcode,
        const Biz::Slicing::ExtrudeConfig& config,
        const EnforceFirstZ enforce_first_z = EnforceFirstZ::False,
        const std::function<bool()>& use_short_distance_acceleration = []() { return false; }
    );
    Polyline generate_travel_xy_path(
        const Point& start,
        const Point& end,
        const bool needs_retraction,
        const Biz::Slicing::ExtrudeConfig& config
    );

    std::string travel_to(
        const Vec3crd &start_point,
        const Vec3crd &end_point,
        ExtrusionRole role,
        const std::string &comment,
        const std::function<std::string()>& insert_gcode,
        const Biz::Slicing::ExtrudeConfig& config,
        const EnforceFirstZ enforce_first_z = EnforceFirstZ::False
    );

    /**
     * @param vase_mode The layer is a spiral vase layer, the spiral vase filter keeps the moves with a Z word.
     * @param continues_spiral The layer is a spiral vase layer above another one, it neither travels nor retracts.
     */
    std::string travel_to_first_position(
        const Vec3crd& point,
        const double from_z,
        const ExtrusionRole role,
        const std::function<std::string()>& insert_gcode,
        const Biz::Slicing::ExtrudeConfig& config,
        const bool vase_mode        = false,
        const bool continues_spiral = false
    );

    /**
     * @brief Moves the print head to the travel height above the given Z: the lift above it for a retracted
     * travel, otherwise the Z itself.
     *
     * Used before a travel from an unknown position, e.g. after a tool change or the start G-code, which may
     * leave the print head at any height. Always emits the absolute Z, also when the travel is not lifted.
     */
    std::string travel_to_travel_height(
        const double z,
        const Biz::Slicing::ExtrudeConfig& config,
        const std::string_view comment
    );

    bool needs_retraction(
        const Polyline& travel,
        const Biz::Slicing::ExtrudeConfig& config,
        ExtrusionRole role = ExtrusionRole::None
    );

    enum class Retraction
    {
        // Before a travel: the retraction length of the tool.
        Travel,
        // Parking the tool at a tool change: its retraction length when the tool is disabled.
        ToolChange,
        // Parking the last tool at the end of the print, as at a tool change. The print does not
        // restart the tool, so no extra length on restart is kept.
        EndOfPrint,
    };

    std::string retract_and_wipe(
        const std::vector<double>& retract_speed,
        double travel_speed,
        Retraction retraction = Retraction::Travel,
        bool reset_e          = true
    );
    std::string     unretract() { return m_writer.unretract(); }

    std::string set_extruder(
        unsigned int extruder_id,
        double print_z,
        const Domain::ConfigView& config,
        const std::optional<Vec2d>& toolchange_return_position = std::nullopt
    );

    // Line contexts (side-band metadata of the G-code lines, see Biz::libpgcode::LineContext).
    // Fills the object table and the line context object indices of the print instances.
    void init_line_contexts(const Print& print);
    // Returns a marker with the fields of m_line_context changed since the last marker (all fields if full).
    // Must be emitted at a line start only.
    std::string line_context_marker(bool full = false);
    // Surrounds a block of custom G-code with markers of its line source. A non-empty block is
    // terminated by a newline if it does not end with one.
    std::string with_line_source(Biz::libpgcode::LineSource source, std::string gcode);
    // Inserts a tool marker before each tool selection (see Biz::libpgcode::tool_selection()) of a custom
    // G-code. The lines before a selection keep the previous tool. In the tool change of the wipe tower,
    // the selections are detected on the C-style unescaped lines.
    std::string with_tool_selections(const std::string& gcode);
    // G-code of the wipe tower (priming, tool change, final purge) with its line source and role.
    std::string wipe_tower_gcode(const std::function<std::string()>& generate);
    // Escapes the line context markers in the output of a custom G-code.
    std::string escape_custom_gcode(std::string gcode) const;
    void set_line_context_object(const PrintInstance* instance);
    // GCode::LabelObjects::maybe_change_instance() and maybe_stop_instance() with the line context markers.
    std::string label_change_instance();
    std::string label_stop_instance();

    bool line_distancer_is_required(
        const std::vector<unsigned int>& extruder_ids,
        const std::vector<InstanceToPrint>& instances_to_print
    );

    Seams::Placer                       m_seam_placer;

    /* Origin of print coordinates expressed in unscaled G-code coordinates.
       This affects the input arguments supplied to the extrude*() and travel_to()
       methods. */
    Vec2d                               m_origin;
    std::vector<Vec2d> m_extruder_offset;
    std::vector<bool> m_wipe_enabled;
    // scaled G-code resolution
    double                              m_scaled_resolution;
    GCodeWriter                         m_writer;

    struct PlaceholderParserIntegration {
        void reset();
        void init(const GCodeWriter &config);
        void update_from_gcodewriter(const GCodeWriter &writer, const std::optional<WipeTowerData>& wipe_tower_data, double used_filament_compensation);
        void validate_output_vector_variables();

        Biz::Parser::PlaceholderParser parser;
        // For random number generator etc.
        Biz::Parser::PlaceholderParser::ContextData context;
        // Collection of templates, on which the placeholder substitution failed.
        std::map<std::string, std::string>  failed_templates;
        // Input/output from/to custom G-code block, for returning position, retraction etc.
        Biz::Parser::IO::Config             output_config;
        // Caches of the data passed to the script.
        size_t                              num_extruders;
        std::vector<double>                 position;
        std::vector<double>                 e_position;
        std::vector<double>                 e_retracted;
        std::vector<double>                 e_restart_extra;
    } m_placeholder_parser_integration;

    OozePrevention                      m_ooze_prevention;
    GCode::Wipe                         m_wipe;
    GCode::LabelObjects                 m_label_objects;
    // The line context of the G-code being generated and the line context as last emitted by a marker.
    Biz::libpgcode::LineContext m_line_context;
    Biz::libpgcode::LineContext m_line_context_emitted;
    Biz::libpgcode::ObjectTable m_line_context_object_table;
    // The thumbnails for the G-code post-processors, read by _do_export() if the plan has any.
    std::vector<GCode::PostProcessThumbnail> m_post_process_thumbnails;
    // While a post-processing plan is active, the progress commands of the flavor are written as
    // placeholders, see GCode::LAYER_PROGRESS_PLACEHOLDER.
    bool m_progress_placeholders{false};
    std::unordered_map<const PrintInstance*, int32_t> m_line_context_objects;
    // Number of the tools a tool selection can select, the same as the tool count of the G-code processor.
    size_t m_line_context_tool_count{0};
    // The flavor of the tool selections.
    Domain::GCodeFlavor m_line_context_flavor{Domain::GCodeFlavor::gcfRepRapSprinter};

    // Ids of the islands extruded so far on the current layer, per print instance. An island keeps its id
    // when its extrusions are split between extruders.
    struct LineContextIslands
    {
        std::unordered_map<const LayerIsland*, int32_t> ids;
        int32_t next{0};
    };

    std::unordered_map<const PrintInstance*, LineContextIslands> m_line_context_islands;
    // Island, perimeter ordinal and loop kind of the paths extruded next, set by extrude_slices() and
    // extrude_perimeters() and applied to the line context by _extrude().
    int32_t m_path_island{-1};
    int16_t m_path_ordinal{-1};
    Biz::libpgcode::LoopKind m_path_loop{Biz::libpgcode::LoopKind::None};
    // The custom G-code is unescaped C-style before it is written (the wipe tower tool changes).
    bool m_custom_gcode_unescaped{false};
    AvoidCrossingPerimeters             m_avoid_crossing_perimeters;
    JPSPathFinder                       m_avoid_crossing_curled_overhangs;
    RetractWhenCrossingPerimeters       m_retract_when_crossing_perimeters;
    GCode::TravelObstacleTracker        m_travel_obstacle_tracker;
    bool                                m_enable_loop_clipping;
    // If enabled, the G-code generator will put following comments at the ends
    // of the G-code lines: _EXTRUDE_SET_SPEED, _WIPE, _BRIDGE_FAN_START, _BRIDGE_FAN_END
    // Those comments are received and consumed (removed from the G-code) by the CoolingBuffer.pm Perl module.
    bool                                m_enable_cooling_markers;
    // Markers for the Pressure Equalizer to recognize the extrusion type.
    // The Pressure Equalizer removes the markers from the final G-code.
    bool                                m_enable_extrusion_role_markers;
    // Keeps track of the last extrusion role passed to the processor
    Slic3r::Domain::GCodeExtrusionRole m_last_processor_extrusion_role;
    // How many times will change_layer() be called?
    // change_layer() will update the progress bar.
    unsigned int                        m_layer_count;
    // Progress bar indicator. Increments from -1 up to layer_count.
    int                                 m_layer_index;
    unsigned int                        m_toolchange_count{ 0 };
    // Current layer processed. In sequential printing mode, only a single copy will be printed.
    // In non-sequential mode, all its copies will be printed.
    const Layer*                        m_layer;
    // m_layer is an object layer and it is being printed over raft surface.
    bool                                m_object_layer_over_raft;
    // Configs of the regions whose speeds apply to parts of the extrusions of other regions, see speed_region().
    std::unordered_map<const PrintRegion*, Biz::Slicing::ExtrudeConfig> m_speed_region_configs;
    std::map<unsigned, double>          m_volumetric_speed;
    // Support for the extrusion role markers. Which marker is active?
    Slic3r::Domain::GCodeExtrusionRole m_last_extrusion_role;
    // Support for G-Code Processor
    float                               m_last_height{ 0.0f };
    float                               m_last_layer_z{ 0.0f };
    // Whether the last layer was a spiral vase layer.
    bool m_last_layer_vase{false};
    float                               m_max_layer_z{ 0.0f };
    float                               m_last_width{ 0.0f };

    bool m_window_collapsed{false};

    std::optional<Vec3d>                m_previous_layer_last_position;
    std::optional<Vec3d>                m_previous_layer_last_position_before_wipe;
    bool                                m_moved_to_first_layer_point{false};
    // The last move of a ramping layer change, which ends above the first point of the layer. change_layer()
    // defers it: travel_to_first_position() emits it after the layer G-code and after the label of the object which
    // starts the layer, so that the travel into the object belongs to its label block and the nozzle returns to the
    // first point after a layer G-code which moves it. Any other move takes it first, see
    // take_pending_layer_change_move(). The writer and last_position already are at its end.
    std::string                         m_pending_layer_change_move;
    // The first point of the layer, in the coordinates of the print, above which m_pending_layer_change_move ends.
    std::optional<Point>                m_pending_layer_change_first_point;

    // This needs to be populated during the layer processing!
    std::unique_ptr<CoolingBuffer>      m_cooling_buffer;
    std::unique_ptr<SpiralVase>         m_spiral_vase;
    std::unique_ptr<GCodeFindReplace>   m_find_replace;
    std::unique_ptr<PressureEqualizer>  m_pressure_equalizer;
    std::unique_ptr<GCode::WipeTowerIntegration> m_wipe_tower;

    // Current fan speed set by dynamic fan speed control.
    std::optional<float>                m_current_dynamic_fan_speed;

    // Heights (print_z) at which the skirt has already been extruded.
    std::vector<double>               m_skirt_done;
    // Has the brim been extruded already? Brim is being extruded only for the first object of a multi-object print.
    bool                                m_brim_done;
    // Flag indicating whether the nozzle temperature changes from 1st to 2nd layer were performed.
    bool                                m_second_layer_things_done;
    // G-code that is due to be written before the next extrusion
    std::string                         m_pending_pre_extrusion_gcode;
    // Pointer to currently exporting PrintObject and instance index.
    GCode::PrintObjectInstance          m_current_instance;
    // Back-pointer to Print (const).
    const Print*                        m_print;

    struct EmitModifiers {
        EmitModifiers(bool emit_fan_speed_reset, bool emit_bridge_fan_start, bool emit_bridge_fan_end)
            : emit_fan_speed_reset(emit_fan_speed_reset), emit_bridge_fan_start(emit_bridge_fan_start), emit_bridge_fan_end(emit_bridge_fan_end) {}

        EmitModifiers() : EmitModifiers(true, true, true) {};

        static EmitModifiers create_with_disabled_emits() {
            return {false, false, false};
        }

        bool emit_fan_speed_reset  = true;
        bool emit_bridge_fan_start = true;
        bool emit_bridge_fan_end   = true;
    };

    std::string _extrude(
        const ExtrusionAttributes& attribs,
        const Geometry::ArcWelder::Path& path,
        std::string_view description,
        double speed,
        const Biz::Slicing::ExtrudeConfig& config,
        const EmitModifiers& emit_modifiers = EmitModifiers()
    );

    void                                print_machine_envelope(GCodeOutputStream &file, const Print &print);
    std::string                         _process_start_gcode(const Print &print, unsigned int current_extruder_id);
    void                                _print_first_layer_chamber_temperature(GCodeOutputStream &file, const Print &print, const std::string &gcode, int temp, bool wait, bool accurate);
    void                                _print_first_layer_bed_temperature(GCodeOutputStream &file, const Print &print, const std::string &gcode, unsigned int first_printing_extruder_id, bool wait);
    void                                _print_first_layer_extruder_temperatures(GCodeOutputStream &file, const Print &print, const std::string &gcode, unsigned int first_printing_extruder_id, bool wait);
    // On the first printing layer. This flag triggers first layer speeds.
    bool                                on_first_layer() const { return m_layer != nullptr && m_layer->id() == 0; }
    // To control print speed of 1st object layer over raft interface.
    bool                                object_layer_over_raft() const { return m_object_layer_over_raft; }

    // Fill in cache of smooth paths for perimeters, fills and supports of the given object layers.
    // Based on params, the paths are either decimated to sparser polylines, or interpolated with circular arches.
    static void                         smooth_path_interpolate(const ObjectLayerToPrint &layers, const GCode::SmoothPathCache::InterpolationParameters &params, GCode::SmoothPathCache &out);

    friend class GCode::Wipe;
    friend class GCode::WipeTowerIntegration;
    friend class PressureEqualizer;
};

std::vector<const PrintInstance*> sort_object_instances_by_model_order(const Print& print);

} // namespacer Slic3r

#endif
