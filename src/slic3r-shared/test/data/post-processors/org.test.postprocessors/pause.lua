-- Inserts a pause before the given layer.
info = {
    id = "pause",
    type = "gcode.post_processor",
    title = "Pause at layer",
    params = {
        {name = "layer", label = "Layer", type = "int", default = 2},
        {name = "message", label = "Message", type = "string", default = "Insert magnets"},
    },
}

function process(gcode, ctx)
    local pause_at = nil
    for range in gcode:layers() do
        if range.index == ctx.params.layer then
            pause_at = range.first
            break
        end
    end
    for line in gcode:lines() do
        if line.index == pause_at then
            ctx.output:write(gcode.pause_block(ctx.params.message))
        end
        ctx.output:keep(line)
    end
end
