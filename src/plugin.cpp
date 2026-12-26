// DD2 Lua Accelerator — Real REFramework C plugin DLL (DD2LuaAccel.dll / accel.so)
// Loads Lua scripts from reframework/autorun_fast/ (overrideable via FASTLUA_DIR) into the FastLua 5.4.3 VM
// with real REFramework C SDK bindings, defaulting to interpreter mode (NOJIT=1) with an ImGui/config toggle for JIT.

#include "fastlua_core.hpp"
#include <algorithm>
#include <mutex>

#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

namespace {

std::mutex g_vms_mu;
std::unordered_map<lua_State*, FastLua::VM*> g_vms;
std::string g_script_dir_default = "reframework/autorun_fast";

std::string get_script_dir() {
  const char* env = getenv("FASTLUA_DIR");
  if (env && env[0]) return std::string(env);
  return g_script_dir_default;
}

std::vector<std::string> list_lua_files(const std::string& dir) {
  std::vector<std::string> out;
#ifdef _WIN32
  std::string pat = dir;
  if (!pat.empty() && pat.back() != '\\' && pat.back() != '/') pat.push_back('\\');
  pat += "*.lua";
  WIN32_FIND_DATAA fd;
  HANDLE h = FindFirstFileA(pat.c_str(), &fd);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        std::string name = fd.cFileName;
        if (name.size() > 4 && name.substr(name.size() - 4) == ".lua") {
          std::string full = dir;
          if (!full.empty() && full.back() != '\\' && full.back() != '/') full.push_back('\\');
          full += name;
          out.push_back(full);
        }
      }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
  }
#else
  DIR* d = opendir(dir.c_str());
  if (d) {
    while (struct dirent* e = readdir(d)) {
      std::string name = e->d_name;
      if (name.size() > 4 && name.substr(name.size() - 4) == ".lua") {
        std::string full = dir;
        if (!full.empty() && full.back() != '/') full.push_back('/');
        full += name;
        struct stat st{};
        if (stat(full.c_str(), &st) == 0 && S_ISREG(st.st_mode)) out.push_back(full);
      }
    }
    closedir(d);
  }
#endif
  std::sort(out.begin(), out.end());
  return out;
}

static int l_panel_stats(LS* L) {
  FastLua::VM* vm = (FastLua::VM*)lua_touserdata(L, UPV(1));
  FL_NOGC(L, lua_createtable(L, 0, 8));
  if (!vm) {
    lua_pushboolean(L, 0); FL_NOGC(L, lua_setfield(L, -2, "active"));
    return 1;
  }
  std::string dir = get_script_dir();
  lua_pushboolean(L, vm->rf.active ? 1 : 0); FL_NOGC(L, lua_setfield(L, -2, "active"));
  lua_pushboolean(L, vm->use_jit ? 1 : 0); FL_NOGC(L, lua_setfield(L, -2, "jit"));
  FL_NOGC(L, lua_pushlstring(L, dir.data(), dir.size()); lua_setfield(L, -2, "dir"));
  lua_pushinteger(L, (I)vm->rf.loaded_scripts.size()); FL_NOGC(L, lua_setfield(L, -2, "scripts_loaded"));
  lua_pushinteger(L, (I)vm->rf.failed_scripts.size()); FL_NOGC(L, lua_setfield(L, -2, "scripts_failed"));
  lua_pushinteger(L, (I)vm->rf.n_fast_calls); FL_NOGC(L, lua_setfield(L, -2, "fast_calls"));
  lua_pushinteger(L, (I)vm->rf.n_fast_fields); FL_NOGC(L, lua_setfield(L, -2, "fast_fields"));
  lua_pushinteger(L, (I)vm->rf.n_host_fallbacks); FL_NOGC(L, lua_setfield(L, -2, "host_fallbacks"));
  return 1;
}

static int l_panel_set_jit(LS* L) {
  FastLua::VM* vm = (FastLua::VM*)lua_touserdata(L, UPV(1));
  if (vm && vm->inited) {
    bool on = lua_toboolean(L, 1) != 0;
    vm->set_jit_enabled(on);
    RFBridge::log_info("JIT %s", vm->use_jit ? "enabled" : "disabled (interpreter mode)");
  }
  return 0;
}

