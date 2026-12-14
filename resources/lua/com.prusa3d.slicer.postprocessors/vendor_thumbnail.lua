-- Vendor thumbnail: adds a thumbnail in a block of comments with a keyword of your choice at the
-- top of the file, for printers whose firmware looks for its own keyword rather than for the
-- thumbnails the slicer writes (thumbnails in the printer settings).
--
-- The block has the layout of the thumbnails of the slicer, with the image encoded as PNG, JPG
-- or QOI in base64:
--   ; <keyword> begin <width>x<height> <length of the base64 text>
--   ; <base64 text, 78 characters per line>
--   ; <keyword> end
-- The image is the thumbnail of that size, or the largest thumbnail scaled to that size. The
-- post-processor asks the slicer for a 300x300 thumbnail (info.thumbnails), so there is always
-- one when the slicer can render thumbnails.
local util = require("common.util")

info = {
    id = "vendor_thumbnail",
    type = "gcode.post_processor",
    title = "Vendor thumbnail",
    thumbnails = {{w = 300, h = 300}},
    params = {
        {name = "keyword", label = "Keyword", type = "string", default = "vendor_thumbnail"},
        {name = "format", label = "Format", type = "combobox", default = "png",
            allowed_values = {"png", "jpg", "qoi"}},
        {name = "width", label = "Width", type = "int", default = 300, unit = "px"},
        {name = "height", label = "Height", type = "int", default = 300, unit = "px"},
    },
}

-- The characters of base64 text per line.
local LINE_LENGTH = 78
-- The keywords of the thumbnails of the slicer.
local SLICER_KEYWORDS = {thumbnail = true, thumbnail_JPG = true, thumbnail_QOI = true}

-- The thumbnail of the size, else the largest one.
local function source_image(thumbnails, width, height)
    local best = nil
    for _, thumbnail in ipairs(thumbnails) do
        local img = thumbnail.image
        if img ~= nil then
            if thumbnail.width == width and thumbnail.height == height then
                return img
            end
            if best == nil or img.width * img.height > best.width * best.height then
                best = img
            end
        end
    end
    return best
end

function process(gcode, ctx)
    local keyword = ctx.params.keyword
    local format = ctx.params.format
    local width = util.integer_param(ctx, "width", 16, 1024)
    local height = util.integer_param(ctx, "height", 16, 1024)
    if not keyword:match("^[%w_]+$") then
        ctx.fail("The keyword must be letters, digits and underscores, not \"" .. keyword .. "\".")
    end
    if SLICER_KEYWORDS[keyword] then
        ctx.fail("The keyword " .. keyword .. " is the keyword of the thumbnails of the slicer.")
    end
    if format ~= "png" and format ~= "jpg" and format ~= "qoi" then
        ctx.fail("The format must be png, jpg or qoi, not \"" .. format .. "\".")
    end

    util.keep_range(ctx.output, 1, gcode:count())

    local img = source_image(ctx.thumbnails(), width, height)
    if img == nil then
        ctx.log.warn("No thumbnail is available, the vendor thumbnail is not added.")
        return
    end
    if img.width ~= width or img.height ~= height then
        img = img:resize(width, height)
    end
    local text = base64.encode(image.encode(img, format))

    local lines = {string.format(";\n; %s begin %dx%d %d", keyword, width, height, #text)}
    for i = 1, #text, LINE_LENGTH do
        lines[#lines + 1] = "; " .. text:sub(i, i + LINE_LENGTH - 1)
    end
    lines[#lines + 1] = string.format("; %s end\n;", keyword)
    ctx.header:prepend(table.concat(lines, "\n"))
end
