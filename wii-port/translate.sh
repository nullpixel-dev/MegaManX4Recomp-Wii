#!/bin/sh
# The game's code translated from your own disc into gen/ (never committed): sh translate.sh "Mega Man X4 (USA).bin"
set -e
D="$1"; case "$D" in /*) ;; *) D="$PWD/$D";; esac
cd "$(dirname "$0")"; mkdir -p gen
python3 tools/disc_exe.py "$D" exe.bin
python3 tools/recomp_mips.py exe.bin gen waits.txt
