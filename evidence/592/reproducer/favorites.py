"""Prints the favorite printers of the settings file and the XL configurations of printer_configs.json."""
import json, sys, os
home = sys.argv[1]
for root, _, files in os.walk(home):
    for f in files:
        p = os.path.join(root, f)
        if f == 'PrusaSlicer.json':
            a = json.load(open(p)).get('app_settings_advanced', {})
            print('printer_favorite_presets:', a.get('printer_favorite_presets'))
            print('printer_favorite_config_ids:', a.get('printer_favorite_config_ids'))
        if f == 'printer_configs.json':
            for c in json.load(open(p))['printer_configs']:
                if (c.get('template_id') or '').startswith('xl-'):
                    print('config', c['config_id'], c['config_short_name'])
