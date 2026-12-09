# #234: Grid support on the build plate only puts a pad into the hole of the object

Same root cause and fix as #232: see `../232` (test, corpus, repeated runs).

## Project of #234 as saved (support on the build plate only; first layer, z 0.2)
| master `d77966b7fb` | fix `8110a22336` |
|---|---|
| ![master](before/i234-first-layer.png) | ![fix](after/i234-first-layer.png) |

First-layer support 1665.0 -> 1536.8 mm, the pad in the square hole is gone. Layers 1 and 2 are
identical G-code. Layers 27–28 differ between runs of master too (`../232/repeat-runs.txt`).
