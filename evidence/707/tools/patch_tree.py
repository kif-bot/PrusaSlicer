# Adds the #707 dump hook and the seqreplay tool to a source tree (2.9.7 or 3.0). Idempotent.
# Usage: patch_tree.py <tree root> <297|30> <dir with seqdump.hpp and seqreplay.cpp>
import pathlib, shutil, sys
root, ver, tools = pathlib.Path(sys.argv[1]), sys.argv[2], pathlib.Path(sys.argv[3])
sa = root / "src/libseqarrange"
CMAKE_BLOCK = "\nadd_executable(seqreplay src/seqreplay.cpp)\ntarget_include_directories(seqreplay PRIVATE include src)\ntarget_link_libraries(seqreplay PRIVATE libseqarrange z3::libz3)\n"
if len(sys.argv) > 4 and sys.argv[4] == "--unpatch":
    # Restores the tracked files exactly (the added files may stay, they are untracked).
    cm = sa / "CMakeLists.txt"; cm.write_text(cm.read_text().replace(CMAKE_BLOCK, ""))
    f = root / ("src/libslic3r/ArrangeHelper.cpp" if ver == "297" else "src/libslic3r/src/libslic3r/SequentialPrint.cpp")
    t = f.read_text()
    t = t.replace('#include "libseqarrange/seqdump.hpp"\n', "", 1)
    t = t.replace("\tseqdump::dump_if_requested(printer_geometry, objects, plate);\n", "", 1)
    t = t.replace("    seqdump::dump_if_requested(printer_geometry, objects, plate);\n", "", 1)
    f.write_text(t)
    print("unpatched", f)
    sys.exit(0)
shutil.copy(tools / "seqdump.hpp", sa / "include/libseqarrange/seqdump.hpp")
shutil.copy(tools / "seqreplay.cpp", sa / "src/seqreplay.cpp")
cm = sa / "CMakeLists.txt"; s = cm.read_text()
if "seqreplay" not in s:
    s += CMAKE_BLOCK
    cm.write_text(s)
if ver == "297":
    f = root / "src/libslic3r/ArrangeHelper.cpp"
    call = "\tstd::optional<std::pair<int,int>> conflict = Sequential::check_ScheduledObjectsForSequentialConflict(solver_config, printer_geometry, objects, std::vector<Sequential::ScheduledPlate>(1, plate));"
    hook = "\tseqdump::dump_if_requested(printer_geometry, objects, plate);\n"
    inc_after = '#include "ArrangeHelper.hpp"\n'
else:
    f = root / "src/libslic3r/src/libslic3r/SequentialPrint.cpp"
    call = "    const Sequential::SolverConfiguration solver_configuration(printer_geometry);\n    const std::optional<std::pair<int, int>> conflict ="
    hook = "    seqdump::dump_if_requested(printer_geometry, objects, plate);\n"
    inc_after = '#include "SequentialPrint.hpp"\n'
s = f.read_text()
if "seqdump" not in s:
    assert call in s and inc_after in s, f
    s = s.replace(inc_after, inc_after + '#include "libseqarrange/seqdump.hpp"\n', 1).replace(call, hook + call, 1)
    f.write_text(s)
print("patched", f)
