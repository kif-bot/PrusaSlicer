"""Writes two different cubes whose names differ only in one byte: part-<FF>.stl (20 mm), the
requested one, and part-<U+FFFD>.stl (30 mm), the name a JSON encoder puts in place of the first."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gen_models import box, write_stl

write_stl(b"part-\xff.stl", box(20.0))
write_stl("part-�.stl".encode("utf-8"), box(30.0))
