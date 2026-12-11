# Prusa Slicer Plugin API

This is first version of Slice Plugin API, providing minimal operations to create new objects in Slicer project. 
This document should provide basic information on how plugin works in Prusa Slicer and how to create one.

## Getting started

To quickly create a hello world plugin, the Prusa Slicer CLI provides `plugin init` subcommand, so you can do 
something like this in your terminal:

```bash
cd <your_plugin_workspace>
/Applications/PrusaSlicer.app/Contents/MacOS/PrusaSlicer plugin init com.example.my-plugin 
```

Note: the snippet above is from macos and PrusaSlicer installed as ` /Applications/PrusaSlicer.app`, you may need
to provide path to you installation `PrusaSlicer` executable.

This command above will start interactive CLI wizard asking info about your new plugin and will create single lua file
with hello world like plugin in `com.example.my-plugin`. The info you entered can be changed in `manifest.json` file. 
Tip: for license field you can use Tab key to complete (or list known license identifiers).

To run the plugin in PrusaSlicer you will need to symlink (or copy) the `com.example.my-plugin` 
to `<config_dir>/lua/com.example.my-plugin` and run Plugins -> Rescan menu item command in Prusa Slicer. 

`plugin init --type gcode.post_processor` creates a bundle with a G-code post-processor instead. On the
command line, `--plugin-dir <dir>` loads the bundles of a directory for one run without installing them,
`--print-post-processors <bundle id>.<plugin id>` runs a post-processor when slicing, and
`plugin post-process --plugin <bundle id>.<plugin id> -o <output> <G-code file>` runs one on an existing
G-code file. See `--help` for the details.


## Plugin anatomy

- Plugins are grouped into _plugin bundles_ (a directory, e.g. `com.prusa3d.slicer.calibratuin`)
- Plugin bundles contains `manifest.json` metadata file and one or more plugins
- Each plugin is single .lua file located under specific directory (e.g. `(datadir)/lua` or `(configdir)/lua`).
- Plugin file has to define `info` variable with description of the plugin.
- Plugin file has to define `execute` function, that runs the plugin logic.

### Plugin Bundle Metadata `manifest.json`

The `manifest.json` file describes the plugin bundle.

Here is an example of bundled plugin manifest:

```
{
	"id": "com.prusa3d.slicer.calibration",
	"name": "Calibration patterns",
	"license": "AGPL-3.0-only",
	"min_slicer_version": "3.0.0",
	"version": "1.0.0",
	"author": "prusa3d",
	"description": "Calibration patterns",
	"required_apis": {
		"project.plugin": "1.0.0"
	}
}
```

This is list of recognized `manifest.json` fields. 

