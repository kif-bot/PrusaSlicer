-- Search and replace: replaces text in every line of the G-code.
--
-- By default the search text is plain text. With "Lua pattern" it is a Lua pattern
-- (https://www.lua.org/manual/5.4/manual.html#6.4.1) and the replacement may refer to its
-- captures as %1 ... %9 (%% is a percent sign). A replacement may contain line breaks ("\n" in
-- the text) to write several lines. A line that becomes empty is removed.
--
-- The reserved tags of the slicer (;TYPE:, ;LAYER_CHANGE, ... see doc/Plugin_API.md) are never
-- changed, so the preview of the result stays correct.
local util = require("common.util")

info = {
    id = "search_replace",
    type = "gcode.post_processor",
    title = "Search and replace",
    params = {
        {name = "search", label = "Search", type = "string", default = ""},
        {name = "replace", label = "Replace with", type = "string", default = ""},
        {name = "pattern", label = "Lua pattern", type = "bool", default = false},
    },
}

function process(gcode, ctx)
    local search = ctx.params.search
    local replacement = ctx.params.replace
    if search == "" then
        ctx.fail("Set the text to search for.")
    end
    -- The replacement may write lines: "\n" typed in the parameter is a line break.
    replacement = replacement:gsub("\\n", "\n")

    local pattern = search
    if ctx.params.pattern then
        local ok, message = pcall(string.find, "", pattern)
        if not ok then
            ctx.fail("The search text is not a valid Lua pattern: " .. tostring(message))
        end
    else
        -- The plain text as a pattern, the replacement without captures.
        pattern = search:gsub("[%^%$%(%)%%%.%[%]%*%+%-%?]", "%%%0")
        replacement = replacement:gsub("%%", "%%%%")
    end

    local out = ctx.output
    local replaced = 0
    for line in gcode:lines() do
        local raw = line.raw
        if raw:find(pattern) == nil or util.is_reserved(line) then
            out:keep(line)
        else
            local ok, text, count = pcall(string.gsub, raw, pattern, replacement)
            if not ok then
                ctx.fail("The replacement is not valid: " .. tostring(text))
            end
            replaced = replaced + count
            if text ~= "" then
                -- The new lines keep the context (layer, role, object ...) of the line.
                out:write(text, util.context_of(line))
            end
        end
    end
    if replaced == 0 then
        ctx.log.warn(string.format("\"%s\" was not found in the G-code.", search))
    else
        ctx.log.info(string.format("%d replacement(s) of \"%s\".", replaced, search))
    end
end
