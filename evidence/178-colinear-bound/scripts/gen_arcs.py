#!/usr/bin/env python3
"""#178 residual: 150 x 8 mm bars whose top side is an arc of radius R (0.3 mm facets), for R in argv[2:].
Usage: python3 -B gen_arcs.py <out dir> R [R ...]"""
import sys
from pathlib import Path

import numpy as np
from shapely.geometry import Polygon

sys.path.insert(0, str(Path(__file__).resolve().parent))
from gen_models import save  # noqa: E402

out = Path(sys.argv[1])
out.mkdir(parents=True, exist_ok=True)
L = 150.0
for R in map(float, sys.argv[2:]):
    sag = R - np.sqrt(R * R - L * L / 4)
    xs = np.linspace(-L / 2, L / 2, 501)
    ys = 8.0 + (np.sqrt(R * R - xs * xs) - (R - sag))
    save(out, "arcbar_R%g" % R, Polygon([(-L / 2, 0.0), (L / 2, 0.0), *zip(xs[::-1], ys[::-1])]), 4.0,
         "#178 150 mm bar, top side arc R=%g mm, sagitta %.4f mm, 0.3 mm facets" % (R, sag))
