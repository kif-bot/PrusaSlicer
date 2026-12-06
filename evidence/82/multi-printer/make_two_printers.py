"""Turns a two-bed 3MF project of one printer into a project of two printers, one bed each.

Usage: make_two_printers.py <two-bed.3mf> <output.3mf> [<one-printer.3mf>]

The first printer keeps the first bed, the second printer gets the second bed. The second printer
is a copy of the first one, or the printer (preset and configuration) of <one-printer.3mf>.
"""
import copy
import json
import sys
import zipfile

PROJECT = "Metadata/PrusaSlicer3_project.json"


def read(path):
    with zipfile.ZipFile(path) as archive:
        return {name: archive.read(name) for name in archive.namelist()}


entries = read(sys.argv[1])
project = json.loads(entries[PROJECT])
first = project["config_containers"][0]
assert len(first["beds"]) == 2, "expected a project with two beds"
second = copy.deepcopy(first)
first["beds"] = first["beds"][:1]
second["beds"] = second["beds"][1:]
if len(sys.argv) > 3:
    other = json.loads(read(sys.argv[3])[PROJECT])["config_containers"][0]
    for key in other:
        if key != "beds":
            second[key] = other[key]
project["config_containers"] = [first, second]
entries[PROJECT] = json.dumps(project).encode()

with zipfile.ZipFile(sys.argv[2], "w", zipfile.ZIP_DEFLATED) as archive:
    for name, data in entries.items():
        archive.writestr(name, data)
