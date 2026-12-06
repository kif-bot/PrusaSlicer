"""Prints what an application log says about the model files of the reproducer: the files a
message of another instance names, and the lines about a file which can't be opened. File names
are printed with their bytes, so that part-<FF>.stl and part-<U+FFFD>.stl can be told apart, and
without their directories."""
import json, re, sys

found = False
with open(sys.argv[1], "rb") as f:
    for line in f:
        if b"Message from another instance" in line:
            text = line.split(b"Message from another instance", 1)[1].strip()
            try:
                message = json.loads(text.decode("utf-8"))
            except Exception:
                print("  message which is not valid JSON")
                found = True
                continue
            if message.get("type") != "CLI":
                continue  # backup ids and other messages between instances
            data = message["data"]
            for entry in data.split(";"):
                name = entry.strip('"').rsplit("/", 1)[-1].encode("utf-8", "surrogateescape")
                print(f"  received from the other instance: {name!r}")
                found = True
        elif b"Fontlist" not in line and re.search(
            rb"not exist|not opening|hand over|opens the inputs|did not receive|terminate|what\(\)", line, re.I
        ):
            msg = re.sub(rb"^\[[^]]*\] \[[^]]*\] \[[^]]*\] ", b"", line.strip())
            msg = re.sub(rb"/[^\s'\"]*/", b"<dir>/", msg)
            print(f"  {msg!r}")
            found = True
if not found:
    print("  (nothing about the files)")
