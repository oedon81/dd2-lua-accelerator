#!/usr/bin/env bash
# End-to-end test suite for DD2 Lua Accelerator (Linux native + optional Windows x64 under Wine).
set -euo pipefail
cd "$(dirname "$0")/.."

MOD_DIR="${MOD_DIR:-../mod_unmodified}"
TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

mkdir -p "$TMP_DIR/behave" "$TMP_DIR/life" "$TMP_DIR/heel"
cp test/behave.lua "$TMP_DIR/behave/"
cp test/lifetime.lua "$TMP_DIR/life/"
if [ -f "$MOD_DIR/HH_FootwearLibrary.lua" ] && [ -f "$MOD_DIR/HighHeelFramework.lua" ]; then
  cp "$MOD_DIR/HH_FootwearLibrary.lua" "$MOD_DIR/HighHeelFramework.lua" "$TMP_DIR/heel/"
fi

echo "=== Linux: behave.lua (host_c & host_cxx, NEWREF=0 & 1, interp & JIT) ==="
for host in host_c host_cxx; do
  for nr in 0 1; do
    NRENV=""
    [ "$nr" = "1" ] && NRENV="NEWREF=1"
    env $NRENV "./out/$host" test/env.lua 0 0 "$TMP_DIR/behave/behave.lua" | sort > "$TMP_DIR/plain_${host}_${nr}.txt"
    env $NRENV BOOST="$PWD/out/accel.so" FASTLUA_DIR="$TMP_DIR/behave" "./out/$host" test/env.lua 0 0 | sort > "$TMP_DIR/interp_${host}_${nr}.txt"
    env $NRENV BOOST="$PWD/out/accel.so" FASTLUA_DIR="$TMP_DIR/behave" FASTLUA_JIT=1 "./out/$host" test/env.lua 0 0 | sort > "$TMP_DIR/jit_${host}_${nr}.txt"
    diff -u "$TMP_DIR/plain_${host}_${nr}.txt" "$TMP_DIR/interp_${host}_${nr}.txt"
    diff -u "$TMP_DIR/plain_${host}_${nr}.txt" "$TMP_DIR/jit_${host}_${nr}.txt"
    echo "  PASS $host NEWREF=$nr (interp & JIT exact 0-diff)"
  done
done

echo "=== Linux: lifetime.lua (host_cxx) ==="
echo -n "  plain:  "; LUAGC=1 ./out/host_cxx test/env.lua 10 600 test/lifetime.lua
echo -n "  interp: "; LUAGC=1 BOOST="$PWD/out/accel.so" FASTLUA_DIR="$TMP_DIR/life" ./out/host_cxx test/env.lua 10 600
echo -n "  jit:    "; LUAGC=1 BOOST="$PWD/out/accel.so" FASTLUA_DIR="$TMP_DIR/life" FASTLUA_JIT=1 ./out/host_cxx test/env.lua 10 600

if [ -f "$TMP_DIR/heel/HighHeelFramework.lua" ]; then
  echo "=== Linux: HighHeelFramework 24 chars 60 frames (host_cxx) ==="
  PLAIN_LINE=$(./out/host_cxx test/env.lua 20 60 "$MOD_DIR/HH_FootwearLibrary.lua" "$MOD_DIR/HighHeelFramework.lua")
  INTERP_LINE=$(BOOST="$PWD/out/accel.so" FASTLUA_DIR="$TMP_DIR/heel" ./out/host_cxx test/env.lua 20 60)
  JIT_LINE=$(BOOST="$PWD/out/accel.so" FASTLUA_DIR="$TMP_DIR/heel" FASTLUA_JIT=1 ./out/host_cxx test/env.lua 20 60)
  echo "  plain:  $PLAIN_LINE"
  echo "  interp: $INTERP_LINE"
  echo "  jit:    $JIT_LINE"
  H_P=$(echo "$PLAIN_LINE" | sed -n 's/.*hash \([0-9a-f]*\).*/\1/p')
  H_I=$(echo "$INTERP_LINE" | sed -n 's/.*hash \([0-9a-f]*\).*/\1/p')
  H_J=$(echo "$JIT_LINE" | sed -n 's/.*hash \([0-9a-f]*\).*/\1/p')
  [ "$H_P" = "$H_I" ] && [ "$H_P" = "$H_J" ] || { echo "HASH MISMATCH!"; exit 1; }
  echo "  PASS exact world_hash ($H_P)"

  echo "=== Linux: RESET=20 + BREAK=... resilience (host_cxx) ==="
  RESET=20 STATUS=1 BOOST="$PWD/out/accel.so" FASTLUA_DIR="$TMP_DIR/heel" ./out/host_cxx test/env.lua 4 10 | tail -n 3
  for br in tomo typeof string find vector cache json error; do
    BREAK=$br BOOST="$PWD/out/accel.so" FASTLUA_DIR="$TMP_DIR/heel" ./out/host_cxx test/env.lua 4 10 > /dev/null
  done
  echo "  PASS RESET=20 and all 8 BREAK modes"