// Probe ABI compatibility: Lua 5.4, C error/pcall, and identical TString interning layout.
static bool probe_lua_abi(LS* L, RFBridge::HostState& rf) {
  if (lua_version(L) != LUA_VERSION_NUM) {
    RFBridge::log_warn("Lua version mismatch (expected %d)", (int)LUA_VERSION_NUM);
    return false;
  }
  int top0 = lua_gettop(L);
  FL_NOGC(L, lua_getglobal(L, "error"));
  if (!lua_iscfunction(L, -1)) { lua_settop(L, top0); RFBridge::log_warn("global 'error' is not a C function; staying inactive"); return false; }
  FL_NOGC(L, rf.r_error = luaL_ref(L, REG));

  FL_NOGC(L, lua_getglobal(L, "pcall"));
  if (!lua_iscfunction(L, -1)) { lua_settop(L, top0); RFBridge::log_warn("global 'pcall' is not a C function; staying inactive"); return false; }
  FL_NOGC(L, rf.r_pcall = luaL_ref(L, REG));

  FL_NOGC(L, lua_getglobal(L, "tostring"));
  if (lua_type(L, -1) == TFUN) { FL_NOGC(L, rf.r_tostring = luaL_ref(L, REG)); } else pop(L, 1);

  FL_NOGC(L, lua_getglobal(L, "_G"));
  if (lua_type(L, -1) == TTAB) {
    rf.host_g = hvalue(s2v(L->top - 1));
    FL_NOGC(L, rf.r_host_g = luaL_ref(L, REG));
  } else pop(L, 1);

  FL_NOGC(L, lua_getglobal(L, "require"));
  if (lua_type(L, -1) == TFUN) { FL_NOGC(L, rf.r_host_require = luaL_ref(L, REG)); } else pop(L, 1);

  FL_NOGC(L, lua_getglobal(L, "collectgarbage"));
  if (lua_iscfunction(L, -1)) {
    FL_NOGC(L, rf.r_gc = luaL_ref(L, REG));
    FL_NOGC(L, lua_pushliteral(L, "step"); rf.r_step = luaL_ref(L, REG));
    FL_NOGC(L, lua_pushliteral(L, "collect"); rf.r_collect = luaL_ref(L, REG));
  } else pop(L, 1);

  // Compile safe table-index helpers inside REFramework's OWN Lua VM so throwing __index/__newindex
  // or "attempt to index a userdata value" uses REFramework's own luaD_throw (C++ throw OR C longjmp)!
  FL_NOGC(L, lua_getglobal(L, "load"));
  if (lua_type(L, -1) != TFUN) { lua_settop(L, top0); return false; }
  FL_NOGC(L, lua_pushliteral(L, "return function(t,k) return t[k] end"));
  if (rf.pcall(L, 1, 1) != 0 || lua_type(L, -1) != TFUN || rf.pcall(L, 0, 1) != 0 || lua_type(L, -1) != TFUN) {
    lua_settop(L, top0); return false;
  }
  FL_NOGC(L, rf.r_host_gettable = luaL_ref(L, REG));

  FL_NOGC(L, lua_getglobal(L, "load"));
  FL_NOGC(L, lua_pushliteral(L, "return function(t,k,v) t[k]=v end"));
  if (rf.pcall(L, 1, 1) != 0 || lua_type(L, -1) != TFUN || rf.pcall(L, 0, 1) != 0 || lua_type(L, -1) != TFUN) {
    lua_settop(L, top0); return false;
  }
  FL_NOGC(L, rf.r_host_settable = luaL_ref(L, REG));

  // Verify TString interning & TValue layout match our statically-linked Lua 5.4.3 headers!
  FL_NOGC(L, lua_getglobal(L, "load"));
  if (lua_type(L, -1) != TFUN) { lua_settop(L, top0); return false; }
  FL_NOGC(L, lua_pushliteral(L, "return 'fastlua_abi_probe'"));
  if (rf.pcall(L, 1, 1) != 0 || lua_type(L, -1) != TFUN) { lua_settop(L, top0); return false; }
  if (rf.pcall(L, 0, 1) != 0 || lua_type(L, -1) != TSTR) { lua_settop(L, top0); return false; }
  const TString* ts_host = tsvalue(s2v(L->top - 1));
  FL_NOGC(L, lua_pushliteral(L, "fastlua_abi_probe"));
  const TString* ts_ours = tsvalue(s2v(L->top - 1));
  bool match = (ts_host == ts_ours);
  lua_settop(L, top0);
  if (!match) {
    RFBridge::log_warn("Lua 5.4 struct/interning layout mismatch; staying inactive");
    return false;
  }
  return true;
}

