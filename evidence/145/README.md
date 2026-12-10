# #145: Bridges 0.4 mm thick with thick bridges off

Triage on master `01f85b6718`, project `i145-cubocalibrao` sliced with the XL profile and `--no-thick-bridges` or `--thick-bridges` (`bridge-cross-sections.txt`, mean extruded cross-section per layer):
- the bridge at z 0.8, over air, follows the option: 0.08 mm2 off, 0.13 mm2 (a 0.4 mm round) on;
- the bridges at z 18.8 and 19.2, over sparse infill under the top, are 0.13 mm2 either way.

`Fill.cpp` (`group_fills`) asks for a thick bridging flow for every bridge that is not external: `layerm.bridging_flow(extrusion_role, surface.is_bridge() && ! surface.is_external())`. The tooltip of `thick_bridges` does not say that internal bridges are always thick.
