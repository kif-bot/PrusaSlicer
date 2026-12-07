-- Requests a thumbnail size, reports the thumbnails in a comment.
info = {
    id = "thumbnails",
    type = "gcode.post_processor",
    title = "Thumbnails",
    thumbnails = {{w = 32, h = 24}},
}

function process(gcode, ctx)
    ctx.output:keep_range(1, gcode:count())
    for _, thumbnail in ipairs(ctx.thumbnails()) do
        ctx.output:write(string.format("; thumbnail %dx%d %s", thumbnail.width, thumbnail.height,
            tostring(thumbnail.in_gcode)))
    end
end
