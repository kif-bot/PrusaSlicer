#!/bin/bash
# Runs the 2.9.6 Flathub build; add --filesystem=<this dir> so it can read the models.
exec flatpak run --command=prusa-slicer com.prusa3d.PrusaSlicer "$@"
