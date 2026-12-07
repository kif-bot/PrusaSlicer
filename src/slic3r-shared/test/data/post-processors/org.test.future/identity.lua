info = {
    id = "identity",
    type = "gcode.post_processor",
    title = "Identity of the API 2",
}

function process(gcode, ctx)
    ctx.output:keep_range(1, gcode:count())
end