static void probe_reframework(LS* L, RFBridge::HostState& rf) {
  int top0 = lua_gettop(L);

  // 1. _sol_lua_push_objects weak-value table (verify it is a real plain weak table without __index function)
  FL_NOGC(L, lua_getglobal(L, "_sol_lua_push_objects"));
  if (lua_type(L, -1) == TTAB) {
    bool ok = true;
    if (lua_getmetatable(L, -1)) {
      int it = TNIL;
      FL_NOGC(L, it = lua_getfield(L, -1, "__index"));
      if (it != TNIL) ok = false;
      pop(L, 2);
    }
    if (ok) {
      rf.objs_tab = hvalue(s2v(L->top - 1));
      FL_NOGC(L, rf.r_objs_tab = luaL_ref(L, REG));
    } else pop(L, 1);
  } else pop(L, 1);

  // 2. sdk.* probes (all protected via rf.pcall)
  FL_NOGC(L, lua_getglobal(L, "sdk"));
  if (lua_type(L, -1) == TTAB) {
    int sdk_idx = lua_gettop(L);

    // sdk.to_managed_object
    FL_NOGC(L, lua_getfield(L, sdk_idx, "to_managed_object"));
    if (lua_iscfunction(L, -1)) { FL_NOGC(L, rf.r_tomo = luaL_ref(L, REG)); } else pop(L, 1);

    // sdk.typeof("System.String") -> learn primary managed-object metatable
    FL_NOGC(L, lua_getfield(L, sdk_idx, "typeof"));
    if (lua_type(L, -1) == TFUN) {
      FL_NOGC(L, lua_pushliteral(L, "System.String"));
      if (rf.pcall(L, 1, 1) == 0 && lua_type(L, -1) == TUD) {
        rf.learn_obj_mt(L, -1);
      }
      pop(L, 1);
    } else pop(L, 1);

    // sdk.create_managed_string("FastLuaProbe") -> discover UTF-16 char offset in System.String
    FL_NOGC(L, lua_getfield(L, sdk_idx, "create_managed_string"));
    if (lua_type(L, -1) == TFUN) {
      FL_NOGC(L, lua_pushliteral(L, "FastLuaProbe"));
      if (rf.pcall(L, 1, 1) == 0 && lua_type(L, -1) == TUD) {
        rf.learn_obj_mt(L, -1);
        const char* p = (const char*)RFBridge::ud_ptr(L, -1);
        if (p) {
          struct ProbeStr { const char* base; int found; } ps{p, 0};
          guarded([](void* arg) {
            auto* q = (ProbeStr*)arg;
            static const uint16_t want[13] = {'F','a','s','t','L','u','a','P','r','o','b','e',0};
            for (int off = 8; off <= 96; off += 2) {
              if (memcmp(q->base + off, want, sizeof(want)) == 0) { q->found = off; return; }
            }
          }, &ps);
          rf.str_data = ps.found;
        }
      }
      pop(L, 1);
    } else pop(L, 1);

    // sdk.find_type_definition("System.String") -> discover mt_type, mt_method, mt_field
    FL_NOGC(L, lua_getfield(L, sdk_idx, "find_type_definition"));
    if (lua_type(L, -1) == TFUN) {
      lua_pushvalue(L, -1);
      FL_NOGC(L, rf.r_sdk_find = luaL_ref(L, REG));
      FL_NOGC(L, lua_pushliteral(L, "System.String"));
      if (rf.pcall(L, 1, 1) == 0 && lua_type(L, -1) == TUD) {
        rf.mt_type = RFBridge::ud_mt(L, -1);
        int td_idx = lua_gettop(L);
        // Probe mt_method
        lua_pushvalue(L, td_idx);
        FL_NOGC(L, lua_pushliteral(L, "get_method"));
        if (rf.safe_gettable(L) == 0 && lua_type(L, -1) == TFUN) {
          lua_pushvalue(L, td_idx);
          FL_NOGC(L, lua_pushliteral(L, "get_Length"));
          if (rf.pcall(L, 2, 1) == 0 && lua_type(L, -1) == TUD) {
            rf.mt_method = RFBridge::ud_mt(L, -1);
          }
        }
        lua_settop(L, td_idx);
        // Probe mt_field
        lua_pushvalue(L, td_idx);
        FL_NOGC(L, lua_pushliteral(L, "get_field"));
        if (rf.safe_gettable(L) == 0 && lua_type(L, -1) == TFUN) {
          lua_pushvalue(L, td_idx);
          FL_NOGC(L, lua_pushliteral(L, "_stringLength"));
          if (rf.pcall(L, 2, 1) == 0 && lua_type(L, -1) == TUD) {
            rf.mt_field = RFBridge::ud_mt(L, -1);
          }
        }
      }
      lua_settop(L, sdk_idx);
    } else pop(L, 1);
  }
  lua_settop(L, top0);

  // 3. Vector3f / Vector4f / Quaternion constructors & metatables + Quaternion component layout
  bool all_vec_c = true;
  auto probe_vec = [&](const char* gname, int n, int& r_new, int& r_mt, const Table*& mt_out, Table*& t_out, bool& writable_out, bool is_quat) {
    int t0 = lua_gettop(L);
    FL_NOGC(L, lua_getglobal(L, gname));
    if (lua_type(L, -1) != TTAB) { all_vec_c = false; lua_settop(L, t0); return; }
    FL_NOGC(L, lua_getfield(L, -1, "new"));
    if (!lua_iscfunction(L, -1)) { all_vec_c = false; lua_settop(L, t0); return; }
    lua_pushvalue(L, -1);
    FL_NOGC(L, r_new = luaL_ref(L, REG));
    for (int i = 1; i <= n; i++) lua_pushnumber(L, (Nn)i);
    if (rf.pcall(L, n, 1) == 0 && lua_type(L, -1) == TUD) {
      const Table* mt = RFBridge::ud_mt(L, -1);
      if (mt) {
        mt_out = mt;
        t_out = const_cast<Table*>(mt);
        if (lua_getmetatable(L, -1)) {
          int nit = TNIL;
          FL_NOGC(L, nit = lua_getfield(L, -1, "__newindex"));
          writable_out = (nit != TNIL);
          pop(L, 1);
          FL_NOGC(L, r_mt = luaL_ref(L, REG));
        }
        if (is_quat) {
          const float* d = (const float*)RFBridge::ud_ptr(L, -1);
          if (d) {
            int map[4] = {-1, -1, -1, -1};
            for (int i = 0; i < 4; i++) {
              if (d[i] == 1.f) map[0] = i;
              else if (d[i] == 2.f) map[1] = i;
              else if (d[i] == 3.f) map[2] = i;
              else if (d[i] == 4.f) map[3] = i;
            }
            if (map[0] >= 0 && map[1] >= 0 && map[2] >= 0 && map[3] >= 0) {
              for (int i = 0; i < 4; i++) rf.q_off[i] = map[i];
            } else {
              all_vec_c = false;
            }
          }
        }
      } else {
        all_vec_c = false;
      }
    } else {
      all_vec_c = false;
    }
    lua_settop(L, t0);
  };
  probe_vec("Vector3f", 3, rf.r_v3_new, rf.r_mt_v3, rf.mt_v3, rf.t_v3, rf.v3_writable, false);
  probe_vec("Vector4f", 4, rf.r_v4_new, rf.r_mt_v4, rf.mt_v4, rf.t_v4, rf.v4_writable, false);
  probe_vec("Quaternion", 4, rf.r_q_new, rf.r_mt_q, rf.mt_q, rf.t_q, rf.q_writable, true);
  rf.vec_fast_ok = all_vec_c && rf.t_v3 && rf.t_v4 && rf.t_q;
  if (rf.vec_fast_ok) {
    auto probe_vec_ops = [&](const char* gname, int n,
        bool& f_add, bool& f_sub, bool& f_mul, bool& f_unm, bool& f_eq, uint8_t& len_mode) {
      int t0 = lua_gettop(L);
      static const char* kProbe =
        "local T,n=... "
        "local a=n==3 and T.new(1,2,3) or T.new(1,2,3,4) "
        "local b=n==3 and T.new(4,5,6) or T.new(4,5,6,8) "
        "local mt=getmetatable(a) "
        "local function eq(v,x,y,z,w) return getmetatable(v)==mt and v.x==x and v.y==y and v.z==z and (n==3 or v.w==w) end "
        "local ok1,r1=pcall(function() return a+b end) "
        "local ok2,r2=pcall(function() return b-a end) "
        "local ok3,r3a,r3b=pcall(function() return a*2, a*b end) "
        "local ok4,r4=pcall(function() return -a end) "
        "local ok5,r5a,r5b=pcall(function() local a2=n==3 and T.new(1,2,3) or T.new(1,2,3,4) return a==a2, a==b end) "
        "local ok6,r6=pcall(function() return a:length() end) "
        "return ok1 and eq(r1,5,7,9,12), "
        "       ok2 and eq(r2,3,3,3,4), "
        "       ok3 and eq(r3a,2,4,6,8) and eq(r3b,4,10,18,32), "
        "       ok4 and eq(r4,-1,-2,-3,-4), "
        "       ok5 and r5a==true and r5b==false, "
        "       ok6 and type(r6)=='number' and r6 or nil";
      FL_NOGC(L, lua_getglobal(L, "load"));
      FL_NOGC(L, lua_pushstring(L, kProbe));
      if (rf.pcall(L, 1, 1) == 0 && lua_type(L, -1) == TFUN) {
        FL_NOGC(L, lua_getglobal(L, gname));
        lua_pushinteger(L, n);
        if (rf.pcall(L, 2, 6) == 0) {
          f_add = lua_toboolean(L, -6) != 0;
          f_sub = lua_toboolean(L, -5) != 0;
          f_mul = lua_toboolean(L, -4) != 0;
          f_unm = lua_toboolean(L, -3) != 0;
          f_eq  = lua_toboolean(L, -2) != 0;
          if (lua_type(L, -1) == TNUM) {
            double r6 = lua_tonumber(L, -1);
            double sum = (n == 3) ? 14.0 : 30.0;
            if (r6 == sqrt(sum)) len_mode = 2;
            else if (r6 == (double)sqrtf((float)sum)) len_mode = 1;
            else len_mode = 0;
          }
        }
      }
      lua_settop(L, t0);
    };
    probe_vec_ops("Vector3f", 3, rf.v3_fast_add, rf.v3_fast_sub, rf.v3_fast_mul, rf.v3_fast_unm, rf.v3_fast_eq, rf.v3_len_mode);
    probe_vec_ops("Vector4f", 4, rf.v4_fast_add, rf.v4_fast_sub, rf.v4_fast_mul, rf.v4_fast_unm, rf.v4_fast_eq, rf.v4_len_mode);
  }
  lua_settop(L, top0);
}

