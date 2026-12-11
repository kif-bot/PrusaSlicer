Wall time of the whole launcher run (load, slice, export) and peak RSS. Runs alternate base, head, base, head, ... on a shared build server, so the times vary with its load.

| Project | base time (s), 3 runs | head time (s), 3 runs | median base / head | base peak RSS (MiB) | head peak RSS (MiB) | median RSS base / head |
|---|---|---|---|---|---|---|
| i173-nofuzzy | 5.66, 9.49, 9.76 | 10.89, 9.58, 9.55 | 9.49 / 9.58 | 1759, 1766, 1764 | 1775, 1751, 1762 | 1764 / 1762 (-0.1 %) |
| i171 | 5.41, 7.60, 7.68 | 9.83, 7.56, 8.12 | 7.60 / 8.12 | 1359, 1371, 1367 | 1347, 1376, 1353 | 1367 / 1353 (-1.0 %) |
| i168 | 2.25, 4.22, 4.46 | 5.90, 4.25, 3.81 | 4.22 / 4.25 | 1249, 1256, 1261 | 1271, 1267, 1256 | 1256 / 1267 (+0.9 %) |
| i166 | 1.59, 3.23, 3.22 | 4.32, 3.21, 3.27 | 3.22 / 3.27 | 1156, 1160, 1159 | 1165, 1161, 1165 | 1159 / 1165 (+0.5 %) |
