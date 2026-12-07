-- Uses a module of the bundle.
info = {
    id = "modules",
    type = "gcode.post_processor",
    title = "Modules",
}

function process(gcode, ctx)
    local util = require("lib.util")
    ctx.output:keep_range(1, gcode:count())
    ctx.output:write(util.comment())
end
