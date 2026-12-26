#!/usr/bin/env bash
# Runs each script once in normal Lua and once in the plugin, with and without machine code, and compares the output.
#   ./build.sh linux && test/extra.sh
# The shoe swap test needs High Heel Framework 1.0.1 (not included): MOD_DIR=<folder with its two .lua files> test/extra.sh
cd "$(dirname "$0")/.."; T=$(mktemp -d); trap 'rm -r "$T"' EXIT; ulimit -c 0; bad=0; H=./out/host2_c; X=test/extra
check(){ if diff -q "$2" "$3" > /dev/null; then echo "PASS  $1 ($(wc -l < "$2") lines)"; else echo "FAIL  $1"; diff "$2" "$3" | head -5; bad=1; fi; }
for t in vectors:1 hooks:2 edge:100; do n=${t%:*}; f=${t#*:}; mkdir -p "$T/$n"; cp $X/$n.lua "$T/$n/"
  $H test/env2.lua 0 $f "$T/$n/$n.lua" 2>&1 | grep -v chars= > "$T/$n.plain"
  for j in 0 1; do BOOST=$PWD/out/accel.so FASTLUA_DIR=$T/$n FASTLUA_JIT=$j $H test/env2.lua 0 $f 2>&1 | grep -v chars= > "$T/$n.fast"; check "$n, machine code $j" "$T/$n.plain" "$T/$n.fast"; done; done
mkdir "$T/g"; cp $X/globals_fast.lua "$T/g/"; $H test/env2.lua 0 150 "$T/g/globals_fast.lua" $X/globals_normal.lua 2>&1 | grep -v chars= > "$T/g.plain"
for j in 0 1; do BOOST=$PWD/out/accel.so FASTLUA_DIR=$T/g FASTLUA_JIT=$j $H test/env2.lua 0 150 $X/globals_normal.lua 2>&1 | grep -v chars= > "$T/g.fast"; check "globals shared with a normal mod, machine code $j" "$T/g.plain" "$T/g.fast"; done
if [ -f "${MOD_DIR:-}/HighHeelFramework.lua" ]; then mkdir "$T/h"; cp "$MOD_DIR"/HH_FootwearLibrary.lua "$MOD_DIR"/HighHeelFramework.lua "$T/h/"; export TITLE=600 LOADT=200 WARM=1500
  r(){ grep -oE 'posed=.* mean|hash.*'; }; ./out/swap_host $X/swap_env.lua 20 60 "$T"/h/*.lua | r > "$T/s.plain"
  for j in 0 1; do BOOST=$PWD/out/accel.so FASTLUA_DIR=$T/h FASTLUA_JIT=$j ./out/swap_host $X/swap_env.lua 20 60 | r > "$T/s.fast"; check "shoe swap from the title screen, machine code $j: $(head -1 "$T/s.fast")" "$T/s.plain" "$T/s.fast"; done; fi
exit $bad
