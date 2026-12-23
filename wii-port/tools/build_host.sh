#!/bin/sh
# The machine and the translated game for this computer: tools/build_host.sh OUT (the generated code in gen/)
set -e
b=${B:-build-host}; mkdir -p $b
for f in ${G:-gen}/*.cpp; do o=$b/$(basename $f .cpp).o; [ $o -nt $f ] && [ $o -nt runtime/mips.h ] || echo "$f $o"; done | xargs -r -P2 -L1 sh -c '${CXX:-g++} -std=gnu++20 -O1 -fno-strict-aliasing -w -Iruntime -c $0 -o $1'
for f in machine/psx*.cpp port/headless_psx.cpp port/interp_mips.cpp; do echo "$f $b/$(basename $f .cpp).o"; done | xargs -P2 -L1 sh -c '${CXX:-g++} -std=gnu++20 -O2 -g -Wall -c $0 -o $1'
${CXX:-g++} $LINK $b/*.o -o $1
