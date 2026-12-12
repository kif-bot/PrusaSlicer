#!/usr/bin/env python3
"""Runs steps (JSON list) against the desktop app through its in-app test server.

Usage: drive.py <build dir> <output dir> <home dir> <steps.json> [<log name>]
Steps: {"click": "<id>"} | {"click_text": "<text>", "exact": bool, "index": n, "min_y": y}
       {"shot": "<name>"} | {"answer": "<button>"} | {"dialogs": true}
       {"tree": "<name>"} | {"sleep": s} | {"key": "<key>", "mods": [...]} | {"quit": true}
       {"set_settings": {...}}  (edits the settings file before the start, needs no app)
"""
import json, os, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gui import *

build, out, home, steps_file = sys.argv[1:5]
log_name = sys.argv[5] if len(sys.argv) > 5 else 'app.log'
home = os.path.abspath(home)
os.makedirs(home, exist_ok=True)
os.makedirs(out, exist_ok=True)
steps = json.load(open(steps_file))

def nodes():
    t = tree()
    def walk(n):
        if n is None:
            return
        yield n
        for c in n.get('children') or []:
            yield from walk(c)
    for r in t['roots']:
        yield from walk(r)

def find(pred):
    return [n for n in nodes() if n.get('visible') and n.get('rendered', True) and pred(n)]

def center(n):
    x, y, w, h = n['rect']
    return x + w / 2, y + h / 2

def texts(n):
    p = n.get('props') or {}
    return [str(p[k]) for k in ('text', 'label', 'current_label') if k in p]

for s in steps:
    if 'set_settings' in s:
        for root, _, files in os.walk(home):
            if 'PrusaSlicer.json' in files and 'shared_runtime' in root:
                path = os.path.join(root, 'PrusaSlicer.json')
                data = json.load(open(path))
                data.update(s['set_settings'])
                json.dump(data, open(path, 'w'), indent=4)
                print('settings updated', s['set_settings'])
        continue
    break

