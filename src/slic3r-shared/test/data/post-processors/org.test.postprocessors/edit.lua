-- Scales the feed rates, marks each layer change and adds header lines.
info = {
    id = "edit",
    type = "gcode.post_processor",
    title = "Edit",
    params = {
        {name = "factor", label = "Feed rate factor", type = "float", default = 1},
        {name = "marker", label = "Marker", type = "string", default = "MARK"},
    },
}

function process(gcode, ctx)
    local out = ctx.output
    for line in gcode:lines() do
        if line.cmd == "G1" and line.F then
            out:write(line:with{F = line.F * ctx.params.factor})
        else
            out:keep(line)
        end
        if line.raw == ";LAYER_CHANGE" then
            out:write("; " .. ctx.params.marker .. " " .. tostring(line.ctx.layer))
        end
    end
    ctx.header:prepend("; prepended by " .. ctx.plugin.id)
    ctx.header:append("; appended by " .. ctx.plugin.id)
end