fi

if [ -n "${WINE:-}" ] && [ -f out/DD2LuaAccel.dll ]; then
  echo "=== Win64 (1 MB stack under Wine): behave.lua ==="
  for host in host_c.exe host_cxx.exe; do
    "$WINE" "./out/$host" test/env.lua 0 0 "$TMP_DIR/behave/behave.lua" | tr -d '\r' | sort > "$TMP_DIR/w_plain_${host}.txt"
    BOOST="$PWD/out/DD2LuaAccel.dll" FASTLUA_DIR="$TMP_DIR/behave" "$WINE" "./out/$host" test/env.lua 0 0 | tr -d '\r' | sort > "$TMP_DIR/w_interp_${host}.txt"
    BOOST="$PWD/out/DD2LuaAccel.dll" FASTLUA_DIR="$TMP_DIR/behave" FASTLUA_JIT=1 "$WINE" "./out/$host" test/env.lua 0 0 | tr -d '\r' | sort > "$TMP_DIR/w_jit_${host}.txt"
    diff -u "$TMP_DIR/w_plain_${host}.txt" "$TMP_DIR/w_interp_${host}.txt"
    diff -u "$TMP_DIR/w_plain_${host}.txt" "$TMP_DIR/w_jit_${host}.txt"
    echo "  PASS Win64 $host (interp & JIT exact 0-diff)"
  done

  if [ -f "$TMP_DIR/heel/HighHeelFramework.lua" ]; then
    echo "=== Win64 (1 MB stack under Wine): HighHeelFramework 24 chars 60 frames ==="
    WP=$("$WINE" ./out/host_cxx.exe test/env.lua 20 60 "$MOD_DIR/HH_FootwearLibrary.lua" "$MOD_DIR/HighHeelFramework.lua" | tr -d '\r')
    WI=$(BOOST="$PWD/out/DD2LuaAccel.dll" FASTLUA_DIR="$TMP_DIR/heel" "$WINE" ./out/host_cxx.exe test/env.lua 20 60 | tr -d '\r')
    WJ=$(BOOST="$PWD/out/DD2LuaAccel.dll" FASTLUA_DIR="$TMP_DIR/heel" FASTLUA_JIT=1 "$WINE" ./out/host_cxx.exe test/env.lua 20 60 | tr -d '\r')
    echo "  plain:  $WP"
    echo "  interp: $WI"
    echo "  jit:    $WJ"
    HW_P=$(echo "$WP" | sed -n 's/.*hash \([0-9a-f]*\).*/\1/p')
    HW_I=$(echo "$WI" | sed -n 's/.*hash \([0-9a-f]*\).*/\1/p')
    HW_J=$(echo "$WJ" | sed -n 's/.*hash \([0-9a-f]*\).*/\1/p')
    [ "$HW_P" = "$HW_I" ] && [ "$HW_P" = "$HW_J" ] || { echo "WIN64 HASH MISMATCH!"; exit 1; }
    echo "  PASS Win64 exact world_hash ($HW_P)"
  fi
fi

if [ -x out/host2_cxx ] && [ -f test/env2.lua ]; then
  echo "=== Linux: host2_cxx + env2.lua (vectors, ops, globals, isolated require) ==="
  mkdir -p "$TMP_DIR/r4/autorun_fast/sub" "$TMP_DIR/r4/autorun"
  echo 'return { src = "fast_mod", f = function(x) return x + 10 end }' > "$TMP_DIR/r4/autorun_fast/fmod.lua"
  echo 'return { src = "fast_sub_init", v = 42 }' > "$TMP_DIR/r4/autorun_fast/sub/init.lua"
  echo 'return { src = "normal_mod", f = function(x) return x * 3 end }' > "$TMP_DIR/r4/autorun/nmod.lua"
  cat > "$TMP_DIR/r4/autorun_fast/check.lua" << 'EOF'
