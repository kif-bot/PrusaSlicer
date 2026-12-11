#!/bin/bash
# usage: e315/ctest.sh <tag>; full ctest under a private Xvfb display
T=${1:-head}
export LIBGL_ALWAYS_SOFTWARE=1
D=:$((300 + RANDOM % 600))
Xvfb $D -screen 0 1280x1024x24 -nolisten tcp > e315/xvfb-$T.log 2>&1 &
XPID=$!
echo "xvfb pid=$XPID display=$D"
sleep 2
export DISPLAY=$D
ctest --test-dir build -j4 --output-on-failure > e315/ctest-$T.log 2>&1
RC=$?
kill $XPID
tail -n 40 e315/ctest-$T.log
echo "ctest rc=$RC"
echo "==> ctest.sh done."