static void read_config(LS* L, RFBridge::HostState& rf, bool& out_enabled, bool& out_jit) {
  out_enabled = true;
  out_jit = false; // Default to interpreter (NOJIT=1) per REPORT_3.md
  int top0 = lua_gettop(L);
  FL_NOGC(L, lua_getglobal(L, "json"));
  if (lua_type(L, -1) == TTAB) {
    FL_NOGC(L, lua_getfield(L, -1, "load_file"));
    if (lua_type(L, -1) == TFUN) {
      FL_NOGC(L, lua_pushliteral(L, "LuaAccel.json"));
      if (rf.pcall(L, 1, 1) == 0 && lua_type(L, -1) == TTAB) {
        int ti = lua_gettop(L);
        int et = TNIL;
        FL_NOGC(L, et = lua_getfield(L, ti, "enabled"));
        if (et == TBOOL) out_enabled = (lua_toboolean(L, -1) != 0);
        pop(L, 1);
        int jt = TNIL;
        FL_NOGC(L, jt = lua_getfield(L, ti, "jit"));
        if (jt == TBOOL) out_jit = (lua_toboolean(L, -1) != 0);
        pop(L, 1);
      }
    }
  }
  lua_settop(L, top0);
  if (getenv("FASTLUA_DISABLE")) out_enabled = false;
  if (getenv("FASTLUA_JIT")) out_jit = (atoi(getenv("FASTLUA_JIT")) != 0);
  if (getenv("NOJIT")) out_jit = false;
}

