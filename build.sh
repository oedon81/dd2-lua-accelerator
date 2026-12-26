#!/usr/bin/env bash
# Builds DD2LuaAccel.dll + Windows test hosts (default), or Linux accel.so + Linux test hosts (`./build.sh linux`).
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p out

LUA_CORE="lapi.c lcode.c lctype.c ldebug.c ldo.c ldump.c lfunc.c lgc.c llex.c lmem.c lobject.c lopcodes.c lparser.c lstate.c lstring.c ltable.c ltm.c lundump.c lvm.c lzio.c lauxlib.c"
LUA_LIB="lbaselib.c lcorolib.c ldblib.c liolib.c lmathlib.c loadlib.c loslib.c lstrlib.c ltablib.c lutf8lib.c linit.c"
L=$(for f in $LUA_CORE; do printf "third_party/lua-5.4.3/%s " "$f"; done)
LF=$(for f in $LUA_CORE $LUA_LIB; do printf "third_party/lua-5.4.3/%s " "$f"; done)

run() {
  # NATIVE=1 uses the compilers of this PC (gcc, g++ and x86_64-w64-mingw32-g++), otherwise a container image with them.
  if [ -n "${NATIVE:-}" ]; then bash -c "$1"; else podman run --rm --network=none -v "$PWD:/w:z" -w /w "${IMAGE:-localhost/d4r-builder:fc45}" bash -c "$1"; fi
}

if [[ "${1:-windows}" == "linux" ]]; then
  run "
    set -e
    mkdir -p out/o_l out/o_lh out/o_lhx
    if [ ! -f out/liblua_l.a ]; then
      for f in $L; do gcc -O2 -fPIC -Ithird_party/lua-5.4.3 -c \$f -o out/o_l/\$(basename \$f .c).o; done
      ar rcs out/liblua_l.a out/o_l/*.o
    fi
    g++ -O3 -std=c++20 -fPIC -shared -fno-exceptions -fno-rtti -Wall -Wextra -Wno-unused-function -Wno-unused-parameter -Wno-unused-variable -Wno-invalid-offsetof \
        -Ithird_party -Ithird_party/lua-5.4.3 -Isrc src/plugin.cpp out/liblua_l.a -o out/accel.so -lm -ldl

    if [ ! -f out/host_c ]; then
      for f in $LF; do gcc -O2 -Ithird_party/lua-5.4.3 -c \$f -o out/o_lh/\$(basename \$f .c).o; done
      ar rcs out/libluahost_c.a out/o_lh/*.o
      g++ -O2 -std=c++20 -Ithird_party -Ithird_party/lua-5.4.3 test/host.cpp out/libluahost_c.a -o out/host_c -ldl -lm -lpthread
    fi

    if [ ! -f out/host_cxx ]; then
      for f in $LF; do g++ -O2 -x c++ -Ithird_party/lua-5.4.3 -c \$f -o out/o_lhx/\$(basename \$f .c).o; done
      ar rcs out/libluahost_cxx.a out/o_lhx/*.o
      g++ -O2 -std=c++20 -DCXX_LUA -Ithird_party -Ithird_party/lua-5.4.3 test/host.cpp out/libluahost_cxx.a -o out/host_cxx -ldl -lm -lpthread
    fi

    if [ -f test/host2.cpp ] && [ ! -f out/host2_cxx ]; then
      g++ -O2 -std=c++20 -Ithird_party -Ithird_party/lua-5.4.3 test/host2.cpp out/libluahost_c.a -o out/host2_c -ldl -lm -lpthread
      g++ -O2 -std=c++20 -DCXX_LUA -Ithird_party -Ithird_party/lua-5.4.3 test/host2.cpp out/libluahost_cxx.a -o out/host2_cxx -ldl -lm -lpthread
    fi
  "
  run "g++ -O2 -std=c++20 -w -Ithird_party -Ithird_party/lua-5.4.3 test/extra/swap_host.cpp out/libluahost_c.a -o out/swap_host -ldl -lm -lpthread"
  echo "Built Linux: out/accel.so out/host_c out/host_cxx out/host2_c out/host2_cxx"
else
  run "
    set -e
    mkdir -p out/o_w out/o_wh out/o_whx
    if [ ! -f out/liblua_w.a ]; then
      for f in $L; do x86_64-w64-mingw32-gcc -O2 -Ithird_party/lua-5.4.3 -c \$f -o out/o_w/\$(basename \$f .c).o; done
      x86_64-w64-mingw32-ar rcs out/liblua_w.a out/o_w/*.o
    fi
    x86_64-w64-mingw32-g++ -O3 -std=c++20 -shared -static -static-libgcc -static-libstdc++ -s \
        -fno-exceptions -fno-rtti -Wall -Wextra -Wno-unused-function -Wno-unused-parameter -Wno-unused-variable -Wno-invalid-offsetof \
        -Ithird_party -Ithird_party/lua-5.4.3 -Isrc src/plugin.cpp out/liblua_w.a -o out/DD2LuaAccel.dll

    if [ ! -f out/host_c.exe ]; then
      for f in $LF; do x86_64-w64-mingw32-gcc -O2 -Ithird_party/lua-5.4.3 -c \$f -o out/o_wh/\$(basename \$f .c).o; done
      x86_64-w64-mingw32-ar rcs out/libluahost_wc.a out/o_wh/*.o
      x86_64-w64-mingw32-g++ -O2 -std=c++20 -static -static-libgcc -static-libstdc++ -Wl,--stack,1048576 \
          -Ithird_party -Ithird_party/lua-5.4.3 test/host.cpp out/libluahost_wc.a -o out/host_c.exe
    fi

    if [ ! -f out/host_cxx.exe ]; then
      for f in $LF; do x86_64-w64-mingw32-g++ -O2 -x c++ -Ithird_party/lua-5.4.3 -c \$f -o out/o_whx/\$(basename \$f .c).o; done
      x86_64-w64-mingw32-ar rcs out/libluahost_wcxx.a out/o_whx/*.o
      x86_64-w64-mingw32-g++ -O2 -std=c++20 -DCXX_LUA -static -static-libgcc -static-libstdc++ -Wl,--stack,1048576 \
          -Ithird_party -Ithird_party/lua-5.4.3 test/host.cpp out/libluahost_wcxx.a -o out/host_cxx.exe
    fi

    if [ -f test/host2.cpp ] && [ ! -f out/host2_cxx.exe ]; then
      x86_64-w64-mingw32-g++ -O2 -std=c++20 -DCXX_LUA -static -static-libgcc -static-libstdc++ -Wl,--stack,1048576 \
          -Ithird_party -Ithird_party/lua-5.4.3 test/host2.cpp out/libluahost_wcxx.a -o out/host2_cxx.exe
    fi
  "
  ls -lh out/DD2LuaAccel.dll out/host_c.exe out/host_cxx.exe out/host2_cxx.exe
fi
