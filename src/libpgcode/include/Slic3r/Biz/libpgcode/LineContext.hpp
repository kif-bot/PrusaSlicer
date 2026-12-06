#pragma once

#include "Slic3r/Domain/BoundingBox.hpp"
#include "Slic3r/Domain/GCodeExtrusionRole.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace Slic3r::Biz::libpgcode {

/**
 * @brief Kind of a G-code line, the move the G-code processor detects on it (never carried by context
 * markers, see ProcessorConfig::line_kinds_enabled).
 *
 * Extrude: a move extruding in XY; Travel: a move without extrusion, or retracting while moving;
 * Retract: a retraction without a move (including a firmware retraction); Unretract: a priming without
 * an XY move, or while moving if the move is tagged as such; Wipe: a move between the wipe tags; ZHop:
 * a travel upwards in Z only; Other: anything else, including the moves which do not change the
 * position.
 */
enum class MoveKind : uint8_t
{
    Other,
    Extrude,
    Travel,
    Retract,
    Unretract,
    Wipe,
    ZHop,
    Count
};

/**
 * @brief Origin of a G-code line.
 */
enum class LineSource : uint8_t
{
    Prologue,
    Epilogue,
    Generated,
    StartGCode,
    EndGCode,
    BeforeLayerGCode,
    LayerGCode,
    ToolChangeGCode,
    // start_filament_gcode, after the start G-code for the first tool and at each tool change.
    FilamentStartGCode,
    // end_filament_gcode, at each tool change and before the end G-code.
    FilamentEndGCode,
    ColorChange,
    Pause,
    // The custom template item of the layer slider (template_custom_gcode).
    Template,
    // The free-text custom G-code item of the layer slider.
    CustomGCode,
    BetweenObjects,
    WipeTower,
    PostProcessor,
    Count
};

/**
 * @brief Kind of the perimeter loop a line belongs to.
 */
enum class LoopKind : uint8_t
{
    None,
    Contour,
    Hole,
    Count
};

/**
 * @brief Side-band metadata of a G-code line, produced by the G-code generator.
 *
 * Contexts are interned (see LineContextTable), lines refer to them by index.
 */
struct LineContext
{
    // Layer index, -1 before the first layer. In sequential printing, the index restarts with each object.
    int32_t layer{-1};
    // print_z of the layer.
    float z{0.f};
    Domain::GCodeExtrusionRole role{Domain::GCodeExtrusionRole::None};
    MoveKind kind{MoveKind::Other};
    // Index into the ObjectTable of the G-code, -1: no object.
    int32_t object{-1};
    int16_t tool{-1};
    LineSource source{LineSource::Generated};
    // 1-based index of the post-processor in the plan, for LineSource::PostProcessor only.
    uint16_t source_plugin{0};
    LoopKind loop{LoopKind::None};
    // 0 = external perimeter, -1: not a perimeter.
    int16_t perimeter_depth{-1};
    // Print order of the perimeter within its island, 0 = first, -1: not a perimeter.
    int16_t perimeter_ordinal{-1};
    // Island id, unique within (layer, object instance), -1: no island.
    int32_t island{-1};

    bool operator==(const LineContext& other) const;

    bool operator!=(const LineContext& other) const
    {
        return !(*this == other);
    }
};

struct LineContextHash
{
    size_t operator()(const LineContext& context) const;
};

/**
 * @brief Object instance referenced by LineContext::object.
 */
struct ObjectInfo
{
    // Index of the object in the model.
    int32_t id{-1};
    std::string name;
    // Index of the instance within the object.
    int32_t instance{-1};
    Domain::BoundingBox3d bbox;

    bool operator==(const ObjectInfo& other) const;
};

using ObjectTable = std::vector<ObjectInfo>;

/**
 * @brief Interned set of line contexts. Lines store a 32-bit index into the table.
 */
class LineContextTable
{
public:
    /**
     * @brief Returns the index of the given context, adding it to the table if it is new.
     */
    uint32_t intern(const LineContext& context);

    const LineContext& operator[](uint32_t index) const
    {
        return m_contexts[index];
    }

    size_t size() const
    {
        return m_contexts.size();
    }

    bool empty() const
    {
        return m_contexts.empty();
    }

private:
    std::vector<LineContext> m_contexts;
    std::unordered_map<LineContext, uint32_t, LineContextHash> m_index;
};

/**
 * @brief Context returned for lines of a G-code without contexts (e.g. G-code loaded from a file).
 */
const LineContext& unknown_line_context();

} // namespace Slic3r::Biz::libpgcode
