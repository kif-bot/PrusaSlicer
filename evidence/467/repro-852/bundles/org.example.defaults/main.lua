info = {
    id = "main",
    type = "gcode.post_processor",
    title = "Defaults",
    params = {
        {name = "tolerance", label = "Tolerance", type = "float", default = 0.02},
        {name = "height", label = "Height", type = "float", default = 10.0},
    },
}

function process(gcode, ctx)
    ctx.log.warn("tolerance = " .. tostring(ctx.params.tolerance)
        .. ", height = " .. tostring(ctx.params.height))
    ctx.output:keep_range(1, gcode:count())
end
