-- Pause at height: pauses the print before the first layer above a height, for example to insert
-- magnets or nuts into a cavity.
--
-- The pause is written with gcode.pause_block(): the slicer shows it in the preview and in the
-- print time like a pause added in the layer slider, and the printer gets the pause G-code of
-- the printer settings (pause_print_gcode). Like a color change of the slicer, the pause comes
-- right before the first extrusion of the layer, after the layer change. In a sequential print
-- (complete_objects), each object pauses at the height.
local util = require("common.util")

info = {
    id = "pause_at_height",
    type = "gcode.post_processor",
    title = "Pause at height",
    params = {
        {name = "height", label = "Pause above", type = "float", default = 10.0, unit = "mm"},
        -- A template of the placeholder parser: {layer_z} is the height of the first layer
        -- printed after the pause, {layer_num} its number (0 is the first layer).
        {name = "message", label = "Message", type = "string", default = "Paused at {layer_z} mm"},
    },
}

-- Layers this close to the height count as below it (the heights are floats).
local EPSILON = 1e-4

-- The message of the pause before a layer range (a single line: it goes to a comment and to an
-- M117 command).
local function message(ctx, range)
    return util.render(ctx, ctx.params.message, {
        layer_z = tonumber(util.mm(range.z)),
        layer_num = range.index,
    })
end

function process(gcode, ctx)
    local height = util.number_param(ctx, "height", 0, 10000)
    local out = ctx.output

    -- The line each pause comes before, with its layer range.
    local pauses = {}
    local paused = {}
    for range in gcode:layers() do
        local key = util.object_key(range.object)
        if not paused[key] and range.z > height + EPSILON then
            paused[key] = true
            pauses[#pauses + 1] = {line = util.first_extrusion(gcode, range), range = range}
        end
    end
    if #pauses == 0 then
        ctx.log.warn(string.format("No layer is above %s mm, the print is not paused.",
            util.mm(height)))
    end
    table.sort(pauses, function(a, b) return a.line < b.line end)

    -- Copies the input around the pauses in ranges, the fast path of the output.
    local next_line = 1
    for _, pause in ipairs(pauses) do
        util.keep_range(out, next_line, pause.line - 1)
        out:write(gcode.pause_block(message(ctx, pause.range)))
        next_line = pause.line
    end
    util.keep_range(out, next_line, gcode:count())
end
