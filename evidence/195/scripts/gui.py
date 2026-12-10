#!/usr/bin/env python3
"""Drives the desktop application through its test server (headless)."""
import base64, json, os, subprocess, sys, time, urllib.request

AUTH = base64.b64encode(b"test:pw").decode()
BASE = "http://127.0.0.1:18080"

def api(method, path, body=None, raw=False):
    data = json.dumps(body).encode() if body is not None else None
    req = urllib.request.Request(BASE + path, data=data, method=method,
                                 headers={"Authorization": "Basic " + AUTH, "Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=60) as r:
        content = r.read()
    return content if raw else (json.loads(content) if content else None)

def tree():
    return api("GET", "/tree")

def walk(node, out):
    out.append(node)
    for c in node.get("children", []):
        walk(c, out)

def nodes():
    out = []
    for r in tree()["roots"]:
        walk(r, out)
    return out

def texts():
    return [n["props"]["text"] for n in nodes() if n.get("props", {}).get("text")]

def find_text(text, exact=True):
    for n in nodes():
        t = n.get("props", {}).get("text")
        if t and (t == text if exact else text in t) and n.get("rect") and n["rect"][2] > 0:
            return n
    return None

def center(n):
    r = n["rect"]
    return r[0] + r[2] / 2, r[1] + r[3] / 2

def click_at(x, y):
    api("POST", "/mouse", {"action": "move", "x": x, "y": y})
    time.sleep(0.2)
    api("POST", "/mouse", {"action": "down", "x": x, "y": y})
    api("POST", "/mouse", {"action": "up", "x": x, "y": y})
    time.sleep(0.5)

def click_at_mods(x, y, mods):
    # ImGui takes the modifier state from key events only, so a key without an ImGui key
    # carries it.
    api("POST", "/key", {"action": "down", "key": "\u00a7", "mods": mods})
    api("POST", "/mouse", {"action": "move", "x": x, "y": y, "mods": mods})
    time.sleep(0.2)
    api("POST", "/mouse", {"action": "down", "x": x, "y": y, "mods": mods})
    api("POST", "/mouse", {"action": "up", "x": x, "y": y, "mods": mods})
    time.sleep(0.5)
    api("POST", "/key", {"action": "up", "key": "\u00a7"})

def hover(x, y):
    api("POST", "/mouse", {"action": "move", "x": x, "y": y})
    time.sleep(0.8)

def click_text(text, exact=True, timeout=20):
    deadline = time.time() + timeout
    while time.time() < deadline:
        n = find_text(text, exact)
        if n:
            click_at(*center(n))
            return True
        time.sleep(0.5)
    return False

def wait_text(text, exact=True, timeout=60):
    deadline = time.time() + timeout
    while time.time() < deadline:
        if find_text(text, exact):
            return True
        time.sleep(0.5)
    return False

def screenshot(path):
    subprocess.run(["import", "-window", "root", path], check=False)

def dialogs(answers):
    return api("POST", "/dialogs/answers", {"answers": answers})

if __name__ == "__main__":
    cmd = sys.argv[1]
    if cmd == "tree":
        json.dump(tree(), open(sys.argv[2], "w"), indent=1)
    elif cmd == "texts":
        print("\n".join(texts()))
