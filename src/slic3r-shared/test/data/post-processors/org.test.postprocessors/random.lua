-- Writes random numbers, the same for the same parameters.
info = {
    id = "random",
    type = "gcode.post_processor",
    title = "Random",
    params = {
        {name = "salt", label = "Salt", type = "int", default = 0},
    },
}

function process(gcode, ctx)
    ctx.output:keep_range(1, gcode:count())
    ctx.output:write(string.format("; random %d %d %d", math.random(1000000), math.random(1000000),
        math.random(1000000)))
end
