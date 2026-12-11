#!/bin/bash
# Build, test and slice the corpus. Run in a checkout of the commit under test.
# usage: job.sh <tag>   (tag names the output directories, e.g. master or head)
P=${DEPS_PREFIX:?set to the dependencies prefix}
B=build; L=$PWD/$B/src/slic3r-app-launcher/slic3r-app-launcher; T=$B/tests/fff_print/fff_print_tests
cmake -S . -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=$P > cmake.log 2>&1 && cmake --build $B -j16 > build.log 2>&1 || exit 1
for i in 1 2 3; do echo "==> run $i"; $T "[SpeedModifier]" 2>&1 | tail -400; done > test-$1.txt
Xvfb :97 -screen 0 1280x1024x24 >/dev/null 2>&1 & X=$!
DISPLAY=:97 LIBGL_ALWAYS_SOFTWARE=1 ctest --test-dir $B -j16 --output-on-failure > ctest-$1.log 2>&1; kill $X
# corpus/m holds the evidence/18 projects (i166-i173) and the projects made by mk166.py
bash corpus.sh "$L" out-$1-1
bash corpus.sh "$L" out-$1-2 i171 i172 i173-nofuzzy
# label ids depend on the heap layout (LabelObjects::init keys a std::map by ModelObject pointer)
GLIBC_TUNABLES=glibc.malloc.tcache_count=0 bash corpus.sh "$L" out-$1-tc0 i173-nofuzzy
