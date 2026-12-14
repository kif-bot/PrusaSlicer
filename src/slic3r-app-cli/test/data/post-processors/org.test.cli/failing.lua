-- Always fails.
info = {
    id = "failing",
    type = "gcode.post_processor",
    title = "Failing",
}

function process(gcode, ctx)
    ctx.fail("The command line test post-processor failed.")
end
