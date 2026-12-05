import yaml, sys, os
root = sys.argv[1]
def key(s): return [int(x) for x in s.split(".")]
for ver in sorted(os.listdir(root), key=key):
    f = os.path.join(root, ver, "vendor.yaml")
    if not os.path.exists(f):
        continue
    docs = [d for d in yaml.safe_load_all(open(f)) if isinstance(d, dict)]
    ids = {}
    for d in docs:
        ids.setdefault(d.get("kind"), set()).add(str(d.get("id")))
    problems = []
    for d in docs:
        if d.get("kind") != "printer_config":
            continue
        if str(d.get("printer")) not in ids.get("printer", set()):
            problems.append(f"{d['id']}: printer {d.get('printer')}")
        for t in d.get("tools", []) or []:
            tid = str(t.get("tool") if isinstance(t, dict) else t)
            if tid not in ids.get("tool", set()):
                problems.append(f"{d['id']}: tool {tid}")
        for fd in d.get("feeders", []) or []:
            fid = str(fd.get("feeder", fd.get("id")) if isinstance(fd, dict) else fd)
            if fid not in ids.get("feeder", set()):
                problems.append(f"{d['id']}: feeder {fid}")
        if "sheet" in d and str(d["sheet"]) not in ids.get("sheet", set()):
            problems.append(f"{d['id']}: sheet {d['sheet']}")
        tc = d.get("tool_count")
        tools = d.get("tools", []) or []
        if tc is not None and len(tools) not in (1, tc):
            problems.append(f"{d['id']}: {len(tools)} tools for tool_count {tc}")
    print(ver, "OK" if not problems else problems)
