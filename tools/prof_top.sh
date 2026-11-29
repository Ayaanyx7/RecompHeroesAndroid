#!/bin/bash
# Top functions of the last SH_PROFILE run (leaf samples, exe only):  tools/prof_top.sh [exe] [N]
# exe defaults to dist/SonicHeroes/SonicHeroes.exe; prof_samples.txt is read from that exe's folder.
cd "$(dirname "$0")/.."
EXE=${1:-dist/SonicHeroes/SonicHeroes.exe}
DIR=$(dirname "$EXE")
SYM="/c/Program Files/Microsoft Visual Studio/2022/Community/VC/Tools/Llvm/bin/llvm-symbolizer.exe"
awk '{print $1}' "$DIR/prof_samples.txt" > build/addrs.txt
"$SYM" --obj="$EXE" --no-inlines --functions=linkage < build/addrs.txt | awk 'NR%3==1' > build/fnames.txt
paste build/fnames.txt <(awk '{print $2}' "$DIR/prof_samples.txt") |
  awk -F'\t' '{s[$1]+=$2; t+=$2} END {for (k in s) print s[k], k; print t, "TOTAL"}' | sort -rn | head -${2:-25} | cut -c1-140
