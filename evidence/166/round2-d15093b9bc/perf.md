Master d15093b9bc vs head db5cacc95d: wall time of the whole launcher run (load, slice, export) and peak RSS. One job at a time on one shared server, alternating master, head, master, head, ...; each job slices the projects one after another.

| Project | master time (s), 3 runs | head time (s), 3 runs | median master / head | master peak RSS (MiB) | head peak RSS (MiB) | median RSS master / head |
|---|---|---|---|---|---|---|
| i173-nofuzzy | 5.32, 4.67, 11.00 | 5.21, 4.12, 10.49 | 5.32 / 5.21 (-2 %) | 1794, 1742, 1797 | 1753, 1740, 1768 | 1794 / 1753 (-2.3 %) |
| i171 | 5.83, 5.60, 7.82 | 5.91, 5.10, 5.54 | 5.83 / 5.54 (-5 %) | 1357, 1372, 1367 | 1371, 1379, 1362 | 1367 / 1371 (+0.3 %) |
| i168 | 2.74, 2.52, 4.45 | 2.55, 2.07, 2.13 | 2.74 / 2.13 (-22 %) | 1238, 1242, 1255 | 1237, 1243, 1239 | 1242 / 1239 (-0.2 %) |
| i166 | 1.92, 1.86, 3.24 | 1.85, 1.47, 1.41 | 1.92 / 1.47 (-23 %) | 1154, 1152, 1165 | 1164, 1152, 1160 | 1154 / 1160 (+0.5 %) |
