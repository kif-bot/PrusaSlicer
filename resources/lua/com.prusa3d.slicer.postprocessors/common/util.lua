-- Helpers shared by the post-processors of this bundle.
--
-- This file is a Lua module, not a post-processor: it is in a subdirectory of the bundle, so the
-- slicer never runs it as an entry. The post-processors load it with require("common.util").
local util = {}

-- The comments the slicer reads back when it analyses the post-processed G-code (the reserved
-- tags, see doc/Plugin_API.md), and the placeholders it replaces afterwards. A post-processor must
-- keep these lines as they are.
local RESERVED_PREFIXES = {
    ";TYPE:",
    ";WIPE_START",
    ";WIPE_END",
    ";HEIGHT:",
    ";WIDTH:",
    ";LAYER_CHANGE",
    ";COLOR_CHANGE",
    ";PAUSE_PRINT",
    ";CUSTOM_GCODE",
    ";MOVING_UNRETRACT_START",
    ";MOVING_UNRETRACT_END",
    ";_GP_",
}

-- True if the line is a reserved tag or a placeholder of the slicer.
function util.is_reserved(line)
    local text = line.raw:match("^%s*(.*)$")
    for _, prefix in ipairs(RESERVED_PREFIXES) do
        if text:sub(1, #prefix) == prefix then
            return true
        end
    end
    return false
end

-- True if the line is a move that extrudes. Uses the move kind of the line context, which the
-- slicer derives for every line; without it, the text and the modal state of the line.
function util.is_extrusion(line)
    local kind = line.ctx.kind
    if kind ~= nil then
        return kind == "extrude"
    end
    local cmd = line.cmd
    if cmd ~= "G1" and cmd ~= "G2" and cmd ~= "G3" then
        return false
    end
    local e = line.E
    if e == nil or (line.X == nil and line.Y == nil) then
        return false
    end
    local state = line.state
    if state.absolute_e then
        return e > state.e
    end
    return e > 0
end

-- The fields of a line context that out:write() can set.
local CONTEXT_FIELDS = {
    "layer", "z", "role", "object", "tool", "loop", "perimeter_depth", "perimeter_ordinal",
    "island",
}

-- The context overrides of out:write() that give a written line the context of `line`: every
-- field it has, the others cleared.
function util.context_of(line)
    local context = line.ctx
    local overrides = {}
    for _, name in ipairs(CONTEXT_FIELDS) do
        local value = context[name]
        if value ~= nil then
            overrides[name] = value
        elseif name ~= "z" then
            -- false clears a field; z has no "unknown" value, it goes with the layer.
            overrides[name] = false
        end
    end
    return overrides
end

-- The index of the first extruding line of a layer range of gcode:layers(), or the first line
-- of the range if it has none.
function util.first_extrusion(gcode, range)
    for line in gcode:lines(range.first, range.last) do
        if util.is_extrusion(line) then
            return line.index
        end
    end
    return range.first
end

-- The index of the first line of a layer range after the comments that start it (the layer
-- change tags), or the line after the range if it has only comments.
function util.after_layer_tags(gcode, range)
    for line in gcode:lines(range.first, range.last) do
        if line.cmd ~= nil then
            return line.index
        end
    end
    return range.last + 1
end

-- A parameter that must be a number from `min` to `max`; fails the post-processor otherwise.
function util.number_param(ctx, name, min, max)
    local value = ctx.params[name]
    if type(value) ~= "number" or value ~= value or value < min or value > max then
        ctx.fail(string.format("The parameter %s must be from %s to %s, not %s.", name,
            tostring(min), tostring(max), tostring(value)))
    end
    return value
end

-- A parameter that must be an integer from `min` to `max`; fails the post-processor otherwise.
function util.integer_param(ctx, name, min, max)
    local value = util.number_param(ctx, name, min, max)
    if math.type(value) ~= "integer" then
        ctx.fail(string.format("The parameter %s must be a whole number, not %s.", name,
            tostring(value)))
    end
    return value
end

-- A template rendered by ctx.render() with the variables `vars`, as a single line. Without the
-- placeholder parser (the command line tool `plugin post-process` has none), only the variables
-- of the template are replaced. Fails the post-processor if the template is not valid.
function util.render(ctx, template, vars)
    local ok, text = pcall(ctx.render, template, vars)
    if not ok then
        if not tostring(text):find("ctx.render() is not available", 1, true) then
            ctx.fail("The template \"" .. template .. "\" is not valid: " .. tostring(text))
        end
        text = template:gsub("{([%w_]+)}", function(name)
            local value = vars[name]
            if value ~= nil then
                return tostring(value)
            end
        end)
    end
    return (text:gsub("[\r\n]+", " "))
end

-- A number as G-code text with at most 3 decimal places.
function util.mm(value)
    return gcode.format_number(value, 3)
end

-- Keeps the lines `first` to `last` of the input (nothing if the range is empty).
function util.keep_range(out, first, last)
    if first <= last then
        out:keep_range(first, last)
    end
end

-- A key that tells the objects of a sequential print apart: the object of a layer range, "all"
-- for a range without an object.
function util.object_key(object)
    if object == nil then
        return "all"
    end
    return object.id .. "/" .. object.instance
end

return util
