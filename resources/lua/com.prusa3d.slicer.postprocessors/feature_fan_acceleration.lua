-- Fan and acceleration per feature: prints one feature (extrusion role) with its own fan speed
-- and acceleration.
--
-- The feature is recognised by the role of the line context, the same names as the ;TYPE: tags.
-- When the print enters the feature, before its first extrusion, the fan speed and the
-- acceleration are set; when it leaves the feature, the values the sliced G-code had set are
-- restored. Fan and acceleration commands of the sliced G-code within the feature are replaced
-- (their values are restored after it). A fan speed of -1 or an acceleration of 0 is left as
-- sliced.
local util = require("common.util")

info = {
    id = "feature_fan_acceleration",
    type = "gcode.post_processor",
    title = "Fan and acceleration per feature",
    params = {
        {name = "role", label = "Feature", type = "combobox", default = "Bridge infill",
            allowed_values = {"Perimeter", "External perimeter", "Overhang perimeter",
                "Internal infill", "Solid infill", "Top solid infill", "Ironing", "Bridge infill",
                "Gap fill", "Skirt/Brim", "Support material", "Support material interface"}},
        {name = "fan", label = "Fan speed", type = "int", default = -1, unit = "%"},
        {name = "acceleration", label = "Acceleration", type = "int", default = 0,
            unit = "mm/s²"},
    },
}

-- The flavors whose firmware takes the print acceleration from M204 P (see GCodeWriter).
local M204_P_FLAVORS = {marlin2 = true, prusabuddy = true, reprapfirmware = true}
-- The flavors with another fan command than M106 / M107.
local OTHER_FAN_FLAVORS = {makerware = true, sailfish = true, mach3 = true, machinekit = true}

local function fan_command(value)
    if value <= 0 then
        return "M107"
    end
    return "M106 S" .. gcode.format_number(value, 0)
end

function process(gcode, ctx)
    local role = ctx.params.role
    local fan = util.integer_param(ctx, "fan", -1, 100)
    local acceleration = util.integer_param(ctx, "acceleration", 0, 100000)
    if fan < 0 and acceleration == 0 then
        ctx.fail("Set a fan speed or an acceleration.")
    end
    local flavor = ctx.config:get("gcode_flavor")
    if fan >= 0 and OTHER_FAN_FLAVORS[flavor] then
        ctx.fail("The fan speed is not supported for the G-code flavor " .. flavor .. ".")
    end
    if acceleration > 0 and flavor == "repetier" then
        ctx.fail("The acceleration is not supported for the G-code flavor " .. flavor .. ".")
    end
    -- The fan as the firmware takes it (0 to 255).
    local fan_value = fan >= 0 and fan * 255 / 100 or nil
    local acceleration_letter = M204_P_FLAVORS[flavor] and "P" or "S"

    -- The print acceleration a line of the sliced G-code sets, or nil.
    local function sliced_acceleration(line)
        if line.cmd ~= "M204" then
            return nil
        end
        return line:get(acceleration_letter)
    end

    -- The acceleration before the first one of the sliced G-code: the default of the print
    -- settings, else the maximum of the printer.
    -- Slot 0: the value of the first extruder, also of a value that the extruders can override.
    local restore_acceleration = ctx.config:get("default_acceleration", 0)
    if restore_acceleration <= 0 then
        restore_acceleration = ctx.config:get("machine_max_acceleration_extruding", 0)
    end

    local out = ctx.output
    local inside = false
    local found = false
    local restore_fan = 0
    for line in gcode:lines() do
        local in_role = line.ctx.role == role
        if inside and not in_role then
            -- Leaves the feature.
            inside = false
            if fan_value ~= nil then
                out:write(fan_command(restore_fan))
            end
            if acceleration > 0 then
                out:write("M204 " .. acceleration_letter .. util.mm(restore_acceleration))
            end
        elseif not inside and in_role and util.is_extrusion(line) then
            -- Enters the feature.
            inside = true
            found = true
            restore_fan = line.state.fan
            if fan_value ~= nil then
                out:write(fan_command(fan_value))
            end
            if acceleration > 0 then
                if restore_acceleration <= 0 then
                    ctx.fail("The acceleration to restore after the feature is not known: the "
                        .. "G-code sets none before it, and the printer settings have no default.")
                end
                out:write("M204 " .. acceleration_letter .. util.mm(acceleration))
            end
        end

        local cmd = line.cmd
        local sliced = sliced_acceleration(line)
        if sliced ~= nil then
            restore_acceleration = sliced
        end
        if inside and fan_value ~= nil and (cmd == "M106" or cmd == "M107") then
            -- Replaced by the fan of the feature, restored after it.
            if cmd == "M107" then
                restore_fan = 0
            else
                restore_fan = line.S or 255
            end
        elseif inside and acceleration > 0 and sliced ~= nil then
            -- Replaced by the acceleration of the feature, restored after it. The other values
            -- of the command (e.g. the travel acceleration T) are kept.
            local rest = line:with{[acceleration_letter] = false, comment = false}
            if rest ~= "M204" then
                out:write(rest)
            end
        else
            out:keep(line)
        end
    end
    if inside then
        if fan_value ~= nil then
            out:write(fan_command(restore_fan))
        end
        if acceleration > 0 then
            out:write("M204 " .. acceleration_letter .. util.mm(restore_acceleration))
        end
    end
    if not found then
        ctx.log.warn("The G-code has no " .. role .. ".")
    end
end
