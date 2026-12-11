-- Label objects: labels the objects for the firmware, so that a failed object can be cancelled
-- during the print: EXCLUDE_OBJECT for Klipper, M486 for Marlin, Prusa firmware and
-- RepRapFirmware (the G-code flavor of the printer settings decides).
--
-- The objects come from ctx.objects and the object of each line context, which the slicer
-- provides whether or not it labels the objects itself (gcode_label_objects). The definitions of
-- the objects (with their outline, the rectangle of their bounding box) are added to the header
-- of the file; every part of an object in a layer is wrapped in a start and an end command.
-- If the slicer already labels the objects, the G-code is left as it is.
local util = require("common.util")

info = {
    id = "label_objects",
    type = "gcode.post_processor",
    title = "Label objects (Klipper, M486)",
}

local M486_FLAVORS = {marlin = true, marlin2 = true, prusabuddy = true, reprapfirmware = true}

-- The names of the objects: the name of the object, with the instance if it has several, unique
-- and, for Klipper, without spaces and special characters.
local function object_names(objects, klipper)
    local instances = {}
    for _, object in ipairs(objects) do
        instances[object.id] = (instances[object.id] or 0) + 1
    end
    local names = {}
    local used = {}
    for i, object in ipairs(objects) do
        local name = object.name
        if name == "" then
            name = "object " .. (object.id + 1)
        end
        if instances[object.id] > 1 then
            name = string.format("%s (Instance %d)", name, object.instance + 1)
        end
        if klipper then
            name = name:gsub("[%s\"#%%&'*%-./:;<>\\]", "_")
        else
            name = name:gsub("[%c\"]", "_")
        end
        while used[name] do
            name = name .. "_"
        end
        used[name] = true
        names[i] = name
    end
    return names
end

-- The definition of an object for EXCLUDE_OBJECT_DEFINE: its center and the rectangle of its
-- bounding box.
local function klipper_definition(name, object)
    local min, max = object.bbox.min, object.bbox.max
    local outline = string.format("[[%s,%s],[%s,%s],[%s,%s],[%s,%s]]",
        util.mm(min.x), util.mm(min.y), util.mm(max.x), util.mm(min.y),
        util.mm(max.x), util.mm(max.y), util.mm(min.x), util.mm(max.y))
    return string.format("EXCLUDE_OBJECT_DEFINE NAME='%s' CENTER=%s,%s POLYGON=%s", name,
        util.mm((min.x + max.x) / 2), util.mm((min.y + max.y) / 2), outline)
end

-- The index of an object view of a line context in ctx.objects.
local function object_index(objects, object)
    for i, candidate in ipairs(objects) do
        if candidate.id == object.id and candidate.instance == object.instance then
            return i
        end
    end
    return nil
end

function process(gcode, ctx)
    local out = ctx.output
    local objects = ctx.objects
    if ctx.config:get("gcode_label_objects") ~= "disabled" then
        ctx.log.warn("The slicer labels the objects already (gcode_label_objects), the G-code is "
            .. "left as it is.")
        util.keep_range(out, 1, gcode:count())
        return
    end
    if #objects == 0 then
        ctx.log.warn("The G-code has no objects to label.")
        util.keep_range(out, 1, gcode:count())
        return
    end
    local flavor = ctx.config:get("gcode_flavor")
    local klipper = flavor == "klipper"
    if not klipper and not M486_FLAVORS[flavor] then
        ctx.fail("Labelling objects is not supported for the G-code flavor " .. flavor .. ".")
    end
    local rrf = flavor == "reprapfirmware"
    local names = object_names(objects, klipper)

    -- The definitions, at the end of the header.
    if klipper then
        for i, object in ipairs(objects) do
            ctx.header:append(klipper_definition(names[i], object))
        end
    else
        ctx.header:append("M486 T" .. #objects)
        for i = 1, #objects do
            if rrf then
                ctx.header:append(string.format("M486 S%d A\"%s\"", i - 1, names[i]))
            else
                ctx.header:append(string.format("M486 S%d\nM486 A%s", i - 1, names[i]))
            end
            ctx.header:append("M486 S-1")
        end
    end

    local function start_object(index, line)
        if klipper then
            out:write("EXCLUDE_OBJECT_START NAME='" .. names[index] .. "'")
        else
            out:write("M486 S" .. (index - 1))
        end
        -- The firmware may skip the extrusions of a cancelled object: with absolute extrusion
        -- the position of the extruder is set to what the G-code expects.
        if line.state.absolute_e then
            out:write("G92 E" .. gcode.format_number(line.state.e, 5))
        end
    end

    local function end_object(index)
        if klipper then
            out:write("EXCLUDE_OBJECT_END NAME='" .. names[index] .. "'")
        else
            out:write("M486 S-1")
        end
    end

    -- The object being labelled, and its layer.
    local current = nil
    local current_layer = nil
    for line in gcode:lines() do
        local context = line.ctx
        local object = context.object
        local index = object and object_index(objects, object)
        if current ~= nil and (index ~= current or context.layer ~= current_layer) then
            -- Moves between the parts of the object stay inside its label; another object,
            -- another layer or anything else without an object ends it.
            local kind = context.kind
            local between = index == nil and context.layer == current_layer
                and (line.cmd == nil or kind == "travel" or kind == "retract"
                    or kind == "unretract" or kind == "wipe" or kind == "zhop")
            if not between then
                end_object(current)
                current = nil
            end
        end
        if current == nil and index ~= nil then
            start_object(index, line)
            current = index
            current_layer = context.layer
        end
        out:keep(line)
    end
    if current ~= nil then
        end_object(current)
    end
end