| Key                  | Required | Description                                                                         |
|:---------------------|:---------|:------------------------------------------------------------------------------------|
| `id`                 | Yes      | Unique identifer of plugin bundle in reverse DNS form  e.g. `com.example.my-plugin` |
| `name`               | Yes      | Human readable name of plugin bundle                                                |
| `license`            | Yes      | [SPDX identifier](https://spdx.org/licenses/) of license                            |
| `min_slicer_version` | Yes      | Minimal version of Prusa Slicer (e.g. `3.0.0`)                                      |
| `version`            | Yes      | Version of the plugin bundle                                                        |
| `author`             | Yes      | Unique author identifier (e.g. Prusa Account handle)                                |
| `description`        | No       | Description of the plugin bundle                                                    |
| `required_apis`      | Yes      | Map of Plugin APIs (key) and its required minimal version (value)                   |
| `category`           | No       | Category identifier                                                                 |
| `web`                | No       | Plugin bundle hompage web URL                                                       |
| `repo`               | No       | Plugin bundle source code repository URL                                            |                


### Plugin Metadata `info` structure

The table `info` describes plugin with following keys:
- `id` (string) plugin unique identifier, recommended is reverse domain name like notation
- `type` (string) type of plugin: `'project.plugin'`, or `'gcode.post_processor'` for a G-code post-processor
  (see [G-code post-processors](#g-code-post-processors)).
- `title` (string) displayed plugin name
- `menu` (string) menu item path to register the plugin under _Plugins_ menu item (e.g. `Calibration/My cool pattern`)
- `params` (array) list of parameter descriptions with following keys:
  - `name` (string) name of key in table as first argument passed to the `execute()` function.
  - `label` (string) displayed name in UI 
  - `type` (string) type of value / UI control, allowed values are:
    - `float` (UI: number input)
    - `int` (UI: number input)
    - `bool` (UI: checkbox)
    - `combox` (UI: combo box)
    - `font` (UI: combo box with fill)
  - `default` (number or string) default value, only for `type` in one of `float`, `int` or `bool`
  - `allowed_values` (array of strings) list of items to choose from, only for `type="combobox"`

### Plugin `execute` function

The function `execute(params)` takes single argument,a table based upon description in the `info.params`. 
Values was filled prior calling the function, by user in UI constructed according the same description.


### Complete minimal example

This is the legendary hello world as a Slicer Plugin:

```lua
info = {
    id = "com.prusa3d.slicer.hello_world",
    type = "project.plugin",
    title = "Hello world",
    menu = "Minimal/Hello world",
    params = {
        {name = "num", label = "Your lucky number", type = "int", default = 42}
    }
}

function execute(params) 
    print("Hello no " .. params.num .. "!")
end
```

Once scanned, it should appear in the main menu under _Plugins_ → _Minimal_ → _Hello world_. 
After activation a simple UI will appear, with single input item of given label, so the user can pass an integer number.
The number can be than read by script as `params.num` in the `print` statement.

### Security model

The plugin runtime is *intentionally limited and sandboxed*. 

There are two main restrictions to be aware of:
- no standard `os` and `io` modules are available,
- plugin can access (via `emboss_svg`, `load_stl` and `require`) only files that are in the same directory 
  as the plugin .lua file itself. 

## G-code post-processors

A G-code post-processor is a plugin of type `gcode.post_processor` that rewrites the G-code of a plate
after slicing. It runs inside the slicing pipeline, so the preview, the print time estimate and the
statistics show its result, and it can also run when the G-code is exported or uploaded. Post-processors
are enabled per preset in the lists `print_post_processors` and `printer_post_processors`; the
post-processors of the print settings run before those of the printer settings.

The bundle `com.prusa3d.slicer.postprocessors`, shipped with the slicer in
`resources/lua/com.prusa3d.slicer.postprocessors/`, has ten post-processors to start from; the examples
below come from them.

### Anatomy

A bundle requires the `gcode.post_processor` API in its `manifest.json`:

```json
"required_apis": {
    "gcode.post_processor": "1.0.0"
}
```

Each `.lua` file at the top level of the bundle is one post-processor. Files in subdirectories are not
post-processors: they are modules that the post-processors load with `require`. For example,
`require("common.util")` loads `common/util.lua` of the bundle. A module must be in a subdirectory of
the bundle, and its code runs again in each post-processor that requires it.

A post-processor defines the table `info` and the function `process`; the function `on_export` is
optional:

```lua
info = {
    id = "pause_at_height",          -- full id: <bundle id>.pause_at_height
    type = "gcode.post_processor",
    title = "Pause at height",
    condition = "printer.model == 'MK4S'",       -- optional
    params = {
        {name = "height", label = "Pause above", type = "float", default = 10.0, unit = "mm"},
    },
    thumbnails = { {w = 300, h = 300} },         -- optional
}

function process(gcode, ctx)
    -- Writes the whole new body to ctx.output.
end

function on_export(info, ctx)
    -- Optional: runs at each export or upload.
end
```

The keys of `info`:

- `id` (string): the id of the post-processor in its bundle. The full id is `<bundle id>.<id>`.
- `type`: `"gcode.post_processor"`.
- `title` (string): the name shown in the slicer.
- `condition` (string, optional): the printers the post-processor is for, in the language of the preset
  conditions (`printer.*`, `feeder.*` and `sheet.*` variables). The condition cannot read the
  configuration (e.g. `gcode_flavor`); check such values in `process` with `ctx.config` and
  `ctx.fail()`.
- `params` (array, optional): the parameters, each with `name` and `type`, and optionally `label`
  (the name by default), `default`, `unit` (shown next to the value) and `allowed_values` (for
  `combobox`). The types are `float`, `int`, `bool`, `string` and `combobox`. A parameter without a
  `default` is `false`, `0` or `""`. The parameters have no limits of their own: check them in
  `process`.
- `thumbnails` (array, optional): sizes `{w = <width>, h = <height>}` of thumbnails the post-processor
  needs in addition to those of the printer settings, from 1 to 999 pixels. They are rendered when the
  plate is sliced and come with `ctx.thumbnails()`.

`menu` has no use for this type, and other keys are ignored.

### Entry points

`process(gcode, ctx)` runs on the body of the G-code of a plate each time the plate is sliced. It reads
the body from `gcode` and writes the new body to `ctx.output`. **Lines that are not written are
deleted**, so a post-processor that changes nothing writes all lines:

```lua
function process(gcode, ctx)
    ctx.output:keep_range(1, gcode:count())
end
```

Returning normally means success. An error, or `ctx.fail()`, fails the slicing of the plate with the
message, the post-processor and the place in the script. The output of a post-processor is the input of
the next one in the list.

`on_export(info, ctx)` runs once for each export or upload of the G-code of a plate, for each enabled
post-processor in the order of the list. It sees the whole exported G-code, cannot change it, and can
rename the output (`info:set_output_name()`) and keep data between exports (`ctx.store`). An error or
`ctx.fail()` stops the export: nothing is written or uploaded.

### Sections of the G-code

The G-code of a plate has three parts:

- the **prologue**: the slicer's comments at the top of the file and its thumbnails, up to the first
  progress command;
- the **body**: the start G-code, the layers, the end G-code;
- the **epilogue**: the statistics and the configuration block at the end.

`process` reads and writes only the body. The slicer puts the file together as
`ctx.header:prepend()` lines, prologue, `ctx.header:append()` lines, the new body and the epilogue, so a
post-processor cannot break the thumbnails, the statistics or the configuration that the slicer and
the binary G-code depend on. In `on_export`, `info.gcode` is the whole file.

After the chain, the slicer analyses the new G-code again for the preview and the statistics, and checks
it:

- An empty body is an error, and so is a body without any extrusion.
- A null character, or a carriage return without a line feed (except in lines the slicer generated), is
  an error.
- A line containing `generated by PrusaSlicer`, or `prepared by` in the first five prepended header
  lines, is an error: in a binary G-code it would replace the information of the slicer.
- Lines that look like the metadata of the slicer, e.g. `; printer_model = MK4S`,
  `; estimated printing time (normal mode) = 1h` or `; thumbnail begin 16x16 100`, are turned into
  comments (`;; printer_model = MK4S`), with a warning. Such lines of the sliced G-code are kept.
- If the number of layer changes is different from that of the sliced G-code, there is a warning.

### Reserved tags

The slicer reads its own comments ("tags") in the G-code to show the preview and to compute the print
time: `;TYPE:`, `;LAYER_CHANGE`, `;HEIGHT:`, `;WIDTH:`, `;WIPE_START`, `;WIPE_END`, `;COLOR_CHANGE`,
`;PAUSE_PRINT`, `;CUSTOM_GCODE` and others. Keep these lines where they are: `out:keep()` and
`out:keep_range()` copy them unchanged. Without them, the preview of the post-processed G-code is
incomplete. Do not write them yourself either, with one exception: add a pause or a color change with
`gcode.pause_block()` and `gcode.color_change_block()`, which write them as the slicer does, so the
preview, the print time and the printer show them. `;Z:` is a comment of the slicer, not a tag.

The body also has the lines `;_GP_LAYER_PROGRESS_PLACEHOLDER` and `;_GP_END_PROGRESS_PLACEHOLDER`.
After the chain, the slicer replaces them with the progress commands of the printer (`M73`), counting
the layers again if the post-processors added or removed some. Keep them like the tags.

### Line context

Each line of the body has a context: what the slicer was printing when it wrote the line. The slicer
records it while it generates the G-code, without parsing comments. A post-processor reads it as
`line.ctx`. It is a read-only view: indexing, `pairs` and `#` work like on a table, but `type()` gives
`"userdata"` and an assignment is an error. The items of `ctx.objects` and their `bbox` are such views
too. Fields that are not known are `nil`.

| Field | Description |
|:--|:--|
| `layer` | The layer number, 0 for the first layer. `nil` before the first layer, e.g. in the start G-code. |
| `z` | The height of the layer in mm (with `layer`). |
| `role` | The extrusion role, with the names of `;TYPE:`: `"Perimeter"`, `"External perimeter"`, `"Overhang perimeter"`, `"Internal infill"`, `"Solid infill"`, `"Top solid infill"`, `"Ironing"`, `"Bridge infill"`, `"Gap fill"`, `"Skirt/Brim"`, `"Support material"`, `"Support material interface"`, `"Wipe tower"`, `"Custom"`. |
| `kind` | What the line does: `"extrude"`, `"travel"`, `"retract"`, `"unretract"`, `"wipe"`, `"zhop"` or `"other"`. Always present. |
| `object` | The object instance being printed, as in `ctx.objects`. |
| `tool` | The extruder, 0 for the first one. |
| `source` | Where the line comes from: `"prologue"`, `"epilogue"`, `"generated"`, `"start_gcode"`, `"end_gcode"`, `"before_layer_gcode"`, `"layer_gcode"`, `"tool_change_gcode"`, `"filament_start_gcode"`, `"filament_end_gcode"`, `"color_change"`, `"pause"`, `"template"`, `"custom_gcode"`, `"between_objects"`, `"wipe_tower"` or `"post_processor"`. Always present. |
| `source_plugin` | For lines a post-processor wrote: its position in the chain, 1 for the first one. |
| `loop` | For a perimeter: `"contour"` or `"hole"`. |
| `perimeter_depth` | For a perimeter: 0 for the outermost perimeter, 1 for the next one inside, ... |
| `perimeter_ordinal` | For a perimeter: its position in the printing order of the perimeters of its island. |
| `island` | The island of the layer the line belongs to. |

Two lines with the same context get the same table, so `line.ctx == other.ctx` tells whether two lines
have the same context. Note that the slicer sets the context of the `;LAYER_CHANGE` lines and of the
travel to a layer: the lines at the start of a layer already have the context of that layer.

The `plugin post-process` command derives the contexts from the tags of the file instead (see below):
there, only some of the fields are known.

### API reference

Line numbers are 1-based and count the lines of the body; a line number out of range is an error.
Coordinates are in mm, texts are UTF-8.

#### The input: `gcode`

| Member | Description |
|:--|:--|
| `gcode:count()` | The number of lines. |
| `gcode:line(i)` | The `Line` number `i`. |
| `gcode:lines([first [, last]])` | An iterator over the lines from `first` to `last` (the whole body by default): `for line in gcode:lines() do ... end`. |
| `gcode:layers()` | An iterator over the layer ranges: tables `{index, z, object, first, last}`. A range is a run of consecutive lines of one layer; `index` is the layer number, `z` its height and `first` and `last` its lines. In a sequential print (`complete_objects`), each layer of each object is a range of its own, in printing order, and `object` is the object; otherwise `object` is `nil`. Lines without a layer, e.g. the start G-code, are in no range. Without line contexts, there are no ranges. |
| `gcode:layer(index)` | An array of the ranges of a layer number: one range, or one per object in a sequential print. |

The input cannot be changed. `gcode` also has the functions of the global `gcode` module below.

#### `Line`

| Member | Description |
|:--|:--|
| `line.index` | The line number. `nil` for a line of `gcode.parse_line()`. |
| `line.raw` | The text of the line, without the line end. `tostring(line)` gives the same. |
| `line.cmd` | The command: `"G1"`, `"M104"`, `"T0"`, ... `nil` for an empty line or a comment. |
| `line.comment` | The text after the first `;`, without it, or `nil`. |
| `line.X`, `line.E`, ... | The value of a parameter (any upper-case letter), `nil` if the line does not have it. |
| `line:get(letter)`, `line:has(letter)` | The value of a parameter, and whether the line has it (also without a value, e.g. `G28 X`). The letter may be lower-case. |
| `line.ctx` | The line context (see above). `nil` for a line of `gcode.parse_line()`. |
| `line.state` | The state of the printer **before** the line: `{x, y, z, e, f, absolute_xyz, absolute_e, fan, tool}`, as the slicer tracks it from `G90`/`G91`, `M82`/`M83`, `G92`, `T` and `M106`/`M107`. `fan` is 0 to 255; `tool` is `nil` until a tool is selected. `nil` for a line of `gcode.parse_line()`. |
| `line:with(changes)` | The text of the line with some parameters changed: `line:with{X = 10, F = false}` sets `X` and removes `F`. `comment = "text"` replaces the comment and `comment = false` removes it. The numbers are written like the slicer writes them: 5 decimals for `E`, 3 for the other letters, without trailing zeros. Returns a string. |

A `Line` cannot be changed.

#### The output: `ctx.output`

| Member | Description |
|:--|:--|
| `out:keep(line)` | Writes a line of the input, with its context. |
| `out:keep_range(first, last)` | Writes the lines `first` to `last` of the input, with their contexts. Fast: prefer it for the lines that do not change. |
| `out:write(text_or_line [, overrides])` | Writes new lines: a text, which may have several lines separated by `\n`, or a `Line`. |
| `out:count()` | The number of lines written so far. |

The lines of `out:write()` get the context of the last line kept with `out:keep()` or
`out:keep_range()` (of the first line of the body before that), with `source = "post_processor"`.
`overrides` changes some fields: `role`, `layer`, `z`, `object` (an item of `ctx.objects`, its index
in `ctx.objects`, or a table `{id = ..., instance = ...}`), `tool`, `loop`, `perimeter_depth`,
`perimeter_ordinal` and `island`. `false` clears a field (except `z`). `kind` is derived from the text
of the line, and `source` cannot be changed. To write a changed line with its own context, use
`out:write(line:with{...}, ...)` with the fields of `line.ctx`.

#### `ctx`

| Member | Description |
|:--|:--|
| `ctx.params` | The parameters of the post-processor, completed with the defaults. |
| `ctx.config:get(key [, slot])` | A value of the configuration of the plate (print, printer, filament and extruder settings). Numbers, booleans and strings as they are; enumerations as their names (e.g. `"klipper"`); percentages as their number; vectors as arrays. With `slot` (0 for the first extruder), the value of one extruder. An unknown key is an error. |
| `ctx.plate` | The plate: `{index, id, name}`. `index` is the number of the plate the user sees, 1 for the first plate (`nil` if not known). `id` identifies the plate within the project. |
| `ctx.slicer` | `{version}`. |
| `ctx.plugin` | The post-processor: `{id, version, title}`; `id` is the full id, `version` that of its bundle. |
| `ctx.objects` | An array of the object instances of the plate: `{id, name, instance, bbox}`. `id` is the number of the object in the project, `instance` that of the instance in the object, both from 0; `bbox` is `{min = {x, y, z}, max = {x, y, z}}`. |
| `ctx.stats` | The statistics of the sliced G-code, **before** the post-processing: `{time_normal, time_stealth, filament_used_mm, filament_used_g, layer_times, layer_count, layer_z}`. The times are in seconds (`time_stealth` only with a stealth mode); `filament_used_mm` and `filament_used_g` have one value per extruder; `layer_times[i]` and `layer_z[i]` are the time and height of the `i`-th layer change. The filament tables are empty when the statistics are not complete. |
| `ctx.render(template [, vars])` | The text of a template of the placeholder parser of the slicer (as in the custom G-code), with the variables of the plate and those of `vars` (booleans, numbers and strings). The time variables give the time of the slicing. Not available in `plugin post-process`. |
| `ctx.thumbnails()` | An array of the thumbnails of the plate: `{width, height, image, in_gcode}`. `image` is an image of the `image` module; `in_gcode` tells whether the thumbnail is also written to the G-code. |
| `ctx.header:prepend(text)`, `ctx.header:append(text)` | Adds lines at the very top of the file, or at the end of the prologue. The lines of all post-processors are added in their order. Not available in `on_export`. |
| `ctx.log.info(message)` | Writes a message to the log of the slicer. `print()` does the same. |
| `ctx.log.warn(message)`, `ctx.log.error(message)` | Shows a warning to the user (a notification in the slicer, a message of the command line). The same message is shown once; after 20 messages, the others are counted. |
| `ctx.fail([message])` | Stops the post-processor with an error ("The post-processor failed" without a message). The post-processor fails even if a `pcall` catches the error. |

Note that `ctx.render`, `ctx.thumbnails`, `ctx.fail` and the functions of `ctx.log` are called with a
dot, the methods of `ctx.config`, `ctx.header`, `ctx.output` and `ctx.store` with a colon.

#### `on_export(info, ctx)`

| Member | Description |
|:--|:--|
| `info.target` | Where the G-code goes: `"file"`, `"removable_media"` or the type of the print host (e.g. `"prusalink"`, `"prusaconnect"`, `"octoprint"`). |
| `info.output_name` | The file name of the output, with its extension, without a directory. |
| `info.binary` | Whether the output is binary G-code. |
| `info.gcode` | The whole G-code, as the input of `process`: prologue, body and epilogue. |
| `info.timestamp` | The time of the export, ISO 8601 local time. |
| `info:set_output_name(name)` | Renames the output and returns the new name. The extension of the output format is added unless the name has it (in any case). The name must be a plain file name in UTF-8, at most 255 bytes with the extension: no path separators, no `..`, no control characters, none of `<>:"\|?*`, no leading dot or space, no trailing dot or space before the extension and no device name reserved on Windows. On the command line, a rename is ignored with a warning when `--output` names the file. |
| `ctx.store:get(key)`, `ctx.store:set(key, value)` | A store of values shared by the post-processors of the bundle, kept between exports and sessions. The values are strings, numbers and booleans; `nil` removes a key. A bundle stores at most 64 KiB, a key has at most 1024 bytes. The changes are saved only if the export succeeds. |

`ctx` has the members above except `ctx.output` and `ctx.header`; `ctx.stats` and `ctx.thumbnails()`
are those of the sliced plate.

#### The `gcode` module

| Function | Description |
|:--|:--|
| `gcode.parse_line(text)` | A `Line` of a text (its first line), without context and state. |
| `gcode.format_number(value, decimals)` | A number as the slicer writes it in G-code, e.g. `gcode.format_number(1.50, 3)` gives `"1.5"`. |
| `gcode.pause_block([message])` | The lines of a pause: `;PAUSE_PRINT`, with a message the lines `;PAUSE_PRINT_MESSAGE:<message>` and `M117 <message>`, then the pause G-code of the printer settings (`pause_print_gcode`). |
| `gcode.color_change_block([message [, tool [, color]]])` | The lines of a color change: `;COLOR_CHANGE,T<tool>[,<color>]`, `M117 <message>` with a message, then the color change G-code of the printer settings (`color_change_gcode`). `tool` is 0 to 255 (0 by default), `color` is `"#RRGGBB"`. |

Both blocks are texts to pass to `out:write()`. The G-code of the printer settings is rendered with the
placeholder parser where it is available.

#### The `geom` module

Points are tables `{x = <mm>, y = <mm>}`; polylines and polygons are arrays of points, and a set of
polygons is an array of polygons. Coordinates are at most 1000 mm from the origin, a call reads or
writes at most 2^20 points. The polygons of an input fill their area by the non-zero rule.

| Function | Description |
|:--|:--|
| `geom.arc_fit(points, tolerance)` | Fits arcs to a polyline, within `tolerance` mm (as the slicer's arc fitting does). Returns an array of segments `{type = "line" \| "arc", from, to}`; an arc also has `center`, `radius` and `ccw` (true if counterclockwise). |
| `geom.resample(polyline, step)` | Points every `step` mm along a polyline, with its first and last points. |
| `geom.bbox(points)` | `{min, max}` of the points, `nil` for no points. |
| `geom.convex_hull(points)` | The convex hull, a polygon. |
| `geom.offset(polygons, delta)` | The polygons grown by `delta` mm, or shrunk by a negative `delta`. |
| `geom.union(polygons [, other])` | The union of the polygons (and of `other`). |
| `geom.intersection(subject, clip)`, `geom.diff(subject, clip)` | The intersection and the difference of two sets of polygons. |

The results do not depend on the platform, except that `arc_fit` may differ in the last bits of a center
or a radius.

#### The `image` module

| Member | Description |
|:--|:--|
| `image.new(width, height)` | A new transparent image. |
| `image.decode(bytes)` | An image from PNG, JPG or QOI data (at most 256 MiB). An error if the data is not an image. |
| `image.encode(img, format [, options])` | The bytes of the image in a format: `"png"`, `"jpg"` or `"qoi"`. For `"jpg"`, `options` may be `{quality = 1..100}` (85 by default). |
| `img.width`, `img.height` | The size in pixels. |
| `img:get(x, y)` | The red, green, blue and alpha values (0 to 255) of a pixel. `x` and `y` start at 0 in the top left corner. |
| `img:set(x, y, r, g, b [, a])` | Sets a pixel; `a` is 255 by default. |
| `img:resize(width, height)` | A resized copy of the image. |

An image has at most 8192 pixels per side and 2^24 pixels; its pixels count against the memory limit.

#### The `json` and `base64` modules

| Function | Description |
|:--|:--|
| `json.encode(value)` | The JSON text of a value. A table with the keys 1 to n is an array, a table with string keys (or empty) is an object, written with its keys sorted. |
| `json.decode(text)` | The value of a JSON text (at most 16 MiB). `null` becomes `json.null`. |
| `json.null` | The JSON `null`. |
| `json.empty_array`, `json.as_array(t)` | An empty array, and a table marked to be written as an array even when empty (returns `t`). The arrays of `json.decode` keep that mark. |
| `base64.encode(bytes)`, `base64.decode(text)` | Base64 with the standard alphabet and padding. `decode` refuses whitespace and other characters. |

Nesting is limited to 128 levels.

### Limits

Each run of a post-processor has its own Lua state, with these limits:

| Limit | Default | Preference key | Command line |
|:--|:--|:--|:--|
| Time of `process` | 600 s | `post_process_timeout` | `--post-process-timeout <s>` |
| Time of `on_export` | 10 s | `post_process_export_timeout` | `--post-process-export-timeout <s>` |
| Memory | 1 GiB, or 4 times the size of the input if larger | `post_process_memory_limit` (MiB) | `--post-process-memory-limit <MiB>` |
| Output (body and header lines) | 8 times the size of the input + 64 MiB | `post_process_output_limit` (MiB) | `--post-process-output-limit <MiB>` |

The input is the body for `process` and the whole G-code for `on_export`. The keys are those of the
preferences of the slicer, in seconds or MiB; `-1` is the default and `0` means
no limit. The options of the command line override the preferences. A post-processor that exceeds a limit, or whose slicing is cancelled, stops at once:
`pcall` does not catch it, so the result never depends on the limits.

The limits are checked while Lua runs and in the functions of the slicer. A single call of a function of
the standard library is not interrupted: a pattern that backtracks a lot can run past the time limit.
To keep such calls short, the pattern functions of `string` refuse subjects longer than 16 MiB, and
`string.rep` and the pattern functions refuse results larger than the output limit.

The post-processors run in a sandbox: the `base`, `string`, `table` and `math` libraries without
`dofile`, `loadfile`, `load`, `string.dump` and `coroutine`; `collectgarbage` only counts the memory
(`collectgarbage("count")`); metatables with `__gc` are refused. There is no access to files, time or
the environment.

### Memory

The body of a large print has millions of lines. Read it line by line with `gcode:lines()` or by layer
ranges, and copy the lines that do not change with `out:keep_range()`: the lines are then copied in
native code, without creating Lua strings. Avoid copying the whole body into a Lua table. A post-processor
that changes a few places of the body, like `pause_at_height.lua`, finds the places first and then copies
the ranges between them.

### Determinism

The output of `process` must depend only on its input: the body and its contexts, the configuration, the
parameters, the statistics and the thumbnails. The slicer makes sure of what it can:

- `math.random` is seeded from the id and the parameters of the post-processor. `math.randomseed()`
  without arguments is an error; with a seed it works.
- The time variables of `ctx.render()` give the time of the slicing, and its random numbers are seeded.
- `tostring()` of tables, functions and userdata gives no address, `string.format("%p")` is an error, and
  `table.sort` puts equal elements in the same order in every run.
- The order of `pairs()` is not specified. It is the same for string keys, but it depends on addresses
  for tables, functions or userdata as keys: sort the keys if the order matters.
- `json.encode` writes the keys of objects sorted.

### Testing on the command line

The command line slices with post-processors like the slicer:

```bash
PrusaSlicer --plugin-dir my-bundles --print-post-processors com.example.my-plugin.my_post_processor \
    --export-gcode -o out.gcode model.3mf
```

- `--plugin-dir <dir>` loads the bundles of a directory, or a bundle directory, for this run only,
  without installing them. It may be repeated. A bundle given this way is used instead of an installed
  copy.
- `--print-post-processors <entry>` and `--printer-post-processors <entry>` replace the post-processors
  of the print and printer settings, one entry per option in the order of the options; an empty value
  gives an empty list. An entry is `<bundle id>.<plugin id>[@<version>]` (enabled, with the default
  parameters, the installed version when none is given) or a JSON entry such as
  `{"plugin": "com.example.my-plugin.my_post_processor", "version": "1.0.0", "enabled": true,
  "params": {"height": 5}}`.
- `--post-process-timeout`, `--post-process-export-timeout`, `--post-process-memory-limit` and
  `--post-process-output-limit` set the limits (see Limits).

To try a post-processor on a G-code file that is already sliced:

```bash
PrusaSlicer plugin post-process --plugin com.example.my-plugin.my_post_processor \
    --param height=5 --plugin-dir my-bundles -o out.gcode in.gcode
```

This is a degraded mode, for debugging. The line contexts are derived from the tags of the file, so only
some of their fields are known. The configuration is read from the configuration block of the file (the
defaults, with a warning, if the file has none) and the statistics from a new analysis. There are no
thumbnails, `ctx.render()` is not available, `ctx.plate.index` is `nil` and `ctx.plate.name` is the
name of the input file. A binary G-code is converted to ASCII first, and the output is ASCII G-code.
`on_export` does not run, and the checks of the output described in "Sections of the G-code" are not
made, except that the output must not be empty. `--post-process-export-timeout` is not an option of this
command.

### Examples

The shipped samples, in `resources/lua/com.prusa3d.slicer.postprocessors/`:

| File | What it shows |
|:--|:--|
| `pause_at_height.lua` | Finding a layer with `gcode:layers()`, `gcode.pause_block()`, `ctx.render()`, copying the ranges between the changes. |
| `change_at_z.lua` | A temperature and speed tower: changes by height, rewriting lines with `line:with{}`. |
| `search_replace.lua` | Lua patterns on every line, skipping the reserved tags. |
| `feature_fan_acceleration.lua` | The fan and the acceleration of one feature, with `line.ctx.role`, `line.state` and `ctx.config`. |
| `progress_lcd.lua` | `M117` messages from `ctx.stats`. |
| `label_objects.lua` | Klipper `EXCLUDE_OBJECT` or `M486` labels from `ctx.objects` and `ctx.header:append()`. |
| `brick_layers.lua` | Raising the inner perimeters by half a layer with `line.ctx.perimeter_depth`. |
| `arc_fitting.lua` | Replacing extrusions with arcs from `geom.arc_fit()`. |
| `vendor_thumbnail.lua` | A thumbnail block of a custom format with `info.thumbnails`, `image`, `base64` and `ctx.header:prepend()`. |
| `rename_counter.lua` | Numbering the exported files with `on_export`, `info:set_output_name()` and `ctx.store`. |
| `common/util.lua` | A module the samples share through `require("common.util")`. |

Adding a pause before the first extrusion of a layer, and copying the rest:

```lua
function process(gcode, ctx)
    local out = ctx.output
    local done = 1
    for range in gcode:layers() do
        if range.z > ctx.params.height then
            local first = range.last + 1
            for line in gcode:lines(range.first, range.last) do
                if line.ctx.kind == "extrude" then
                    first = line.index
                    break
                end
            end
            if first > done then
                out:keep_range(done, first - 1)
            end
            out:write(gcode.pause_block("Insert the magnets"))
            done = first
            break
        end
    end
    if done <= gcode:count() then
        out:keep_range(done, gcode:count())
    end
end
```

Changing a parameter of some lines, with their context:

```lua
for line in gcode:lines() do
    if line.cmd == "M104" and line.S and line.S > 0 then
        -- Without overrides, the line would get the context of the last kept line.
        out:write(line:with{S = line.S + 5}, {role = line.ctx.role or false, tool = line.ctx.tool or false})
    else
        out:keep(line)
    end
end
```

## Plugin API

Plugin API reference is located [here](https://prusa.io/ps-plugins/)

## Plugin distribution

At the moment plugins can be distributed as signed zip files. The plugin author needs to generate her public and private 
RSA keys to create the plugin distribution zip. There is `PrusaSlicer plugin keygen` utility (or you can use `openssl` 
CLI tools). Generating keys is one-time action, you don't need to do again for another plugin bundle. You will need to 
distribute your *public* key named as `<author>.pem`, where `<author>` is value of `author` field in `manifest.json` file.
The *public key* file distribution is again a one-time action.

Following command generates for you private key (the one to **keep secret**) in file `the.author.private.pem`, 
and public key (the one to *distribute*) in file `the.author.public.pem`:

```
<path to you installation>/PrusaSlicer plugin keygen -P the.author.private.pem -p the.author.public.pem
```

Finally, to create sign zip file to distribute the plugin to users, you can run following command (assuming the files 
are named same as in the example commands above):

```
<path to you installation>/PrusaSlicer plugin sign -P the.author.private.pem com.example.my-plugin
```

The output of this command is `com.example.my-plugin.zip` file to distribute.
