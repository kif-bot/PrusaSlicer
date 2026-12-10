# compare.py <a.json> <b.json>: whether two configuration files are the same, with the differences.
import json, sys
a, b = (json.load(open(p)) for p in sys.argv[1:3])
def diff(x, y, path=""):
    if isinstance(x, dict) and isinstance(y, dict):
        for k in sorted(set(x) | set(y)):
            if k not in x: print("only in second:", path + "/" + k)
            elif k not in y: print("only in first:", path + "/" + k)
            else: diff(x[k], y[k], path + "/" + k)
    elif x != y:
        print("differs:", path, json.dumps(x)[:100], "|", json.dumps(y)[:100])
diff(a, b)
same_bytes = open(sys.argv[1], "rb").read() == open(sys.argv[2], "rb").read()
print("byte-identical:", "yes" if same_bytes else "no")
