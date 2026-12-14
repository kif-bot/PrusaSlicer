"""The first layer of each corpus case as a sequence of (tool, role) runs, before and after.

Usage: python3 layer0.py BEFORE_DIR AFTER_DIR OUT_FILE
"""
import os
import re
import sys

TOOL = re.compile(r'^\s*T(\d+)(\s+[XY]-?[\d.]+)*\s*$')


def runs(path):
    tool, role, layer, out = None, None, 0, []
    for raw in open(path, errors='replace'):
        if raw.startswith(';LAYER_CHANGE'):
            layer += 1
            if layer > 1:
                break
        if raw.startswith(';TYPE:'):
            role = raw[6:].strip()
        m = TOOL.match(raw.split(';', 1)[0])
        if m:
            tool = int(m.group(1))
        if layer == 1 and re.match(r'G[123]\b', raw) and re.search(r'\bE\.?\d', raw) and re.search(r'\b[XY]', raw):
            item = ('none' if tool is None else 'T%d' % tool, role)
            if not out or out[-1] != item:
                out.append(item)
    return out


def main(before_dir, after_dir, out_file):
    lines = ['# The first layer: the runs of extrusions as tool / role, in print order\n']
    for name in sorted(f[:-6] for f in os.listdir(after_dir) if f.endswith('.gcode')):
        before, after = runs(os.path.join(before_dir, name + '.gcode')), runs(os.path.join(after_dir, name + '.gcode'))
        lines.append('## %s%s' % (name, '' if before != after else ' (same)'))
        for label, seq in (('before', before), ('after', after)):
            lines.append('- %s: %s' % (label, ' > '.join('%s %s' % item for item in seq)))
        lines.append('')
    open(out_file, 'w').write('\n'.join(lines) + '\n')


if __name__ == '__main__':
    main(*sys.argv[1:4])
