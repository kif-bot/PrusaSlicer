-- Keeps the G-code and renames the output to existing.<extension> on export.
info = {
    id = "rename",
    type = "gcode.post_processor",
    title = "Rename output",
}

function process(gcode, ctx)
    ctx.output:keep_range(1, gcode:count())
end

function on_export(info, ctx)
    info:set_output_name("existing")
    ctx.log.warn("Renamed the output to existing.")
end
