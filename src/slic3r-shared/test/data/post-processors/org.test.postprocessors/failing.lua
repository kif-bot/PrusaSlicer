-- Fails: with ctx.fail() or with a Lua error, by the parameter.
info = {
    id = "failing",
    type = "gcode.post_processor",
    title = "Failing",
    params = {
        {name = "how", label = "How", type = "string", default = "fail"},
    },
}

function process(gcode, ctx)
    if ctx.params.how == "fail" then
        ctx.fail("The input is not supported.")
    elseif ctx.params.how == "pcall" then
        -- ctx.fail() cannot be caught.
        pcall(ctx.fail, "Failed inside pcall.")
        ctx.output:keep_range(1, gcode:count())
    else
        local value = nil
        return value.field
    end
end
