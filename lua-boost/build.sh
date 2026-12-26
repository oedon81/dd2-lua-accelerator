#!/usr/bin/env bash
# Builds inside the existing d4r-builder container.  build.sh        Windows DLL and test host
#                                                     build.sh linux  native versions, for quick testing
set -euo pipefail; cd "$(dirname "$0")"; mkdir -p out
# NATIVE=1 uses the compilers of this PC, otherwise a container image (IMAGE=...) with gcc, g++ and x86_64-w64-mingw32-g++.
if [ "${1:-}" != in ]; then if [ -n "${NATIVE:-}" ]; then exec bash ./build.sh in "${1:-windows}"; fi
  exec podman run --rm --network=none -v "$(cd .. && pwd):/w:z" -w /w/lua-boost "${IMAGE:-localhost/d4r-builder:fc45}" bash ./build.sh in "${1:-windows}"; fi
TP=../third_party; I="-I$TP -I$TP/lua-5.4.3 -Isrc"; W="-Wall -Wextra -Wno-cast-function-type -Wno-missing-field-initializers -Wno-unused-parameter"
if [ "$2" = linux ]; then CC=gcc; CXX=g++; X=l; SO=boost.so; PIC="-fPIC -fvisibility=hidden"; else CC=x86_64-w64-mingw32-gcc; CXX=x86_64-w64-mingw32-g++; X=w; SO=DD2LuaBoost.dll; PIC=""; fi
O=$(mktemp -d); trap 'rm -r "$O"' EXIT; mkdir -p $O/p $O/c $O/x; cd $TP/lua-5.4.3
printf '%s\n' *.c | xargs -P 6 -I{} sh -c "$CC -O2 $PIC -c {} -o $O/p/{}.o && $CC -O2 -c {} -o $O/c/{}.o && $CXX -x c++ -O2 -w -c {} -o $O/x/{}.o"; cd ../../lua-boost
if [ $X = l ]; then LINK="-shared -Wl,-Bsymbolic -Wl,--exclude-libs,ALL"; HL="-ldl -lpthread"; E=""; else LINK="-shared -static -static-libgcc -static-libstdc++ -s"; HL="-static"; E=.exe; fi
$CXX -std=c++20 -O2 $W $PIC -fno-exceptions -fno-rtti $I src/boost.cpp $O/p/*.o $LINK -o out/$SO &
$CXX -std=c++20 -O2 -w $I test/host.cpp $O/c/*.o $HL -o out/host_c$E &
$CXX -std=c++20 -O2 -w -DCXX_LUA $I test/host.cpp $O/x/*.o $HL -o out/host_cxx$E &
wait %1 && wait %2 && wait %3; ls -la out
