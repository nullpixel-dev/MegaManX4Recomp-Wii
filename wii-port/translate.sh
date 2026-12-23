#!/bin/sh
# A game's code translated from your own disc into gen/mmx4 or gen/mmx5 (never committed):
#   sh translate.sh mmx4 "Mega Man X4 (USA).bin"
set -e
G="$1"; D="$2"
case "$G" in
  mmx4) P=SLUS_005.61; M="" ;;
  mmx5) P=SLUS_013.34; M=ROCK_X5.BIN ;;
  *) echo 'Say which game and where its disc is: sh translate.sh mmx4 "disc.bin"   (or mmx5)'; exit 1 ;;
esac
case "$D" in /*) ;; *) D="$PWD/$D" ;; esac
[ -f "$D" ] || { echo "There is no file $D"; exit 1; }
cd "$(dirname "$0")"; W="work/$G"; mkdir -p "$W" "gen/$G"
cp "games/$G/code.json" "$W/code.json"
python3 tools/disc_exe.py "$D" "$W/exe.bin" "$P"
if [ -n "$M" ]; then python3 tools/disc_exe.py "$D" "$W/rock.bin" "$M"; fi
python3 tools/recomp_mips.py "$W/code.json" "gen/$G"