static void install_panel(LS* L, FastLua::VM* vm, const RFBridge::HostState& rf) {
  if (rf.r_pcall == LUA_NOREF) return;
  static const char panel_lua[] =
#include "panel.inc"
  ;
  int top0 = lua_gettop(L);
  FL_NOGC(L, lua_getglobal(L, "load"));
  if (lua_type(L, -1) != TFUN) { lua_settop(L, top0); return; }
  FL_NOGC(L, lua_pushlstring(L, panel_lua, sizeof(panel_lua) - 1); lua_pushliteral(L, "@LuaAccel_panel.lua"));
  if (rf.pcall(L, 2, 1) != 0 || lua_type(L, -1) != TFUN) { lua_settop(L, top0); return; }
  FL_NOGC(L, lua_createtable(L, 0, 3));
  FL_NOGC(L, lua_pushstring(L, RFBridge::VERSION); lua_setfield(L, -2, "version"));
  lua_pushlightuserdata(L, vm);
  FL_NOGC(L, lua_pushcclosure(L, l_panel_stats, 1); lua_setfield(L, -2, "stats"));
  lua_pushlightuserdata(L, vm);
  FL_NOGC(L, lua_pushcclosure(L, l_panel_set_jit, 1); lua_setfield(L, -2, "set_jit"));
  if (rf.pcall(L, 1, 0) != 0) {
    const char* msg = lua_type(L, -1) == TSTR ? lua_tolstring(L, -1, nullptr) : "panel error";
    RFBridge::log_warn("UI panel failed: %s", msg);
  }
  lua_settop(L, top0);
}

