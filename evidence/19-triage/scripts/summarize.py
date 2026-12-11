#!/usr/bin/env python3
"""Run the E19 metrics over every sliced case and write a summary table.

Usage: python3 -B summarize.py <out dir with *.gcode> <models dir> <result.json> [<result.md>]
"""
import json
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

from gcode_metrics import analyse

HERE = Path(__file__).resolve().parent


def case_model(name):
    for line in (HERE / "cases.txt").read_text().splitlines():
        if line.startswith("#") or not line.strip():
            continue
        n, model, *_ = line.split("|")
        if n == name:
            return model
    return None


LAYERS = {
    "i174": "2.5", "i175": "2.0", "i176": "3.0", "i177": "0.2,2.0", "i179_necks_solid": "1.5",
    "i179_necks": "0.3,1.5", "i179_wedge": "2.0", "i179_trilattice": "1.5", "i180": "all", "i181": "2.0",
    "i183": "1.5", "i182": "1.5", "i178": "2.0", "i175_taperfin": "allz",
}


def layers_for(name):
    best = ""
    for k in LAYERS:
        if name.startswith(k) and len(k) > len(best):
            best = k
    return LAYERS[best]


def one(args):
    gcode, models = args
    stem = Path(gcode).stem
    gen = "arachne" if "_arachne" in stem else "classic"
    name = stem.split("_arachne")[0].split("_classic")[0]
    model = case_model(name)
    res = {"file": Path(gcode).name, "case": name, "gen": gen, "arcdef": stem.endswith("_arcdef")}
    try:
        res["metrics"] = analyse(gcode, str(Path(models) / f"{model}.json"), layers_for(name), 0.02)
    except Exception as e:  # keep going, report the failure
        res["error"] = repr(e)
    if name.startswith(("i178", "i182", "i183")) and not res["arcdef"]:
        cmd = [sys.executable, "-B", str(HERE / "path_fidelity.py"), gcode, str(Path(models) / f"{model}.json"),
               "--zmin", "0.5", "--zmax", "2.85"]
        if name.startswith("i178"):
            cmd += ["--wobble-side", "top", "--zmax", "3.85"]
        out = subprocess.run(cmd, capture_output=True, text=True)
        try:
            res["fidelity"] = json.loads(out.stdout.strip().splitlines()[-1])
        except Exception:
            res["fidelity_error"] = out.stderr[-500:]
    return res


def main():
    outdir, models, result = sys.argv[1:4]
    files = sorted(str(p) for p in Path(outdir).glob("*.gcode"))
    with ProcessPoolExecutor(8) as ex:
        rows = list(ex.map(one, [(f, models) for f in files]))
    Path(result).write_text(json.dumps(rows, indent=1))
    print(f"{len(rows)} files -> {result}")


if __name__ == "__main__":
    main()
