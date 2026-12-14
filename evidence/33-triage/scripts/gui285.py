#!/usr/bin/env python3
"""Headless GUI driver for the #285 attempt (standard library only).

Starts Xvfb + openbox + the desktop app with the in-app test server and a throwaway HOME,
optionally opens a model, then executes the steps of a JSON file and stores a screenshot and
the UI tree after every step tagged "shot". Steps:
  {"mouse": {...test-server /mouse body...}}   {"key": {...}}   {"text": "..."}
  {"click_text": "Label"}  -- click the centre of the first UI tree node whose text matches
  {"drag": [x0, y0, x1, y1, n]}  -- left drag in n moves
  {"answers": [...]}  -- POST /dialogs answers      {"sleep": seconds}   {"shot": "name"}
Usage: gui285.py <launcher> <steps.json> <outdir> [model file]
"""
import base64, json, os, subprocess, sys, time, urllib.request

PORT = 18085
AUTH = "Basic " + base64.b64encode(b"test:pw").decode()


def call(path, body=None, raw=False, timeout=60):
    req = urllib.request.Request(f"http://127.0.0.1:{PORT}{path}", headers={"Authorization": AUTH})
    if body is not None:
        req.data = json.dumps(body).encode()
        req.add_header("Content-Type", "application/json")
    with urllib.request.urlopen(req, timeout=timeout) as r:
        data = r.read()
    return data if raw else json.loads(data or b"null")


def find_text(node, text, nth=0):
    """Return the nth visible tree node whose props.text equals text (stripped)."""
    hits = []

    def walk(n):
        if isinstance(n, dict):
            p = n.get("props") or {}
            if isinstance(p.get("text"), str) and p["text"].strip() == text and n.get("visible", True):
                hits.append(n)
            for v in n.values():
                if isinstance(v, (list, dict)):
                    walk(v)
        elif isinstance(n, list):
            for v in n:
                walk(v)
    walk(node)
    return hits[nth] if len(hits) > nth else None


def centre(node):
    x, y, w, h = node["rect"]
    return x + w / 2, y + h / 2


def click(x, y, double=False):
    call("/mouse", {"action": "move", "x": x, "y": y})
    if double:
        return call("/mouse", {"action": "double_click", "x": x, "y": y})
    call("/mouse", {"action": "down", "x": x, "y": y})
    return call("/mouse", {"action": "up", "x": x, "y": y})


def main():
    launcher, steps_file, out = sys.argv[1], sys.argv[2], sys.argv[3]
    model = sys.argv[4] if len(sys.argv) > 4 else None
    os.makedirs(out, exist_ok=True)
    env = dict(os.environ, HOME=os.path.abspath(out + "/home"), DISPLAY=":97", LIBGL_ALWAYS_SOFTWARE="1")
    os.makedirs(env["HOME"], exist_ok=True)
    procs = [subprocess.Popen(["Xvfb", ":97", "-screen", "0", "1600x1000x24", "-nolisten", "tcp"], env=env)]
    time.sleep(1)
    procs.append(subprocess.Popen(["openbox"], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
    time.sleep(1)
    cmd = ["dbus-run-session", "--", launcher, "--test", f"{PORT}:pw"] + ([model] if model else [])
    app = subprocess.Popen(cmd, env=env, stdout=open(out + "/app.log", "wb"), stderr=subprocess.STDOUT)
    procs.append(app)
    log = open(out + "/steps.log", "w")
    try:
        for _ in range(120):
            try:
                st = call("/status")
                if st.get("ready"):
                    break
            except Exception:
                pass
            time.sleep(1)
        log.write("status " + json.dumps(st) + "\n")
        steps = json.load(open(steps_file))
        for i, s in enumerate(steps):
            try:
                if "mouse" in s:
                    r = call("/mouse", s["mouse"])
                elif "key" in s:
                    r = call("/key", s["key"])
                elif "text" in s:
                    r = call("/text", {"text": s["text"]})
                elif "answers" in s:
                    r = call("/dialogs", {"answers": s["answers"]})
                elif "sleep" in s:
                    time.sleep(s["sleep"]); r = "slept"
                elif "click_text" in s:
                    node = find_text(call("/tree"), s["click_text"], s.get("nth", 0))
                    if node is None:
                        raise KeyError("text not found: " + s["click_text"])
                    x, y = centre(node)
                    r = click(x + s.get("dx", 0), y + s.get("dy", 0), s.get("double", False))
                elif "click_any" in s:
                    # {"click_any": [texts], "times": n}: click the first present text, n times
                    done = []
                    for _ in range(s.get("times", 1)):
                        tree = call("/tree")
                        node = next((n for n in (find_text(tree, t) for t in s["click_any"]) if n), None)
                        if node is None:
                            break
                        done.append(node["props"]["text"])
                        click(*centre(node))
                        time.sleep(2)
                    r = done
                elif "click" in s:
                    r = click(*s["click"])
                elif "set_field" in s:
                    # {"set_field": [label text, nth label, dx to the field], "value": "45"}
                    label, nth, dx = s["set_field"]
                    node = find_text(call("/tree"), label, nth)
                    if node is None:
                        raise KeyError("label not found: " + label)
                    x, y = centre(node)
                    click(x + dx, y, True)
                    call("/key", {"action": "down", "key": "a", "mods": ["ctrl"]})
                    call("/key", {"action": "up", "key": "a", "mods": ["ctrl"]})
                    call("/text", {"text": s["value"]})
                    call("/key", {"action": "down", "key": "Enter"})
                    r = call("/key", {"action": "up", "key": "Enter"})
                elif "drag" in s:
                    x0, y0, x1, y1, n = s["drag"]
                    call("/mouse", {"action": "move", "x": x0, "y": y0})
                    call("/mouse", {"action": "down", "x": x0, "y": y0})
                    for k in range(1, n + 1):
                        call("/mouse", {"action": "move", "x": x0 + (x1 - x0) * k / n, "y": y0 + (y1 - y0) * k / n})
                    r = call("/mouse", {"action": "up", "x": x1, "y": y1})
                elif "shot" in s:
                    open(f"{out}/{i:02d}_{s['shot']}.png", "wb").write(call("/screenshot", raw=True))
                    json.dump(call("/tree"), open(f"{out}/{i:02d}_{s['shot']}_tree.json", "w"))
                    json.dump(call("/dialogs"), open(f"{out}/{i:02d}_{s['shot']}_dialogs.json", "w"))
                    r = "shot"
                log.write(f"{i} {json.dumps(s)} -> {str(r)[:300]}\n")
            except Exception as e:  # keep going, record the failure
                log.write(f"{i} {json.dumps(s)} FAILED {e!r}\n")
            log.flush()
    finally:
        for p in reversed(procs):
            p.terminate()
        time.sleep(2)
        for p in procs:
            if p.poll() is None:
                p.kill()


if __name__ == "__main__":
    main()
