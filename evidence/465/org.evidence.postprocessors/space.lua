-- Keeps the G-code. Its id has a space, which an entry cannot store: Add does not offer it.
info = {
    id = "with space",
    type = "gcode.post_processor",
    title = "Space in id",
}

function process(gcode, ctx)
    ctx.output:keep_range(1, gcode:count())
end
