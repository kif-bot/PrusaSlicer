-- Arc fitting: replaces runs of short straight extrusions that follow a curve by arcs (G2 / G3),
-- with geom.arc_fit(). Fewer, longer moves print curves more smoothly on firmware that plans
-- arcs, and make the G-code smaller.
--
-- A run is a sequence of G1 extrusions in the XY plane with the same line context, without a
-- feed rate change after its first move and with the same extrusion per mm (within 1 %). The
-- extrusion of a run is spread over the new moves by their length. Runs with absolute extrusion
-- or relative coordinates are left as they are. If the slicer fits arcs itself (arc_fitting), the
-- G-code is left as it is.
local util = require("common.util")

info = {
    id = "arc_fitting",
    type = "gcode.post_processor",
    title = "Arc fitting",
    params = {
        -- How far the arcs may be from the moves they replace. In µm, as an integer: a float
        -- default with a fraction is read as 0 (fork issue #852).
        {name = "tolerance", label = "Tolerance", type = "int", default = 20, unit = "µm"},
    },
}

-- The fewest moves of a run worth fitting.
local MIN_RUN = 3
-- The largest relative difference of the extrusion per mm within a run.
local FLOW_TOLERANCE = 0.01

local function distance(a, b)
    local dx, dy = b.x - a.x, b.y - a.y
    return math.sqrt(dx * dx + dy * dy)
end

-- The length of a segment of geom.arc_fit().
local function segment_length(segment)
    if segment.type == "line" then
        return distance(segment.from, segment.to)
    end
    local c = segment.center
    local start = math.atan(segment.from.y - c.y, segment.from.x - c.x)
    local stop = math.atan(segment.to.y - c.y, segment.to.x - c.x)
    local sweep = segment.ccw and stop - start or start - stop
    sweep = sweep % (2 * math.pi)
    return segment.radius * sweep
end

-- A move of a run: a G1 extrusion in the XY plane with relative extrusion and absolute
-- coordinates. Returns its end point, or nil.
local function run_move(line)
    if line.cmd ~= "G1" or line.Z ~= nil or not util.is_extrusion(line) then
        return nil
    end
    local state = line.state
    if state.absolute_e or not state.absolute_xyz then
        return nil
    end
    return {x = line.X or state.x, y = line.Y or state.y}
end

function process(gcode, ctx)
    local tolerance = util.integer_param(ctx, "tolerance", 1, 1000) / 1000
    local out = ctx.output
    if ctx.config:get("arc_fitting") ~= "disabled" then
        ctx.log.warn("The slicer fits arcs already (arc_fitting), the G-code is left as it is.")
        util.keep_range(out, 1, gcode:count())
        return
    end

    local fitted_runs = 0
    -- The lines of the current run, its points (the start and the end of every move), its
    -- extrusion and its length.
    local run, points, extrusion, length = {}, {}, 0, 0

    -- Writes the current run, as arcs if that gives fewer moves.
    local function flush()
        if #run == 0 then
            return
        end
        local segments = nil
        if #run >= MIN_RUN then
            local ok, result = pcall(geom.arc_fit, points, tolerance)
            if ok and #result < #run then
                segments = result
            end
        end
        if segments == nil then
            out:keep_range(run[1].index, run[#run].index)
        else
            fitted_runs = fitted_runs + 1
            local context = util.context_of(run[1])
            local feed_rate = run[1].F
            -- The extrusion of each move, from its share of the length; rounded on the running
            -- total, so that the total does not change.
            local done_length, written = 0, 0
            for i, segment in ipairs(segments) do
                done_length = done_length + segment_length(segment)
                local total = i == #segments and extrusion
                    or extrusion * done_length / length
                local e = tonumber(gcode.format_number(total - written, 5))
                written = written + e
                local words
                if segment.type == "line" then
                    words = string.format("G1 X%s Y%s", util.mm(segment.to.x),
                        util.mm(segment.to.y))
                else
                    words = string.format("%s X%s Y%s I%s J%s", segment.ccw and "G3" or "G2",
                        util.mm(segment.to.x), util.mm(segment.to.y),
                        util.mm(segment.center.x - segment.from.x),
                        util.mm(segment.center.y - segment.from.y))
                end
                words = words .. " E" .. gcode.format_number(e, 5)
                if i == 1 and feed_rate ~= nil then
                    words = words .. " F" .. util.mm(feed_rate)
                end
                out:write(words, context)
            end
        end
        run, points, extrusion, length = {}, {}, 0, 0
    end

    for line in gcode:lines() do
        local to = run_move(line)
        if to ~= nil then
            local from = {x = line.state.x, y = line.state.y}
            local move_length = distance(from, to)
            local e = line.E
            local continues = #run > 0 and move_length > 0 and line.F == nil
                and line.ctx == run[1].ctx
            if continues then
                -- The same extrusion per mm as the run so far.
                local flow = extrusion / length
                continues = math.abs(e / move_length - flow) <= FLOW_TOLERANCE * flow
            end
            if not continues then
                flush()
            end
            if move_length > 0 then
                if #run == 0 then
                    points[1] = from
                end
                run[#run + 1] = line
                points[#points + 1] = to
                extrusion = extrusion + e
                length = length + move_length
            else
                out:keep(line)
            end
        else
            flush()
            out:keep(line)
        end
    end
    flush()
    ctx.log.info(string.format("%d run(s) fitted with arcs.", fitted_runs))
end
