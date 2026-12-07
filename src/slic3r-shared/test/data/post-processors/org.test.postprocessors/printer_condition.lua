-- Only for one printer model.
info = {
    id = "printer_condition",
    type = "gcode.post_processor",
    title = "Printer condition",
    condition = "printer.model == \"COREONE\"",
}

function process(gcode, ctx)
    ctx.output:keep_range(1, gcode:count())
end
