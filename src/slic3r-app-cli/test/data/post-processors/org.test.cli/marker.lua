-- Marks the G-code: a header line and a line after the first layer change, both with the text.
-- on_export() renames the output, warns or aborts, by the parameters. "{plate}" in the new name
-- is replaced by the index of the plate.
info = {
    id = "marker",
    type = "gcode.post_processor",
    title = "Marker",
    params = {
        {name = "text", label = "Text", type = "string", default = "CLI_MARKER"},
        {name = "rename", label = "Rename to", type = "string", default = ""},
        {name = "warn", label = "Warning", type = "string", default = ""},
        {name = "abort", label = "Abort the export", type = "bool", default = false},
        {name = "spin", label = "Run forever", type = "bool", default = false},
    },
}

function process(gcode, ctx)
    if ctx.params.spin then
        while true do end
    end
    local out = ctx.output
    local marked = false
    for line in gcode:lines() do
        out:keep(line)
        if not marked and line.raw == ";LAYER_CHANGE" then
            out:write("; " .. ctx.params.text .. " body layer " .. tostring(line.ctx.layer))
            marked = true
        end
    end
    ctx.header:append("; " .. ctx.params.text .. " header")
    if ctx.params.warn ~= "" then
        ctx.log.warn(ctx.params.warn)
    end
end

function on_export(info, ctx)
    if ctx.params.warn ~= "" then
        ctx.log.warn("export " .. ctx.params.warn)
    end
    if ctx.params.abort then
        ctx.fail("The export was aborted by the test.")
    end
    if ctx.params.rename ~= "" then
        local index = ctx.plate.index or 0
        info:set_output_name((string.gsub(ctx.params.rename, "{plate}", tostring(index))))
    end
end
