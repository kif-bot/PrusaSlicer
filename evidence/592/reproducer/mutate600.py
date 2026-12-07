import subprocess, os, re
PI = 'src/slic3r-shared/src/Slic3r/Biz/Preset/PresetInteractor.cpp'
AS = 'src/slic3r-shared/src/Slic3r/App/AppSettingsAdvanced.cpp'
M = [
 ('N1-no-favorite-config', 'The printer configuration of the favorite is not used.', PI,
  '        if (!favorite.hw_config_id.empty() && hw_config_id == favorite.hw_config_id) {\n            return 0;\n        }\n', ''),
 ('N2-no-last-used', 'The printer configuration used last is not used.', PI,
  'return !last_used.empty() && hw_config_id == last_used ? 1 : 2;', 'return 2;'),
 ('N3-last-used-not-tracked', 'A selected printer configuration is not kept as the one used last (only the selection read at start).', PI,
  '        m_last_used_printer_config_id = printer_hw_config_id;\n', ''),
 ('N4-no-selection-read-at-start', 'The selection read at start does not give the one used last.', PI,
  'return m_selection_at_start ? m_selection_at_start->printer_config.id : none;', 'return none;'),
 ('N5-project-only-config-kept', 'A printer configuration of a project only is kept as the one used last too.', PI,
  'if (m_workbench.preset_bundle().printer_configs.contains(printer_hw_config_id)) {', 'if (true) {'),
 ('N6-toggle-without-config', 'Making a favorite does not keep its printer configuration.', AS,
  '            printer_favorite_config_ids[id] = hw_config_id;\n', ''),
 ('N7-unfavorite-keeps-config', 'No longer a favorite: its printer configuration is kept.', AS,
  '        printer_favorite_presets.erase(id);\n        printer_favorite_config_ids.erase(id);\n', '        printer_favorite_presets.erase(id);\n'),
 ('N8-clear-keeps-configs', 'Clearing the favorites (the welcome wizard) keeps their printer configurations.', AS,
  '    printer_favorite_config_ids.clear();\n', ''),
 ('N9-configs-not-written', 'The printer configurations of the favorites are not written.', AS,
  '        {"printer_favorite_config_ids", app_settings_advanced.printer_favorite_config_ids},\n', ''),
 ('N10-configs-not-read', 'The printer configurations of the favorites are not read.', AS,
  '            "printer_favorite_config_ids",\n            app_settings_advanced.printer_favorite_config_ids', '            "printer_favorite_config_ids_not_read",\n            app_settings_advanced.printer_favorite_config_ids'),
]
orig = {p: open(p).read() for p in (PI, AS)}
for name, desc, p, a, b in M:
    assert orig[p].count(a) == 1, name
T = 'build-r2/src/slic3r-shared/slic3r-shared-tests'
ONLY = os.environ.get('MUT')
if ONLY:
    M = [m for m in M if m[0].startswith(ONLY)]
out = open(os.environ.get('MUT_OUT', 'mutations-600.txt'), 'w')
for name, desc, p, a, b in M:
    open(p, 'w').write(orig[p].replace(a, b))
    r = subprocess.run('cmake --build build-r2 -j8 > mut-build.log 2>&1', shell=True)
    open(p, 'w').write(orig[p]); os.utime(p)
    if r.returncode:
        out.write(f'== {name}: BUILD FAILED\n'); out.flush(); continue
    out.write(f'== {name}: {desc}\n')
    for spec in ('[PresetStatePersistence]', 'AppSettingsAdvanced:*', '[AppConfig]'):
        t = subprocess.run([T, spec], capture_output=True, text=True).stdout
        summ = [l for l in t.splitlines() if l.startswith('test cases') or l.startswith('All tests passed')]
        out.write(f'   {spec}: {summ[-1] if summ else "?"}\n')
        blocks = t.split('-' * 79)
        names = sorted(set(' '.join(blocks[j].split()) for j in range(1, len(blocks) - 1, 2) if 'FAILED' in blocks[j + 1]))
        for n in names:
            out.write(f'      FAIL: {n}\n')
    out.flush()
subprocess.run('cmake --build build-r2 -j8 > mut-build.log 2>&1', shell=True)
out.write('restored\n')