static void load_folder_scripts(LS* L, FastLua::VM* vm, bool use_fastlua) {
  std::string dir = get_script_dir();
  std::vector<std::string> files = list_lua_files(dir);
  if (files.empty()) return;
  RFBridge::log_info("Loading %zu script(s) from %s (%s)",
                     files.size(), dir.c_str(),
                     use_fastlua ? (vm->use_jit ? "FastLua JIT" : "FastLua interpreter") : "host Lua (disabled)");
  int top0 = lua_gettop(L);
  for (const std::string& path : files) {
    lua_settop(L, top0);
    // Compile with REFramework's own loadfile under rf.pcall
    lua_rawgeti(L, REG, vm->orig_loadfile_ref);
    FL_NOGC(L, lua_pushlstring(L, path.data(), path.size()));
    if (vm->rf.pcall(L, 1, 2) != 0) {
      const char* err = lua_type(L, -1) == TSTR ? lua_tolstring(L, -1, nullptr) : "loadfile threw";
      RFBridge::log_error("Failed to load %s: %s", path.c_str(), err);
      vm->rf.failed_scripts.push_back(path);
      continue;
    }
    if (lua_type(L, -2) != TFUN) {
      const char* err = lua_type(L, -1) == TSTR ? lua_tolstring(L, -1, nullptr) : "syntax error";
      RFBridge::log_error("Compile error in %s: %s", path.c_str(), err);
      vm->rf.failed_scripts.push_back(path);
      continue;
    }
    pop(L, 1); // pop nil err, leave compiled chunk on top
    if (use_fastlua) {
      int r = FastLua::push_vm_chunk_from_host_fn(L, vm, lua_gettop(L), FastLua::make_ptr(FastLua::TAG_TAB, vm->G));
      if (r == 1) {
        lua_rotate(L, -2, 1);
        pop(L, 1); // drop original host chunk, keep FastLua vm_trampoline
      } else if (r == -1) {
        const char* err = lua_type(L, -1) == TSTR ? lua_tolstring(L, -1, nullptr) : "undump error";
        RFBridge::log_error("FastLua undump error in %s: %s", path.c_str(), err);
        vm->rf.failed_scripts.push_back(path);
        continue;
      }
    }
    if (vm->rf.pcall(L, 0, 0) != 0) {
      const char* err = lua_type(L, -1) == TSTR ? lua_tolstring(L, -1, nullptr) : "runtime error";
      RFBridge::log_error("Runtime error in %s: %s", path.c_str(), err);
      vm->rf.failed_scripts.push_back(path);
      continue;
    }
    vm->rf.loaded_scripts.push_back(path);
    vm->rf.n_scripts_loaded++;
  }
  lua_settop(L, top0);
}

