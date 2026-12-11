-- Rename with counter: numbers the exported files, e.g. part.gcode becomes part_0001.gcode, then
-- part_0002.gcode at the next export.
--
-- The G-code is not changed; the post-processor works in on_export(), which runs once for every
-- export or upload. The counter is kept in the store of the bundle (ctx.store), so it continues
-- across exports and sessions. It counts only exports that succeed: if the export is cancelled or
-- fails, the store is not written.
local util = require("common.util")

info = {
    id = "rename_counter",
    type = "gcode.post_processor",
    title = "Rename with counter",
    params = {
        {name = "digits", label = "Digits", type = "int", default = 4},
    },
}

-- The key of the counter in the store of the bundle, which all its post-processors share.
local COUNTER_KEY = "rename_counter.count"

function process(gcode, ctx)
    util.integer_param(ctx, "digits", 1, 9)
    util.keep_range(ctx.output, 1, gcode:count())
end

function on_export(info, ctx)
    local digits = util.integer_param(ctx, "digits", 1, 9)
    local ok, count = pcall(ctx.store.get, ctx.store, COUNTER_KEY)
    if not ok then
        -- E.g. the store cannot be read: the export goes on with its name.
        ctx.log.warn("The output keeps its name, the counter is not available: " .. tostring(count))
        return
    end
    if math.type(count) ~= "integer" or count < 0 then
        count = 0
    end
    count = count + 1
    ctx.store:set(COUNTER_KEY, count)

    -- The name without its extension (.gcode, .bgcode); set_output_name() adds the extension of
    -- the output format again.
    local name = info.output_name
    local stem = name:match("^(.+)%.[^.]+$") or name
    local renamed = string.format("%s_%0" .. digits .. "d", stem, count)
    local renamed_ok, message = pcall(info.set_output_name, info, renamed)
    if not renamed_ok then
        ctx.log.warn("The output keeps its name: " .. tostring(message))
    end
end
