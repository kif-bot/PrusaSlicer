# #76 - review round 2 of epic #2 (E02): relative moves of custom G-code after a tool change

Review round 1 of the epic #2 PR (finding 2): the cooling buffer took the relative Z move of a filament start G-code
(`G91` / `G1 Z0.2` / `G90`) running after the tool change for an absolute position, so the Z it believed known
(Z 0.2) matched the generated `G1 Z.2` restoring the layer height, and it removed that move as redundant. The new tool
then extruded at Z 0.4 after a tool change that kept Z, or at any Z the tool change left.

Fixed by commit "CoolingBuffer: Track relative moves and commands moving the print head": the cooling buffer follows
`G90` / `G91`, a relative move keeps an unknown axis unknown, and `G92` with an axis, `G28` and the other commands
moving the print head (pause, filament change, load and unload, any other G command) make the position unknown.

## Environment
- before: branch `epic/2-toolchange-motion-safety` at 0e4eab25df (the reviewed PR head), Linux x86_64, Release build
- after: the same branch at 0fff59212a (the PR head after round 2), same build configuration
- The transcripts of both runs, the configuration matrix included, are `../../472/r2/before/tool-change-motion-tests.txt`
  and `../../472/r2/after/tool-change-motion-tests.txt`; see `../../472/r2/README.md` for how they were produced.

## Result
`filament-start-gcode.gcode.txt` (the reviewed configuration: no wipe tower, no lift, travel speeds 250 mm/s,
start filament G-code `G91` / `G1 Z0.2 F15000` / `G90`):
- before: after the custom `G1 Z0.2` (relative) the travel goes to the object and the tool extrudes without a Z move,
  at Z 0.4. The test reports 92 extrusions at an unknown Z.
- after: the generated `G1 Z.2` follows the travel and the tool extrudes at Z 0.2.

In the configuration matrix, all 60 configurations with extrusions at an unknown Z on 0e4eab25df have the custom
G-code with relative moves, and none is left on 0fff59212a.