static void on_lua_state_created(lua_State* L) {
  RFBridge::HostState probe_rf;
  if (!probe_lua_abi(L, probe_rf)) {
    install_panel(L, nullptr, probe_rf);
    return;
  }
  probe_reframework(L, probe_rf);

  bool enabled = true, jit = false;
  read_config(L, probe_rf, enabled, jit);

  FastLua::VM* vm = new FastLua::VM();
  vm->rf = std::move(probe_rf);
  vm->rf.script_dir = get_script_dir();
  vm->rf.active = true;
  vm->rf.enabled = enabled;
  vm->init(L);
  if (jit) vm->set_jit_enabled(true);

  // Attach GC holder to L's registry so lua_close(L) cleanly tears down VM
  FastLua::VMHolder* holder = nullptr;
  FL_NOGC(L,
    holder = (FastLua::VMHolder*)lua_newuserdatauv(L, sizeof(FastLua::VMHolder), 0);
    holder->vm = vm;
    lua_createtable(L, 0, 1);
    lua_pushcclosure(L, FastLua::vm_holder_gc, 0);
    lua_setfield(L, -2, "__gc");
    lua_setmetatable(L, -2);
    lua_rawsetp(L, REG, &FastLua::VM_REG_KEY);
    lua_getglobal(L, "loadfile"); vm->orig_loadfile_ref = luaL_ref(L, REG);
    lua_getglobal(L, "load"); vm->orig_load_ref = luaL_ref(L, REG);
  );

  {
    std::lock_guard<std::mutex> lk(g_vms_mu);
    g_vms[L] = vm;
  }

  // Note: Do NOT touch host package.searchers or attach any metatable to host _G!
  // FastLua has its own isolated `require` (NF_REQUIRE) and shares user globals directly via host _G.

  install_panel(L, vm, vm->rf);
  load_folder_scripts(L, vm, enabled);
}

static void on_lua_state_destroyed(lua_State* L) {
  std::lock_guard<std::mutex> lk(g_vms_mu);
  auto it = g_vms.find(L);
  if (it != g_vms.end()) {
    if (it->second) it->second->state_destroying = true;
    g_vms.erase(it);
  }
}

static void on_present() {
  RFBridge::g_frame++;
}

} // namespace

extern "C" {

BOOST_EXPORT void reframework_plugin_required_version(REFrameworkPluginVersion* v) {
  v->major = REFRAMEWORK_PLUGIN_VERSION_MAJOR;
  v->minor = 15;
  v->patch = 0;
  v->game_name = "DD2";
}

BOOST_EXPORT bool reframework_plugin_initialize(const REFrameworkPluginInitializeParam* p) {
  if (!p || !p->functions || !p->sdk) return false;
  RFBridge::g_param = p;
  RFBridge::g_sdk = p->sdk;
  RFBridge::g_typed_numbers = (p->version && p->version->minor >= 16);
  if (p->functions->on_present) p->functions->on_present(on_present);
  if (p->functions->on_lua_state_destroyed) p->functions->on_lua_state_destroyed(on_lua_state_destroyed);
  if (p->functions->on_lua_state_created) p->functions->on_lua_state_created(on_lua_state_created);
  RFBridge::log_info("DD2 Lua Accelerator %s initialized (REFramework %d.%d)",
                     RFBridge::VERSION,
                     p->version ? p->version->major : 0,
                     p->version ? p->version->minor : 0);
  return true;
}

} // extern "C"