xv, ob = x_start()
app = App(build, home, out)
print('started', app.start(log_name))
time.sleep(2)
try:
    for s in steps:
        print('step', s, flush=True)
        if 'set_settings' in s:
            continue
        if 'sleep' in s:
            time.sleep(s['sleep'])
        elif 'shot' in s:
            time.sleep(0.5)
            shot(os.path.join(out, s['shot'] + '.png'))
        elif 'tree' in s:
            json.dump(tree(), open(os.path.join(out, s['tree'] + '.json'), 'w'), indent=1)
        elif 'click' in s:
            found = find(lambda n: n['id'] == s['click'])
            if not found:
                raise RuntimeError('not found: ' + s['click'])
            click(*center(found[0]))
            time.sleep(s.get('wait', 1))
        elif 'click_xy' in s:
            click(*s['click_xy'])
            time.sleep(s.get('wait', 1))
        elif 'combo_row' in s:
            # The row of an item in the open popup of a combo box: rows of 27 px below the combo.
            combo = find(lambda n: n['id'] == s['combo_row'])[0]
            items = combo['props']['items']
            x, y, w, h = combo['rect']
            row_y = y + h + 14 + 27 * items.index(s['item'])
            print('  ->', combo['id'], items, row_y)
            req('POST', '/mouse', {'action': 'move', 'x': x + w / 2, 'y': row_y})
            time.sleep(0.7)
            req('POST', '/mouse', {'action': 'down', 'x': x + w / 2, 'y': row_y})
            time.sleep(0.3)
            req('POST', '/mouse', {'action': 'up', 'x': x + w / 2, 'y': row_y, 'frames': 3})
            time.sleep(s.get('wait', 1))
        elif 'hover_click' in s:
            x, y = s['hover_click']
            req('POST', '/mouse', {'action': 'move', 'x': x, 'y': y})
            time.sleep(0.7)
            req('POST', '/mouse', {'action': 'down', 'x': x, 'y': y})
            time.sleep(0.3)
            req('POST', '/mouse', {'action': 'up', 'x': x, 'y': y, 'frames': 3})
            time.sleep(s.get('wait', 1))
        elif 'click_id_prefix' in s:
            found = find(lambda n: n['id'].startswith(s['click_id_prefix'] + '_'))
            if not found:
                raise RuntimeError('id not found: ' + s['click_id_prefix'])
            n = found[s.get('index', 0)]
            print('  ->', n['id'], n['rect'])
            click(*center(n))
            time.sleep(s.get('wait', 1))
        elif 'click_hint' in s:
            found = find(lambda n: (n.get('props') or {}).get('hint') == s['click_hint'])
            if not found:
                raise RuntimeError('hint not found: ' + s['click_hint'])
            click(*center(found[0]))
            time.sleep(s.get('wait', 1))
        elif 'click_text' in s:
            want = s['click_text']
            exact = s.get('exact', True)
            min_y = s.get('min_y', -1)
            found = find(lambda n: n['rect'][1] > min_y
                         and any((t == want) if exact else (want in t) for t in texts(n)))
            if not found:
                raise RuntimeError('text not found: ' + want)
            n = found[s.get('index', 0)]
            print('  ->', n['id'], texts(n), n['rect'])
            click(*center(n))
            time.sleep(s.get('wait', 1))
        elif 'key' in s:
            req('POST', '/key', {'action': 'down', 'key': s['key'], 'mods': s.get('mods', [])})
            req('POST', '/key', {'action': 'up', 'key': s['key'], 'mods': s.get('mods', [])})
            time.sleep(s.get('wait', 1))
        elif 'open_combo' in s:
            # The n-th visible combo box which offers this item, or the one with this id.
            combos = find(lambda n: s['open_combo'] in (n.get('props') or {}).get('items', [])
                          or n['id'] == s['open_combo'])
            combo = combos[s.get('index', 0)]
            print('  ->', combo['id'], combo['props'].get('current_label'), combo['rect'])
            click(*center(combo))
            time.sleep(s.get('wait', 1))
        elif 'combo' in s:
            # A combo box by its id, or the n-th one with these items; then the item in its popup.
            if 'items_contain' in s:
                combos = find(lambda n: s['items_contain'] in (n.get('props') or {}).get('items', []))
                combo = combos[s.get('index', 0)]
            else:
                combo = find(lambda n: n['id'] == s['combo'])[0]
            before = {n['id'] for n in nodes()}
            click(*center(combo))
            time.sleep(1)
            popup = [n for n in find(lambda n: s['item'] in texts(n)) if n['id'] not in before]
            if not popup:
                raise RuntimeError('popup item not found: ' + s['item'])
            print('  ->', combo['id'], popup[-1]['id'], popup[-1]['rect'])
            click(*center(popup[-1]))
            time.sleep(s.get('wait', 1))
        elif 'type' in s:
            req('POST', '/text', {'text': s['type']})
            time.sleep(s.get('wait', 1))
        elif 'file_answer' in s:
            # The answer to the next file dialog: this file.
            req('POST', '/dialogs/answers', {'answers': [
                {'kind': 'file', 'paths': [os.path.abspath(s['file_answer'])]}]})
        elif 'answer' in s:
            # The answer to the next message dialog, e.g. Discard for "There are unsaved changes".
            req('POST', '/dialogs/answers', {'answers': [{'kind': 'message', 'button': s['answer']}]})
        elif 'dialogs' in s:
            # Prints the dialogs shown so far, then forgets them and any answer not used.
            print('  dialogs', req('GET', '/dialogs'))
            req('DELETE', '/dialogs')
        elif 'close' in s:
            # Closes the main window like a user does, without waiting for the exit.
            # Alt+F4: the window manager asks the window to close (WM_DELETE_WINDOW).
            subprocess.run(['xdotool', 'search', '--sync', '--onlyvisible', '--class', 'slic3r',
                            'windowactivate', '--sync', 'key', 'alt+F4'],
                           env=dict(os.environ, DISPLAY=':127'), timeout=30)
            time.sleep(s.get('wait', 3))
        elif 'exit' in s:
            # Menu > Exit (Ctrl+Q), as a user quits the application.
            def gone(timeout):
                try:
                    app.proc.wait(timeout)
                    return True
                except subprocess.TimeoutExpired:
                    return False
            xenv = dict(os.environ, DISPLAY=':127')
            # The new project is unsaved: "Close application" asks, and the answer is Discard.
            req('POST', '/dialogs/answers', {'answers': [
                {'kind': 'message', 'name': 'close_application', 'button': 'Discard'}]})
            attempts = [
                ('test server ctrl+Q', lambda: (
                    req('POST', '/key', {'action': 'down', 'key': 'Q', 'mods': ['ctrl']}),
                    req('POST', '/key', {'action': 'up', 'key': 'Q', 'mods': ['ctrl']}))),
                ('X ctrl+q', lambda: subprocess.run(
                    ['xdotool', 'search', '--onlyvisible', '--class', 'slic3r', 'windowactivate',
                     '--sync', 'key', '--clearmodifiers', 'ctrl+q'], env=xenv, timeout=30)),
                ('menu, X Up Return', lambda: (
                    click(*center(find(lambda n: 'Menu' in texts(n))[0])), time.sleep(2),
                    subprocess.run(['xdotool', 'key', 'Up', 'Return'], env=xenv, timeout=30))),
            ]
            for name, attempt in attempts:
                try:
                    attempt()
                except Exception as e:
                    print('  attempt failed', name, e)
                if gone(s.get('wait', 15)):
                    print('  exited by', name)
                    break
            else:
                raise RuntimeError('the application did not exit')
            app.log.close()
            print('exit code', app.proc.returncode)
            app = None
            break
        elif 'wait_exit' in s:
            try:
                app.proc.wait(s['wait_exit'])
            except subprocess.TimeoutExpired:
                raise RuntimeError('the application did not exit')
            app.log.close()
            print('exit code', app.proc.returncode)
            app = None
            break
        elif 'quit' in s:
            print('exit code', app.stop())
            app = None
            break
finally:
    if app is not None:
        try:
            shot(os.path.join(out, 'failure.png'))
            json.dump(tree(), open(os.path.join(out, 'failure.json'), 'w'), indent=1)
        except Exception as e:
            print('no failure shot', e)
        app.proc.terminate(); app.proc.wait(30)
    xv.terminate(); ob.terminate()
