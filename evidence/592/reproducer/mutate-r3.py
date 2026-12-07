# Mutation check of the changes for review round 2 of PR #599: each part reverted on its own,
# the tests rebuilt and [PresetStatePersistence] run. Run from the root of a checkout with a build in
# build-r3; mut-old/ has PresetInteractor.cpp and .hpp of the previous head 963609923b.
import subprocess, os
PI = 'src/slic3r-shared/src/Slic3r/Biz/Preset/PresetInteractor.cpp'
PH = 'src/slic3r-shared/include/Slic3r/Biz/Preset/PresetInteractor.hpp'
orig = {p: open(p).read() for p in (PI, PH)}
old = lambda p: open('mut-old/' + os.path.basename(p)).read()
M = [
 ('R0-previous-head', 'The previous head 963609923b: one id used last, kept only when a printer is selected.',
  [(PI, None, old(PI)), (PH, None, old(PH))]),
 ('R1-not-on-fill', 'Not kept as used when the printer presets are filled (another tab, config container or undo).',
  [(PI, '    // one (another project or config container selected, or undo).\n    remember_printer_config_use();\n',
    '    // one (another project or config container selected, or undo).\n')]),
 ('R2-not-on-select', 'Not kept as used when a printer is selected.',
  [(PI, '    remember_printer_config_use();\n\n    Domain::Preset::SelectedPreset& selected_preset', '\n    Domain::Preset::SelectedPreset& selected_preset')]),
 ('R3-uses-not-ordered', 'All printer configurations used in this session rank the same (then by name).',
  [(PI, 'return {1, m_last_printer_config_use - use->second};', 'return {1, 0};')]),
 ('R4-no-selection-at-start', 'The printer configuration of the selection read at the start does not count.',
  [(PI, 'return {2, 0};', 'return {3, 0};')]),
 ('R5-start-before-session', 'The printer configuration of the selection read at the start comes before those used in this session.',
  [(PI, '        if (const auto use', '        if (m_selection_at_start && hw_config_id == m_selection_at_start->printer_config.id) {\n            return {1, 0};\n        }\n        if (const auto use'),
   (PI, 'return {1, m_last_printer_config_use - use->second};', 'return {2, m_last_printer_config_use - use->second};')]),
 ('R6-project-only-kept', 'A printer configuration of a project only is kept as used too.',
  [(PI, 'if (m_workbench.preset_bundle().printer_configs.contains(hw_config_id)) {', 'if (true) {')]),
]
ONLY = os.environ.get('MUT')
if ONLY:
    M = [m for m in M if m[0].startswith(ONLY)]
T = 'build-r3/src/slic3r-shared/slic3r-shared-tests'
BUILD = 'cmake --build build-r3 -j16 --target slic3r-shared-tests > mut-build.log 2>&1'
out = open(os.environ.get('MUT_OUT', 'mutations-r3.txt'), 'w')
for name, desc, edits in M:
    cur = dict(orig)
    for p, a, b in edits:
        if a is None:
            cur[p] = b
        else:
            assert cur[p].count(a) == 1, (name, a)
            cur[p] = cur[p].replace(a, b)
    for p in orig:
        if cur[p] != orig[p]:
            open(p, 'w').write(cur[p])
    r = subprocess.run(BUILD, shell=True)
    for p in orig:
        if cur[p] != orig[p]:
            open(p, 'w').write(orig[p]); os.utime(p)
    if r.returncode:
        out.write(f'== {name}: BUILD FAILED\n'); out.flush(); continue
    out.write(f'== {name}: {desc}\n')
    t = subprocess.run([T, '[PresetStatePersistence]'], capture_output=True, text=True).stdout
    summ = [l for l in t.splitlines() if l.startswith('test cases') or l.startswith('All tests passed')]
    out.write(f'   [PresetStatePersistence]: {summ[-1] if summ else "?"}\n')
    blocks = t.split('-' * 79)
    names = sorted(set(' '.join(blocks[j].split()) for j in range(1, len(blocks) - 1, 2) if 'FAILED' in blocks[j + 1]))
    for n in names:
        out.write(f'      FAIL: {n}\n')
    out.flush()
subprocess.run(BUILD, shell=True)
out.write('restored\n')
