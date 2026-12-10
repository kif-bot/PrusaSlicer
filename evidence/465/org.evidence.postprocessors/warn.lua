-- Keeps the G-code, warns while processing it and while exporting it; the export takes a while.
info = {
    id = "warn",
    type = "gcode.post_processor",
    title = "Check export",
    params = {
        {name = "work", label = "Export work", type = "int", default = 400000000},
    },
}

function process(gcode, ctx)
    ctx.output:keep_range(1, gcode:count())
    ctx.log.warn("The G-code has " .. tostring(gcode:count()) .. " lines.")
end

function on_export(info, ctx)
    local sum = 0
    for i = 1, ctx.params.work do
        sum = sum + i
    end
    ctx.log.warn("Checked " .. info.output_name .. " before the export.")
end
