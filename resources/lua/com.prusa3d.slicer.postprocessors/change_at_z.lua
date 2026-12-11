-- Change at Z: sets the nozzle temperature and the speed factor from a height on, in steps, for
-- example for a temperature tower or a speed tower.
--
-- Above `start_height` the print is divided into steps of `step_height` (one step up to the top
-- with a step height of 0). Step k (0 is the first one) prints at `temperature` + k *
-- `temperature_step` and at `speed` + k * `speed_step` percent of the sliced speeds (M220). A
-- temperature or a speed of 0 is left as sliced. The values are set before the first extrusion
-- of the first layer of each step, and the temperature commands of the sliced G-code within the
-- steps (e.g. the change after the first layer, but not those of the end G-code) are rewritten to
-- the value of the step. Below the start height, e.g. for the next object of a sequential print,
-- the sliced temperature and 100 % speed apply again.
local util = require("common.util")

info = {
    id = "change_at_z",
    type = "gcode.post_processor",
    title = "Change at Z (temperature and speed tower)",
    params = {
        {name = "start_height", label = "Start above", type = "float", default = 1.0, unit = "mm"},
        {name = "step_height", label = "Step height", type = "float", default = 5.0, unit = "mm"},
        {name = "temperature", label = "Temperature", type = "int", default = 0, unit = "°C"},
        {name = "temperature_step", label = "Temperature per step", type = "int", default = 0,
            unit = "°C"},
        {name = "speed", label = "Speed", type = "int", default = 0, unit = "%"},
        {name = "speed_step", label = "Speed per step", type = "int", default = 0, unit = "%"},
    },
}

local EPSILON = 1e-4
local MIN_TEMPERATURE, MAX_TEMPERATURE = 100, 450
local MIN_SPEED, MAX_SPEED = 10, 1000

-- The step of a layer at `z`, nil below the start height.
local function step_at(z, start_height, step_height)
    if z <= start_height + EPSILON then
        return nil
    end
    if step_height == 0 then
        return 0
    end
    return math.floor((z - start_height - EPSILON) / step_height)
end

-- A temperature command that heats the nozzle of the current tool, not one of the end G-code
-- (which may switch the heater off at the end of the print).
local function heats_current_nozzle(line)
    if line.cmd ~= "M104" and line.cmd ~= "M109" then
        return false
    end
    local temperature = line.S
    if temperature == nil or temperature <= 0 then
        return false
    end
    local source = line.ctx.source
    if source == "end_gcode" or source == "filament_end_gcode" then
        return false
    end
    local tool = line.T
    return tool == nil or tool == line.state.tool
end

function process(gcode, ctx)
    local start_height = util.number_param(ctx, "start_height", 0, 10000)
    local step_height = util.number_param(ctx, "step_height", 0, 10000)
    local temperature = util.integer_param(ctx, "temperature", 0, MAX_TEMPERATURE)
    local temperature_step = util.integer_param(ctx, "temperature_step", -MAX_TEMPERATURE,
        MAX_TEMPERATURE)
    local speed = util.integer_param(ctx, "speed", 0, MAX_SPEED)
    local speed_step = util.integer_param(ctx, "speed_step", -MAX_SPEED, MAX_SPEED)
    if temperature == 0 and speed == 0 then
        ctx.fail("Set a temperature or a speed.")
    end

    -- The values of a step, checked against the limits.
    local function values(step)
        local t = temperature ~= 0 and temperature + step * temperature_step or nil
        local s = speed ~= 0 and speed + step * speed_step or nil
        if t ~= nil and (t < MIN_TEMPERATURE or t > MAX_TEMPERATURE) then
            ctx.fail(string.format("Step %d would print at %d °C, outside %d to %d °C.", step, t,
                MIN_TEMPERATURE, MAX_TEMPERATURE))
        end
        if s ~= nil and (s < MIN_SPEED or s > MAX_SPEED) then
            ctx.fail(string.format("Step %d would print at %d %% speed, outside %d to %d %%.",
                step, s, MIN_SPEED, MAX_SPEED))
        end
        return t, s
    end

    -- The step that starts at a line: the first extrusion of the first layer of a step (or of
    -- the first layer below the start height after a step, e.g. of the next object of a
    -- sequential print). false marks the end of the steps.
    local changes = {}
    local current = nil
    for range in gcode:layers() do
        local step = step_at(range.z, start_height, step_height)
        if step ~= current then
            local line = util.first_extrusion(gcode, range)
            if step == nil then
                changes[line] = false
            else
                changes[line] = step
            end
            current = step
        end
    end
    if next(changes) == nil then
        ctx.log.warn(string.format("No layer is above %s mm, nothing is changed.",
            util.mm(start_height)))
    end

    local out = ctx.output
    -- The step in effect, and the temperature the sliced G-code set last.
    local step = nil
    local step_temperature = nil
    local sliced_temperature = nil
    for line in gcode:lines() do
        local change = changes[line.index]
        if change ~= nil then
            if change == false then
                step, step_temperature = nil, nil
                if temperature ~= 0 and sliced_temperature ~= nil then
                    out:write("M104 S" .. util.mm(sliced_temperature))
                end
                if speed ~= 0 then
                    out:write("M220 S100")
                end
            else
                step = change
                local s
                step_temperature, s = values(step)
                if step_temperature ~= nil then
                    out:write("M104 S" .. step_temperature)
                end
                if s ~= nil then
                    out:write("M220 S" .. s)
                end
            end
        end
        if heats_current_nozzle(line) then
            sliced_temperature = line.S
            if step_temperature ~= nil then
                -- M109 keeps waiting, now for the temperature of the step.
                out:write(line:with{S = step_temperature})
            else
                out:keep(line)
            end
        elseif line.cmd == "M220" and step ~= nil and speed ~= 0 and line.S ~= nil then
            local _, s = values(step)
            out:write(line:with{S = s})
        else
            out:keep(line)
        end
    end
end
