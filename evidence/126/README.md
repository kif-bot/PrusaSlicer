# #126: "Avoid crossing perimeters" seems to ignore the travel retraction and lift settings

## Result
Works as configured. The reporter's project has *Only retract when crossing perimeters* on
(`only_retract_when_crossing_perimeters = 1`) and 20 % infill. With *Avoid crossing perimeters* on,
travels stay inside the infilled region, so that option skips their retraction. A travel without a
retraction is not lifted either. Same code as 2.9.7 (`GCodeGenerator::needs_retraction()`, `travel_to()`).

## Reproduction
Master `fb466bc867`, CLI. The reporter's project does not open in the CLI (custom printer, filed as #658),
so its mesh was converted to STL (`tostl.py`) and sliced on the XL profile with the reporter's
retraction values: 2 mm, retract before travel 0, lift 1 mm, 20 % infill, no wipe (`slice.sh`, the
`acp126*` runs). The build also had the #127 change, which only acts after a wipe; wipe is off here.

`retractions.txt`:

| avoid crossing perimeters | only retract when crossing perimeters | retractions by the slicer |
|---|---|---|
| on | on | 36 |
| on | **off** | 61 |
| off | on | 56 |
