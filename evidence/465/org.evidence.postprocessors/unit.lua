-- Keeps the G-code and warns with its parameters. "\176C" is "°C" as a plugin file saved in
-- Latin-1 has it: the single byte 0xB0, which is not UTF-8.
info = {
    id = "unit",
    type = "gcode.post_processor",
    title = "Unit",
    params = {
        {name = "unit", label = "Unit", type = "combobox", default = "plain",
         allowed_values = {"plain", "\176C"}},
        {name = "ratio", label = "Ratio", type = "float", default = 0.5},
    },
}

function process(gcode, ctx)
    ctx.output:keep_range(1, gcode:count())
    local unit = ctx.params.unit
    if unit ~= "plain" then
        unit = "byte " .. tostring(string.byte(unit, 1))
    end
    ctx.log.warn("Unit " .. unit .. ", ratio " .. tostring(ctx.params.ratio) .. ".")
end
