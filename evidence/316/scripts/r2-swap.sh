#!/bin/bash
# usage: evidence-316/r2/swap.sh <master|r1|head>; copies that version of the changed files into the tree and touches them
for f in $(cd evidence-316/r2/$1 && find . -type f); do cp evidence-316/r2/$1/$f $f; touch $f; done