local v = Vector3f.new(1, 2, 3)
local w = v
w.x = 5
v:normalize()
local v4 = Vector4f.new(1, 2, 3, 4)
local v4b = v4
v4b.w = 9
local q = Quaternion.new(1, 2, 3, 4)
local ok_q, err_q = pcall(function() q.w = 5 end)
local p = sdk.to_ptr(1)
local kt = { [p] = "hit" }
local fm = require("fmod")
local si = require("sub")
local nm = require("nmod")
FAST_SHARED = 77
local found_shared = nil
for k, val in pairs(_G) do if k == "FAST_SHARED" then found_shared = val end end
setmetatable(_G, {
  __index = function(_, k) return k == "AUTO_KEY" and "auto_ok" or nil end,
  __newindex = function(t, k, val) rawset(t, k, val == 7 and "seven" or val) end
})
local auto1 = AUTO_KEY
SEVEN_KEY = 7
local seven1 = SEVEN_KEY
setmetatable(_G, nil)
local ok_len, err_len = pcall(function() return #Vector3f.new(1,2,3) end)
local ok_lt, err_lt = pcall(function() return Vector3f.new(1,2,3) < Vector3f.new(2,3,4) end)
print("vec", math.floor(v.x * 1000), math.floor(w.x * 1000), (Vector3f.new(1,2,3) + Vector3f.new(4,5,6)).y, math.floor((Vector3f.new(3,4,0)):length() * 100))
print("v4q", v4.w, (v4 + Vector4f.new(0,0,0,1)).w, ok_q, type(err_q))
print("ptr", p == sdk.to_ptr(2), kt[sdk.to_ptr(1)], getmetatable(_G) == nil)
print("req", fm.src, fm.f(5), si.src, si.v, nm.src, nm.f(5), require("string") == string)
print("r5g", found_shared, auto1, seven1, AUTO_KEY, ok_len, err_len:find("userdata", 1, true) == nil, ok_lt, err_lt:find("userdata", 1, true) == nil)
EOF
  cat > "$TMP_DIR/r4/normal.lua" << 'EOF'
re.on_frame(function()
  if not DONE then
    DONE = true
    print("normal_sees", FAST_SHARED, getmetatable(_G) == nil)
  end
end)
EOF
  R4_OUT=$(BOOST="$PWD/out/accel.so" FASTLUA_DIR="$TMP_DIR/r4/autorun_fast" ./out/host2_cxx test/env2.lua 0 2 "$TMP_DIR/r4/normal.lua")
  R4_JIT=$(BOOST="$PWD/out/accel.so" FASTLUA_DIR="$TMP_DIR/r4/autorun_fast" FASTLUA_JIT=1 ./out/host2_cxx test/env2.lua 0 2 "$TMP_DIR/r4/normal.lua")
  diff -u <(echo "$R4_OUT" | grep -v '^boost ref=') <(echo "$R4_JIT" | grep -v '^boost ref=')
  echo "$R4_OUT" | grep -q "v4q	9.0	10.0	false	string"
  echo "$R4_OUT" | grep -q "ptr	true	hit	true"
  echo "$R4_OUT" | grep -q "req	fast_mod	15	fast_sub_init	42	normal_mod	15	true"
  echo "$R4_OUT" | grep -q "r5g	77	auto_ok	seven	nil	false	true	false	true"
  echo "$R4_OUT" | grep -q "normal_sees	77	true"
  echo "  PASS Linux host2_cxx Round 4+5 check (interp & JIT)"

  if [ -n "${WINE:-}" ] && [ -f out/DD2LuaAccel.dll ] && [ -f out/host2_cxx.exe ]; then
    R4_W=$(BOOST="$PWD/out/DD2LuaAccel.dll" FASTLUA_DIR="$TMP_DIR/r4/autorun_fast" "$WINE" ./out/host2_cxx.exe test/env2.lua 0 2 "$TMP_DIR/r4/normal.lua" | tr -d '\r')
    R4_WJ=$(BOOST="$PWD/out/DD2LuaAccel.dll" FASTLUA_DIR="$TMP_DIR/r4/autorun_fast" FASTLUA_JIT=1 "$WINE" ./out/host2_cxx.exe test/env2.lua 0 2 "$TMP_DIR/r4/normal.lua" | tr -d '\r')
    diff -u <(echo "$R4_OUT" | grep -v '^boost ref=') <(echo "$R4_W" | grep -v '^boost ref=')
    diff -u <(echo "$R4_OUT" | grep -v '^boost ref=') <(echo "$R4_WJ" | grep -v '^boost ref=')
    echo "  PASS Win64 host2_cxx.exe Round 4 check (interp & JIT)"
  fi
fi

echo "ALL PLUGIN TESTS PASSED"
