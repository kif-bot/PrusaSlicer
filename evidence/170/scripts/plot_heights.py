"""Plot layer height versus z from G-code files. usage: plot_heights.py out.png label=file.gcode..."""
import sys
import matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
plt.figure(figsize=(9, 4))
for arg in sys.argv[2:]:
    label, fn = arg.split('=', 1); zs = [float(l[3:]) for l in open(fn) if l.startswith(';Z:')]
    plt.step(zs, [z - p for p, z in zip([0.] + zs, zs)], where='post', label=label)
plt.axvspan(5, 10, color='0.9', label='height range 5-10 mm, 0.3 mm'); plt.xlim(0, 16)
plt.xlabel('print z (mm)'); plt.ylabel('layer height (mm)'); plt.legend(fontsize=8); plt.tight_layout(); plt.savefig(sys.argv[1], dpi=110)
