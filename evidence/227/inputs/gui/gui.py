#!/usr/bin/env python3
"""Drives the desktop app through its in-app test server (run inside the build env)."""
import base64, json, os, subprocess, sys, time, urllib.request

PORT = 18227
AUTH = 'Basic ' + base64.b64encode(b'test:pw').decode()

def req(method, path, body=None, raw=False, timeout=60):
    data = json.dumps(body).encode() if body is not None else None
    r = urllib.request.Request(f'http://127.0.0.1:{PORT}{path}', data=data, method=method,
                               headers={'Authorization': AUTH, 'Content-Type': 'application/json'})
    with urllib.request.urlopen(r, timeout=timeout) as resp:
        payload = resp.read()
    return payload if raw else json.loads(payload or b'null')

def wait_ready(limit=180):
    for _ in range(limit):
        try:
            st = req('GET', '/status')
            if st.get('ready'):
                return st
        except Exception:
            pass
        time.sleep(1)
    raise RuntimeError('app not ready')

def shot(path):
    with open(path, 'wb') as f:
        f.write(req('GET', '/screenshot', raw=True))

def tree():
    return req('GET', '/tree')

def walk(node, depth=0):
    yield node, depth
    for c in node.get('children', []) or []:
        yield from walk(c, depth + 1)

def click(x, y, frames=3):
    req('POST', '/mouse', {'action': 'move', 'x': x, 'y': y})
    req('POST', '/mouse', {'action': 'down', 'x': x, 'y': y})
    req('POST', '/mouse', {'action': 'up', 'x': x, 'y': y, 'frames': frames})

class App:
    def __init__(self, build, home, out):
        self.build, self.home, self.out = build, home, out
        os.makedirs(out, exist_ok=True)
    def start(self, log):
        env = dict(os.environ, HOME=self.home, DISPLAY=':127', LIBGL_ALWAYS_SOFTWARE='1')
        self.log = open(os.path.join(self.out, log), 'w')
        self.proc = subprocess.Popen(['dbus-run-session', '--',
            f'{self.build}/src/slic3r-app-launcher/slic3r-app-launcher', '--test', f'{PORT}:pw'],
            env=env, stdout=self.log, stderr=subprocess.STDOUT)
        return wait_ready()
    def stop(self, wait=60):
        # Closing the main window like a user does.
        # Alt+F4: the window manager asks the window to close (WM_DELETE_WINDOW).
        subprocess.run(['xdotool', 'search', '--sync', '--onlyvisible', '--class', 'slic3r',
                        'windowactivate', '--sync', 'key', 'alt+F4'],
                       env=dict(os.environ, DISPLAY=':127'), timeout=30)
        try:
            self.proc.wait(wait)
        except subprocess.TimeoutExpired:
            self.proc.terminate(); self.proc.wait(30)
        self.log.close()
        return self.proc.returncode

def x_start():
    xv = subprocess.Popen(['Xvfb', ':127', '-screen', '0', '1600x1000x24', '-nolisten', 'tcp'])
    time.sleep(1)
    ob = subprocess.Popen(['openbox'], env=dict(os.environ, DISPLAY=':127'))
    time.sleep(1)
    return xv, ob
