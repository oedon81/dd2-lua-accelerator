#!/usr/bin/env bash
# Compares Lua behaviour with and without the plugin, on models of REFramework 1.15 (Nov 2026) and 1.17 (Dec 2026).
#   test/run.sh          Windows build under Proton's Wine, in a throwaway prefix
#   test/run.sh linux    native build
cd "$(dirname "$0")/../out"; T=$(mktemp -d); trap 'rm -r "$T"' EXIT; ulimit -c 0
if [ "${1:-}" = linux ]; then RUN=""; X=""; B=BOOST=./boost.so
else export WINEPREFIX="${BOOST_WINEPREFIX:-$T/wp}" WINEDEBUG=-all DISPLAY= WAYLAND_DISPLAY= WINEDLLOVERRIDES="mscoree,mshtml="; RUN="${WINE:-$HOME/.local/share/Steam/steamapps/common/Proton - Experimental/files/bin/wine}"; X=.exe; B=BOOST=DD2LuaBoost.dll; mkdir -p "$WINEPREFIX"; "$RUN" wineboot -i >/dev/null 2>&1; fi
job(){ local out=$1 host=$2 script=$3; shift 3; if [ -n "$RUN" ]; then env "$@" timeout 50 "$RUN" ./$host$X ../test/env.lua 0 0 ../test/$script.lua > "$T/$out" 2>/dev/null; else env "$@" timeout 50 ./$host ../test/env.lua 0 0 ../test/$script.lua > "$T/$out" 2>/dev/null; fi; echo $? > "$T/$out.rc"; }
for h in host_c host_cxx; do for v in OLDREF=1 NEWREF=1; do job $h$v.p $h behave $v & job $h$v.b $h behave $v $B & job $h$v.s $h stress $v $B & job $h$v.g $h stress $v $B LUAGC=1 & job $h$v.q $h behave $v FNINDEX=1 & job $h$v.f $h behave $v $B FNINDEX=1 & done; wait; done
bad=0
# Objects touched once must be let go as fast as without the plugin.
for v in OLDREF=1 NEWREF=1; do for g in A=1 LUAGC=1; do for b in A=1 $B; do ( if [ -n "$RUN" ]; then env $v $g $b timeout 40 "$RUN" ./host_c$X ../test/env.lua 40 200 ../test/lifetime.lua; else env $v $g $b timeout 40 ./host_c ../test/env.lua 40 200 ../test/lifetime.lua; fi 2>/dev/null | tr -d '\r' | grep held > "$T/life$v$g${b%%=*}" ) & done; done; wait
  for g in A=1 LUAGC=1; do o="$T/life$v${g}A"; n="$T/life$v${g}BOOST"; e(){ grep -oE " $2:[0-9]+" "$1" | cut -d: -f2; }; [ -n "$(e "$n" 600)" ] && [ "$(e "$n" 600)" -le "$(( $(e "$o" 600) + 5 ))" ] && [ "$(e "$n" 120)" -le "$(( $(e "$o" 120) + 5 ))" ] && r=PASS || { r=FAIL; bad=1; }; echo "$r  object lifetime ${v%=1} ${g%=1}: without the plugin $(grep -o "41:.*" "$o") | with it $(grep -o "41:.*" "$n")"; done; done
for h in host_c host_cxx; do for v in OLDREF=1 NEWREF=1; do f="$T/$h$v"; tr -d '\r' < $f.p | sort > $f.p1; tr -d '\r' < $f.b | sort > $f.b1
  tr -d '\r' < $f.q | sort > $f.q1; tr -d '\r' < $f.f | sort > $f.f1; cat $f.q1 >> $f.p1; cat $f.f1 >> $f.b1
  n=$(grep -c '^[0-9]' $f.p1); d=$(diff $f.p1 $f.b1 | grep '^[<>]' | grep -vc 'tostring without argument'); rc=$(cat $f.*.rc | tr '\n' ' '); s=$(cat $f.s $f.g | grep -c '^ok'); x=$(cat $f.s $f.g | grep -c '^FAIL')
  [ "$d" = 0 ] && [ "$x" = 0 ] && [ "$s" = 28 ] && [ "$rc" = "0 0 0 0 0 0 " ] && r=PASS || { r=FAIL; bad=1; }
  echo "$r  $h ${v%=1}: $n behaviour results, $d differences; stress $s ok, $x failed; exit codes $rc"; diff $f.p1 $f.b1 | grep '^[<>]' | grep -v 'tostring without argument' | head -${SHOW:-4}; done; done; exit $bad
