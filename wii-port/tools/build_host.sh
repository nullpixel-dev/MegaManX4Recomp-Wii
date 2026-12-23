#!/bin/sh
# The machine and a translated game for this computer, with no window: sh tools/build_host.sh mmx4 OUT   (or mmx5)
set -e
G="$1"; O="$2"; [ -f "gen/$G/native_table.cpp" ] || { echo "No translated code: run  sh translate.sh $G \"your disc.bin\"  first"; exit 1; }
b=build-host/$G; mkdir -p $b
for f in gen/$G/*.cpp; do o=$b/$(basename $f .cpp).o; [ $o -nt $f ] && [ $o -nt runtime/mips.h ] || echo "$f $o"; done | xargs -r -P4 -L1 sh -c '${CXX:-g++} -std=gnu++20 -O1 -fno-strict-aliasing -w -Iruntime -c $0 -o $1'
for f in machine/psx*.cpp port/*.cpp; do echo "$f $b/$(basename $f .cpp).o"; done | xargs -P4 -L1 sh -c '${CXX:-g++} -std=gnu++20 -O2 -w -c $0 -o $1'
${CXX:-g++} $LINK $b/*.o -o "$O"
