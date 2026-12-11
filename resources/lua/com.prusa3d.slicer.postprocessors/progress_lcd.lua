-- Progress on the LCD: shows the layer and the estimated progress on the display of the printer
-- (M117) at the start of every layer, or of every n-th layer.
--
-- The progress comes from the statistics of the sliced G-code (ctx.stats): the time of the
-- layers before the current one against the estimated print time (normal mode). The message is a
-- template of the placeholder parser with these variables:
--   {progress_layer}      the number of the layer, 1 for the first one,
--   {progress_layers}     the number of layers,
--   {progress_percent}    the estimated progress in percent, a whole number,
--   {progress_remaining}  the estimated remaining time, e.g. "1h05m".
-- In a sequential print the layers of all objects are counted in the order they are printed.
local util = require("common.util")

info = {
    id = "progress_lcd",
    type = "gcode.post_processor",
    title = "Progress on LCD",
    params = {
        {name = "message", label = "Message", type = "string",
            default = "{progress_percent}% L{progress_layer}/{progress_layers} "
                .. "{progress_remaining}"},
        {name = "every", label = "Every n-th layer", type = "int", default = 1},
    },
}

-- A duration in seconds as text: "1h05m", "12m30s" or "45s".
local function duration(seconds)
    seconds = math.max(0, math.floor(seconds + 0.5))
    if seconds >= 3600 then
        return string.format("%dh%02dm", seconds // 3600, seconds % 3600 // 60)
    elseif seconds >= 60 then
        return string.format("%dm%02ds", seconds // 60, seconds % 60)
    end
    return string.format("%ds", seconds)
end

function process(gcode, ctx)
    local every = util.integer_param(ctx, "every", 1, 100000)

    -- The layers, and the estimated time before each of them. ctx.stats.layer_times has the time
    -- of each layer change of the sliced G-code, in print order.
    local layers = {}
    for range in gcode:layers() do
        layers[#layers + 1] = range
    end
    local times = ctx.stats.layer_times
    local total = 0
    for _, time in ipairs(times) do
        total = total + time
    end
    if total <= 0 then
        total = ctx.stats.time_normal or 0
    end
    if #layers == 0 then
        ctx.log.warn("The G-code has no layers, no progress is shown.")
    elseif #layers ~= #times then
        ctx.log.warn(string.format("The G-code has %d layers, the statistics %d: the progress "
            .. "is approximate.", #layers, #times))
    end

    local out = ctx.output
    local next_line = 1
    local elapsed = 0
    for number, range in ipairs(layers) do
        if (number - 1) % every == 0 then
            local percent = total > 0 and math.floor(elapsed * 100 / total) or 0
            local text = util.render(ctx, ctx.params.message, {
                progress_layer = number,
                progress_layers = #layers,
                progress_percent = math.min(percent, 100),
                progress_remaining = duration(total - elapsed),
            })
            -- A semicolon would start a comment of the command.
            text = text:gsub(";", ","):match("^%s*(.-)%s*$")
            -- After the layer change tags, so that the message belongs to the layer.
            local at = util.after_layer_tags(gcode, range)
            util.keep_range(out, next_line, at - 1)
            out:write("M117 " .. text)
            next_line = at
        end
        elapsed = elapsed + (times[number] or 0)
    end
    util.keep_range(out, next_line, gcode:count())
end
