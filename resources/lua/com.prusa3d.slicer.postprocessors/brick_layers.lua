-- Brick layers: prints every other inner perimeter half a layer higher, so that the perimeters
-- interlock like the bricks of a wall. This makes the walls stronger between the layers.
--
-- The inner perimeters of an odd depth (perimeter_depth 1, 3, ... of the line context; 0 is the
-- external perimeter) are raised by half the height of their layer. In the first layer of an
-- object with such perimeters (never the first layer of the print) they are extruded 1.5 times
-- to fill the gap below them. In the last such layer they stay at the layer height and are
-- extruded half, so that the top stays flat. The external perimeter and the even inner
-- perimeters are not changed.
--
-- Needs relative extrusion (use_relative_e_distances) and at least two perimeters; does nothing
-- in spiral vase mode. It reads every line of the G-code twice, a performance case of the API.
local util = require("common.util")

info = {
    id = "brick_layers",
    type = "gcode.post_processor",
    title = "Brick layers",
}

-- A line of a raised perimeter (of a layer above the first one).
local function is_brick(context)
    local depth = context.perimeter_depth
    return depth ~= nil and depth % 2 == 1 and context.role == "Perimeter"
        and context.layer ~= nil and context.layer > 0
end

function process(gcode, ctx)
    local out = ctx.output
    if ctx.config:get("spiral_vase") then
        ctx.log.warn("Brick layers do nothing in spiral vase mode.")
        util.keep_range(out, 1, gcode:count())
        return
    end
    if not ctx.config:get("use_relative_e_distances") then
        ctx.fail("Brick layers need relative extrusion: enable use_relative_e_distances in the "
            .. "printer settings.")
    end

    -- First pass: per object, the first and the last layer with raised perimeters, and the
    -- height of each of its layers (the distance to its previous layer).
    local first_layer, last_layer, heights = {}, {}, {}
    local previous_z, last_seen = {}, {}
    for line in gcode:lines() do
        local context = line.ctx
        local object = context.object
        if object ~= nil and context.layer ~= nil and util.is_extrusion(line) then
            local key = util.object_key(object)
            local layer = context.layer
            if last_seen[key] ~= layer then
                -- The first extrusion of the object in this layer.
                heights[key] = heights[key] or {}
                if previous_z[key] ~= nil then
                    heights[key][layer] = context.z - previous_z[key]
                end
                previous_z[key] = context.z
                last_seen[key] = layer
            end
            if is_brick(context) then
                first_layer[key] = first_layer[key] or layer
                last_layer[key] = layer
            end
        end
    end
    if next(first_layer) == nil then
        ctx.log.warn("The G-code has no inner perimeters to raise (with perimeter depth "
            .. "information and at least two perimeters).")
        util.keep_range(out, 1, gcode:count())
        return
    end

    -- Second pass. A block is a run of lines of raised perimeters of one layer and one object.
    -- It starts at an extrusion, so that the layer change keeps its height, and ends at the
    -- first line of another context.
    local block_key, block_layer = nil, nil
    -- The Z shift and the extrusion factor of the current block.
    local shift, factor = 0, 1
    for line in gcode:lines() do
        local context = line.ctx
        local object = context.object
        local key = object and util.object_key(object)
        local brick = is_brick(context) and key ~= nil and first_layer[key] ~= nil
            and first_layer[key] ~= last_layer[key]

        if block_key ~= nil and not (brick and key == block_key and context.layer == block_layer)
        then
            -- Leaves the block: back to the height of the G-code.
            if shift ~= 0 then
                out:write("G1 Z" .. util.mm(line.state.z))
            end
            block_key, block_layer = nil, nil
        end
        if block_key == nil and brick and util.is_extrusion(line) then
            local layer = context.layer
            local height = heights[key][layer]
            if height ~= nil and height > 0 then
                block_key, block_layer = key, layer
                if layer == last_layer[key] then
                    shift, factor = 0, 0.5
                elseif layer == first_layer[key] then
                    shift, factor = height / 2, 1.5
                else
                    shift, factor = height / 2, 1
                end
                if shift ~= 0 then
                    out:write("G1 Z" .. util.mm(line.state.z + shift))
                end
            end
        end

        if block_key == nil then
            out:keep(line)
        else
            local changes = nil
            if shift ~= 0 and line.Z ~= nil then
                changes = {Z = line.Z + shift}
            end
            if factor ~= 1 and util.is_extrusion(line) then
                if line.state.absolute_e then
                    ctx.fail("Brick layers need relative extrusion (M83), the G-code uses "
                        .. "absolute extrusion at line " .. line.index .. ".")
                end
                changes = changes or {}
                changes.E = line.E * factor
            end
            if changes == nil then
                out:keep(line)
            else
                out:write(line:with(changes), util.context_of(line))
            end
        end
    end
    if block_key ~= nil and shift ~= 0 then
        -- The G-code ended inside a block.
        local last = gcode:line(gcode:count())
        out:write("G1 Z" .. util.mm(last.Z or last.state.z))
    end
end
