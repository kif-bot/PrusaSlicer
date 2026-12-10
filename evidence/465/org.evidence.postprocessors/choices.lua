-- Keeps the G-code. Its parameters include choices without choices: one without allowed_values and
-- one with a mistyped key; the parameters dialog leaves them out.
info = {
    id = "choices",
    type = "gcode.post_processor",
    title = "Choices",
    params = {
        {name = "empty", label = "Choice without choices", type = "combobox", default = "a"},
        {name = "typo", label = "Choice with a mistyped key", type = "combobox", default = "a",
         allowed_value = {"a", "b"}},
        {name = "mode", label = "Mode", type = "combobox", default = "fast",
         allowed_values = {"fast", "slow"}},
        {name = "level", label = "Level", type = "combobox", default = 2,
         allowed_values = {"1", "2"}},
    },
}

function process(gcode, ctx)
    ctx.output:keep_range(1, gcode:count())
    ctx.log.warn("Mode " .. tostring(ctx.params.mode) .. ", level " .. tostring(ctx.params.level)
        .. ", choice " .. tostring(ctx.params.empty) .. ".")
end
