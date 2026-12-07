-- Keeps every line: the output is the input.
info = {
    id = "identity",
    type = "gcode.post_processor",
    title = "Identity",
}

function process(gcode, ctx)
    for line in gcode:lines() do
        ctx.output:keep(line)
    end
end
