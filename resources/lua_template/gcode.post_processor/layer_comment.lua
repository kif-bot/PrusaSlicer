-- A G-code post-processor: adds a comment after each layer change.
-- Every top-level .lua file of the bundle is a post-processor; Lua modules go into
-- subdirectories and are loaded with require. See doc/Plugin_API.md.
info = {
    id = "layer_comment",
    type = "gcode.post_processor",
    title = "Layer comment",
    params = {
        {name = "text", label = "Text", type = "string", default = "Hello world"},
    },
}

-- Writes the new body of the G-code: every line is kept, a comment is added after each layer
-- change.
function process(gcode, ctx)
    local out = ctx.output
    for line in gcode:lines() do
        out:keep(line)
        if line.raw == ";LAYER_CHANGE" then
            out:write("; " .. ctx.params.text .. " (layer " .. tostring(line.ctx.layer) .. ")")
        end
    end
end
