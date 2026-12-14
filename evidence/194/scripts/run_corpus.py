"""Slices the #194 corpus with one build of the slicer CLI.
usage: python3 run_corpus.py <slicer launcher> <model dir> <output dir>
Each case writes <case>.gcode (text G-code) and <case>.log. Profiles: the installed Prusa XL 2T profiles
(T1 = Prusament PETG, T2 = Prusament PLA), or the single-tool Prusa MK4 for the case `single`."""
import os
import subprocess
import sys

XL2T = ['--printer-profile', 'Prusa XL 2T 0.4, 0.4', '--print-profile', '0.20mm',
        '--tool-print-profile', '0.20mm SPEED @XL 0.4,0.20mm SPEED @XL 0.4',
        '--material-profile', 'Prusament PETG@XL 0.4,Prusament PLA @XL 0.4']
MK4 = ['--printer-profile', 'Prusa MK4 0.4', '--print-profile', '0.20mm SPEED @MK4 0.4',
       '--material-profile', 'Prusament PLA @MK4 0.4']
SUP = ['--support-material', 'everywhere', '--support-material-interface-layers', '5',
       '--support-material-interface-spacing', '0.2']
BRIM = ['--brim-width', '5', '--brim-type', 'outer_only']


def model(n):
    return ['--perimeter-extruder', str(n), '--infill-extruder', str(n), '--solid-infill-extruder', str(n)]


def support(n):
    return ['--support-material-extruder', str(n), '--support-material-interface-extruder', str(n)]


# name: (profiles, flags, what the case checks)
CASES = {
    # The triage cases of #194.
    'd194': (XL2T, SUP + support(1) + model(2) + BRIM + ['--skirts', '0', '--no-wipe-tower'],
             'model T2, support T1: the brim moves from the support tool to the model tool'),
    'd194r': (XL2T, SUP + support(2) + model(1) + BRIM + ['--skirts', '0', '--no-wipe-tower'],
              'model T1, support T2: the model tool is already the lowest, unchanged'),
    'd194z': (XL2T, SUP + support(0) + model(2) + BRIM + ['--skirts', '0', '--no-wipe-tower'],
              'model T2, support with the current tool: one tool on the first layer, unchanged'),
    # Interactions.
    'd194s': (XL2T, SUP + support(1) + model(2) + BRIM + ['--skirts', '3', '--skirt-height', '1', '--no-wipe-tower'],
              'd194 with a 3-loop first-layer skirt: the priming split of the skirt follows the new order'),
    'd194m': (XL2T, ['--perimeter-extruder', '2', '--infill-extruder', '1', '--solid-infill-extruder', '1']
              + BRIM + ['--skirts', '1', '--skirt-height', '3', '--no-wipe-tower'],
              'no support, perimeters T2, infill T1, 3 skirt layers: the split of the upper skirt layers follows the order chain'),
    'd194w': (XL2T, SUP + support(1) + model(2) + BRIM
              + ['--support-material-contact-distance', '0', '--support-material-synchronize-layers',
                 '--skirts', '0', '--wipe-tower'],
              'd194 with a wipe tower (support with contact distance 0 and synchronized layers, as the wipe tower requires)'),
    'd194seq': (XL2T, SUP + support(1) + model(2) + BRIM + ['--skirts', '0', '--no-wipe-tower', '--complete-objects'],
                'd194 printed sequentially: unchanged (the rule applies to non-sequential prints only)'),
    'd194n': (XL2T, SUP + support(1) + model(2) + ['--brim-width', '0', '--skirts', '0', '--no-wipe-tower'],
              'd194 without a brim: unchanged'),
    'single': (MK4, SUP + BRIM + ['--skirts', '1'],
               'single-tool printer with support, brim and skirt: unchanged'),
}


def main(launcher, model_dir, out_dir):
    os.makedirs(out_dir, exist_ok=True)
    env = dict(os.environ, HOME=os.path.join(os.path.abspath(out_dir), 'home'))
    os.makedirs(env['HOME'], exist_ok=True)
    failed = 0
    for name, (profiles, flags, _) in CASES.items():
        gcode = os.path.join(out_dir, name + '.gcode')
        cmd = [launcher, os.path.join(model_dir, 'ell.stl')] + profiles + flags + [
            '--no-binary-gcode', '--gcode-label-objects', 'octoprint', '-g', '--output', gcode]
        with open(os.path.join(out_dir, name + '.log'), 'w') as log:
            rc = subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT, env=env, timeout=900).returncode
        text_ok = os.path.exists(gcode) and open(gcode, 'rb').read(4) != b'GCDE'
        print('%-8s rc=%d text=%s' % (name, rc, text_ok), flush=True)
        failed += rc != 0 or not text_ok
    return failed


if __name__ == '__main__':
    sys.exit(main(*sys.argv[1:4]))
