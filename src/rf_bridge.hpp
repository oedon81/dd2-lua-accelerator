#pragma once
// Real REFramework C plugin API & safe Lua 5.4.3 ABI helpers for DD2 Lua Accelerator.
// Obeys REFramework's static-Lua ABI rules:
//  1. Never call lua_error() / luaL_error() from our statically-linked Lua copy; always raise via REFramework's own `error`.
//  2. Never call lua_pcallk() from our statically-linked Lua copy on host functions; always call via REFramework's own `pcall`.
//  3. Wrap host Lua allocations in FL_NOGC() so our copy of Lua never runs a host Lua finalizer directly.
//  4. Guard all raw game-object memory reads with SEH guarded() so freed objects raise clean Lua errors instead of crashing.

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdarg>
#include <vector>
#include <string>
#include <unordered_map>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lobject.h"
#include "lstate.h"
#include "lstring.h"
#include "ltable.h"
#include "lapi.h"
#include "lgc.h"
}
#include "reframework/API.h"
#include "platform.h"

typedef lua_State LS;
typedef lua_CFunction CF;
typedef lua_Integer I;
typedef lua_Number Nn;
#define REG LUA_REGISTRYINDEX
#define UPV(i) lua_upvalueindex(i)
#define pop(L,n) lua_settop(L,-(n)-1)

enum {
  TNIL = LUA_TNIL, TBOOL = LUA_TBOOLEAN, TLUD = LUA_TLIGHTUSERDATA,
  TNUM = LUA_TNUMBER, TSTR = LUA_TSTRING, TTAB = LUA_TTABLE,
  TFUN = LUA_TFUNCTION, TUD = LUA_TUSERDATA, TTHR = LUA_TTHREAD
};

// Suppress host GC during allocations made from our statically-linked copy of Lua 5.4.3.
#define FL_NOGC(L, ...) do { \
  global_State* _fl_g = G(L); \
  const lu_byte _fl_run = _fl_g->gcrunning; \
  _fl_g->gcrunning = 0; \
  __VA_ARGS__; \
  _fl_g->gcrunning = _fl_run; \
} while (0)

namespace RFBridge {

static constexpr const char* VERSION = "0.3.0";

inline const REFrameworkPluginInitializeParam* g_param = nullptr;
inline const REFrameworkSDKData* g_sdk = nullptr;
inline bool g_typed_numbers = false;
inline volatile uint32_t g_frame = 1;

inline void log_info(const char* fmt, ...) {
  char b[1024];
  va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof(b), fmt, ap); va_end(ap);
  if (g_param && g_param->functions && g_param->functions->log_info)
    g_param->functions->log_info("[LuaAccel] %s", b);
}
inline void log_warn(const char* fmt, ...) {
  char b[1024];
  va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof(b), fmt, ap); va_end(ap);
  if (g_param && g_param->functions && g_param->functions->log_warn)
    g_param->functions->log_warn("[LuaAccel] %s", b);
}
inline void log_error(const char* fmt, ...) {
  char b[1024];
  va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof(b), fmt, ap); va_end(ap);
  if (g_param && g_param->functions && g_param->functions->log_error)
    g_param->functions->log_error("[LuaAccel] %s", b);
}

inline bool host_room(LS* L) {
  return getCcalls(L) < LUAI_MAXCCALLS - 12 && (L->stack_last - L->top > 40 || lua_checkstack(L, 40));
}

inline void* ud_ptr(LS* L, int idx) {
  void* u = lua_touserdata(L, idx);
  return u ? *(void**)u : nullptr;
}

inline const Table* ud_mt(LS* L, int idx) {
  int a = (idx < 0) ? (lua_gettop(L) + idx + 1) : idx;
  if (a < 1 || a > lua_gettop(L)) return nullptr;
  const TValue* o = s2v(L->ci->func + a);
  return ttisfulluserdata(o) ? uvalue(o)->metatable : nullptr;
}

// Value kinds matching REFramework's parse_data
enum RFKind : uint8_t {
  RFK_NONE = 0, RFK_VOID, RFK_BOOL,
  RFK_I8, RFK_U8, RFK_I16, RFK_U16, RFK_I32, RFK_U32, RFK_I64,
  RFK_F32, RFK_F64, RFK_STR,
  RFK_VEC3, RFK_VEC4, RFK_QUAT, RFK_OBJ
};

enum RFParam : uint8_t { RFP_OTHER = 0, RFP_FLOATING = 1, RFP_INTEGRAL = 2 };

inline RFKind classify_type(REFrameworkTypeDefinitionHandle t) {
  if (!t || !g_sdk || !g_sdk->type_definition) return RFK_NONE;
  const auto td = g_sdk->type_definition;
  auto named = t;
  if (td->is_enum(t)) {
    named = td->get_underlying_type(t);
    if (!named) return RFK_NONE;
  }
  char n[256] = {};
  unsigned int len = 0;
  if (td->get_full_name(named, n, sizeof(n) - 1, &len) != REFRAMEWORK_ERROR_NONE) return RFK_NONE;
  static const struct { const char* name; RFKind k; } map[] = {
    {"System.Void", RFK_VOID}, {"System.Boolean", RFK_BOOL},
    {"System.SByte", RFK_I8}, {"System.Byte", RFK_U8},
    {"System.Int16", RFK_I16}, {"System.UInt16", RFK_U16},
    {"System.Int32", RFK_I32}, {"System.UInt32", RFK_U32},
    {"System.Int64", RFK_I64}, {"System.UInt64", RFK_I64},
    {"System.Single", RFK_F32}, {"System.Double", RFK_F64},
    {"System.String", RFK_STR},
    {"via.vec3", RFK_VEC3}, {"via.Float3", RFK_VEC3},
    {"via.vec4", RFK_VEC4}, {"via.Float4", RFK_VEC4},
    {"via.Quaternion", RFK_QUAT},
  };
  for (const auto& m : map) if (!strcmp(n, m.name)) return m.k;
  if (!strcmp(n, "via.vec2") || !strcmp(n, "via.Float2") ||
      !strcmp(n, "via.mat4") || !strcmp(n, "via.GameObjectRef") || td->is_valuetype(t))
    return RFK_NONE;
  const auto vm = td->get_vm_obj_type(t);
  return (vm > REFRAMEWORK_VM_OBJ_TYPE_NULL && vm < REFRAMEWORK_VM_OBJ_TYPE_VALTYPE) ? RFK_OBJ : RFK_NONE;
}

inline RFParam classify_param(REFrameworkTypeDefinitionHandle t) {
  if (!t || !g_sdk || !g_sdk->type_definition) return RFP_OTHER;
  if (g_sdk->type_definition->is_enum(t)) t = g_sdk->type_definition->get_underlying_type(t);
  if (!t) return RFP_OTHER;
  RFKind k = classify_type(t);
  if (k == RFK_F32 || k == RFK_F64) return RFP_FLOATING;
  if (k >= RFK_BOOL && k <= RFK_I64) return RFP_INTEGRAL;
  char n[64] = {};
  unsigned int len = 0;
  if (g_sdk->type_definition->get_full_name(t, n, sizeof(n) - 1, &len) == REFRAMEWORK_ERROR_NONE && !strcmp(n, "System.Char"))
    return RFP_INTEGRAL;
  return RFP_OTHER;
}

// Guarded game-memory helpers
inline REFrameworkTypeDefinitionHandle safe_get_td(void* obj) {
  if (!obj || !g_sdk || !g_sdk->managed_object) return nullptr;
  struct A { void* obj; REFrameworkTypeDefinitionHandle td; } a{obj, nullptr};
  bool ok = guarded([](void* p) {
    auto* q = (A*)p;
    q->td = g_sdk->managed_object->get_type_definition((REFrameworkManagedObjectHandle)q->obj);
  }, &a);
  return ok ? a.td : nullptr;
}

inline REFrameworkMethodHandle safe_find_method(REFrameworkTypeDefinitionHandle td, const char* name) {
  if (!td || !name || !g_sdk || !g_sdk->type_definition) return nullptr;
  struct A { REFrameworkTypeDefinitionHandle td; const char* n; REFrameworkMethodHandle m; } a{td, name, nullptr};
  bool ok = guarded([](void* p) {
    auto* q = (A*)p;
    q->m = g_sdk->type_definition->find_method(q->td, q->n);
  }, &a);
  return ok ? a.m : nullptr;
}

inline REFrameworkFieldHandle safe_find_field(REFrameworkTypeDefinitionHandle td, const char* name) {
  if (!td || !name || !g_sdk || !g_sdk->type_definition) return nullptr;
  struct A { REFrameworkTypeDefinitionHandle td; const char* n; REFrameworkFieldHandle f; } a{td, name, nullptr};
  bool ok = guarded([](void* p) {
    auto* q = (A*)p;
    q->f = g_sdk->type_definition->find_field(q->td, q->n);
  }, &a);
  return ok ? a.f : nullptr;
}

inline bool safe_read_field(REFrameworkFieldHandle fh, void* obj, RFKind k, uint8_t out[16]) {
  static const uint8_t sizes[] = {
    0, 0, 1, 1, 1, 2, 2, 4, 4, 8, 4, 8, 8, 12, 16, 16, 8
  };
  uint8_t sz = (k < sizeof(sizes)) ? sizes[k] : 0;
  if (!fh || !obj || sz == 0 || !g_sdk || !g_sdk->field) return false;
  struct A { REFrameworkFieldHandle fh; void* obj; uint8_t sz; uint8_t* out; bool found; } a{fh, obj, sz, out, false};
  bool ok = guarded([](void* p) {
    auto* q = (A*)p;
    const void* d = g_sdk->field->get_data_raw(q->fh, q->obj, false);
    if (!d) return;
    memcpy(q->out, d, q->sz);
    q->found = true;
  }, &a);
  return ok && a.found;
}

struct Utf16Buf { const uint16_t* s; char* out; size_t n; char small[256]; };
inline void utf16_to_utf8_fn(void* p) {
  auto* u = (Utf16Buf*)p;
  const uint16_t* s = u->s;
  size_t n = 0, o = 0;
  while (s[n]) n++;
  if (n * 3 >= sizeof(u->small)) {
    char* big = (char*)malloc(n * 3 + 1);
    if (!big) return;
    u->out = big;
  }
  char* out = u->out;
  for (size_t i = 0; i < n; i++) {
    uint32_t ch = s[i];
    if (ch >= 0xD800 && ch < 0xDC00 && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000) {
      ch = 0x10000 + ((ch - 0xD800) << 10) + (s[i + 1] - 0xDC00);
      i++;
    } else if (ch >= 0xD800 && ch < 0xE000) {
      ch = 0xFFFD;
    }
    if (ch < 0x80) out[o++] = (char)ch;
    else if (ch < 0x800) { out[o++] = (char)(0xC0 | (ch >> 6)); out[o++] = (char)(0x80 | (ch & 63)); }
    else if (ch < 0x10000) { out[o++] = (char)(0xE0 | (ch >> 12)); out[o++] = (char)(0x80 | ((ch >> 6) & 63)); out[o++] = (char)(0x80 | (ch & 63)); }
    else { out[o++] = (char)(0xF0 | (ch >> 18)); out[o++] = (char)(0x80 | ((ch >> 12) & 63)); out[o++] = (char)(0x80 | ((ch >> 6) & 63)); out[o++] = (char)(0x80 | (ch & 63)); }
  }
  u->n = o;
}

inline bool safe_read_utf16(const char* str_obj, int str_data_off, std::string& out) {
  if (!str_obj || str_data_off <= 0) return false;
  Utf16Buf u{};
  u.s = (const uint16_t*)(str_obj + str_data_off);
  u.out = u.small;
  u.n = 0;
  bool ok = guarded(utf16_to_utf8_fn, &u);
  if (ok) out.assign(u.out, u.n);
  if (u.out != u.small) free(u.out);
  return ok;
}

struct InvokeResult { alignas(16) uint8_t bytes[160]; };

// Per-lua_State REFramework runtime bindings discovered at on_lua_state_created
struct HostState {
  int r_error = LUA_NOREF;
  int r_pcall = LUA_NOREF;
  int r_tostring = LUA_NOREF;
  int r_gc = LUA_NOREF;
  int r_step = LUA_NOREF;
  int r_collect = LUA_NOREF;
  int r_tomo = LUA_NOREF;
  int r_v3_new = LUA_NOREF;
  int r_v4_new = LUA_NOREF;
  int r_q_new = LUA_NOREF;
  int r_sdk_find = LUA_NOREF;
  int r_host_gettable = LUA_NOREF;
  int r_host_settable = LUA_NOREF;
  int r_host_getfield = LUA_NOREF;
  int r_host_g = LUA_NOREF;
  Table* host_g = nullptr;
  int r_host_require = LUA_NOREF;
  int r_mt_v3 = LUA_NOREF;
  int r_mt_v4 = LUA_NOREF;
  int r_mt_q = LUA_NOREF;
  std::string script_dir;

  bool vec_fast_ok = false; // true iff Vector3f/Vector4f/Quaternion.new are original C functions & metatables discovered
  bool v3_writable = false;
  bool v4_writable = false;
  bool q_writable  = false;
  bool v3_fast_add = false, v3_fast_sub = false, v3_fast_mul = false, v3_fast_unm = false, v3_fast_eq = false;
  bool v4_fast_add = false, v4_fast_sub = false, v4_fast_mul = false, v4_fast_unm = false, v4_fast_eq = false;
  uint8_t v3_len_mode = 0; // 0 = host fallback, 1 = float sqrtf, 2 = double sqrt
  uint8_t v4_len_mode = 0;

  Table* objs_tab = nullptr;
  int r_objs_tab = LUA_NOREF;

  const Table* mt_obj[8] = {};
  int n_obj_mt = 0;
  const Table* mt_seen[64] = {};
  int n_seen_mt = 0;

  const Table* mt_v3 = nullptr; Table* t_v3 = nullptr;
  const Table* mt_v4 = nullptr; Table* t_v4 = nullptr;
  const Table* mt_q  = nullptr; Table* t_q  = nullptr;
  const Table* mt_type = nullptr;
  const Table* mt_method = nullptr;
  const Table* mt_field = nullptr;

  int q_off[4] = {3, 0, 1, 2}; // index in raw float[4] for w, x, y, z (probed at startup)
  int str_data = 0;            // byte offset of UTF-16 chars in System.String (probed at startup)

  bool active = false;
  bool enabled = true;
  uint64_t n_fast_calls = 0;
  uint64_t n_fast_fields = 0;
  uint64_t n_host_fallbacks = 0;
  int n_scripts_loaded = 0;
  std::vector<std::string> loaded_scripts;
  std::vector<std::string> failed_scripts;

  int find_obj_mt(const Table* mt) const {
    if (!mt) return -1;
    for (int i = 0; i < n_obj_mt; i++) if (mt_obj[i] == mt) return i;
    return -1;
  }

  int learn_obj_mt(LS* L, int idx) {
    const Table* mt = ud_mt(L, idx);
    if (!mt) return -1;
    int existing = find_obj_mt(mt);
    if (existing >= 0) return existing;
    for (int i = 0; i < n_seen_mt; i++) if (mt_seen[i] == mt) return -1;
    if (n_seen_mt < 64) mt_seen[n_seen_mt++] = mt;
    if (n_obj_mt >= 8) return -1;
    void* p = ud_ptr(L, idx);
    if (!p) return -1;
    struct A { void* p; bool ok; } a{p, false};
    if (!guarded([](void* arg) {
      auto* q = (A*)arg;
      q->ok = g_sdk && g_sdk->managed_object && g_sdk->managed_object->is_managed_object(q->p);
    }, &a) || !a.ok) return -1;
    int id = n_obj_mt++;
    mt_obj[id] = mt;
    return id;
  }

  void relieve(LS* L) const {
    if (!G(L)->gcrunning || G(L)->GCdebt < 256 * 1024 || r_gc == LUA_NOREF || !host_room(L)) return;
    lua_rawgeti(L, REG, r_gc);
    lua_rawgeti(L, REG, r_step);
    lua_pushinteger(L, 1);
    lua_callk(L, 2, 0, 0, nullptr);
  }

  void relieve_obj_release(LS* L, int step = 1) const {
    if (r_gc == LUA_NOREF || r_step == LUA_NOREF || !host_room(L)) return;
    lua_rawgeti(L, REG, r_gc);
    lua_rawgeti(L, REG, r_step);
    lua_pushinteger(L, step);
    if (pcall(L, 2, 0) != 0) pop(L, 1);
  }

  void collect_host(LS* L) const {
    if (r_gc == LUA_NOREF || r_collect == LUA_NOREF || !host_room(L)) return;
    lua_rawgeti(L, REG, r_gc);
    lua_rawgeti(L, REG, r_collect);
    if (pcall(L, 1, 0) != 0) pop(L, 1);
  }

  // Raise an error using REFramework's own `error` C function (safe for both C longjmp and C++ throw Lua builds).
  // Error object is on top of stack on entry. Does not return.
  int raise_top(LS* L) const {
    if (r_error != LUA_NOREF) {
      int err_idx = lua_gettop(L);
      lua_rawgeti(L, REG, r_error);
      lua_insert(L, err_idx); // [..., r_error, err_obj]
      lua_pushinteger(L, 0);
      lua_callk(L, 2, 0, 0, nullptr);
    }
    return 0;
  }

  int raise_msg(LS* L, const char* msg) const {
    FL_NOGC(L, lua_pushstring(L, msg ? msg : "error"));
    return raise_top(L);
  }

  // Protected call via REFramework's own `pcall` C function (safe for both C longjmp and C++ throw Lua builds!).
  // Stack on entry: [..., fn, arg1..argN] (top = fn_idx + nargs).
  // Returns 0 on success with results at [fn_idx .. fn_idx + got - 1] (and stack trimmed to fn_idx + got - 1).
  // Returns 1 on error with error object on top (at fn_idx).
  int pcall(LS* L, int nargs, int nresults) const {
    int fn_idx = lua_gettop(L) - nargs;
    lua_rawgeti(L, REG, r_pcall);
    lua_insert(L, fn_idx); // [..., r_pcall, fn, arg1..argN]
    int want = (nresults < 0) ? LUA_MULTRET : (nresults < 1 ? 2 : nresults + 1);
    lua_callk(L, nargs + 1, want, 0, nullptr);
    bool ok = lua_toboolean(L, fn_idx) != 0;
    if (!ok) {
      // Leave ONLY the error object at fn_idx (top == fn_idx).
      lua_remove(L, fn_idx);
      lua_settop(L, fn_idx);
      return 1;
    }
    lua_remove(L, fn_idx); // remove ok boolean; leaves results at fn_idx..
    if (nresults == 0) lua_settop(L, fn_idx - 1);
    return 0;
  }

  static int l_host_gettable(LS* L) { lua_gettable(L, 1); return 1; }
  static int l_host_settable(LS* L) { lua_settable(L, 1); return 0; }

  // Safe lua_gettable(L, obj, key): stack on entry [..., obj, key] -> on ok [..., val], returns 0; on err [..., err], returns 1.
  int safe_gettable(LS* L) const {
    int base = lua_gettop(L) - 1;
    lua_rawgeti(L, REG, r_host_gettable);
    lua_insert(L, base);
    return pcall(L, 2, 1);
  }

  // Safe lua_settable(L, obj, key, val): stack on entry [..., obj, key, val] -> on ok [...], returns 0; on err [..., err], returns 1.
  int safe_settable(LS* L) const {
    int base = lua_gettop(L) - 2;
    lua_rawgeti(L, REG, r_host_settable);
    lua_insert(L, base);
    return pcall(L, 3, 0);
  }

  // Push sol2 float vector/quaternion userdata without running host GC.
  void push_floats(LS* L, Table* mt, const float* v, int n) const {
    char* m = nullptr;
    FL_NOGC(L, m = (char*)lua_newuserdatauv(L, 8 + 16 + 16, 1));
    float* d = (float*)(((uintptr_t)m + 8 + 15) & ~(uintptr_t)15);
    *(float**)m = d;
    memcpy(d, v, (size_t)n * sizeof(float));
    Udata* u = uvalue(s2v(L->top - 1));
    u->metatable = mt;
    luaC_objbarrier(L, u, mt);
    luaC_checkfinalizer(L, obj2gco(u), mt);
    relieve(L);
  }

  // Push real REFramework managed object userdata wrapper (reusing _sol_lua_push_objects or calling sdk.to_managed_object).
  bool push_managed_obj(LS* L, void* p) {
    if (!p) { lua_pushnil(L); return true; }
    if (objs_tab) {
      const TValue* tv = luaH_getint(objs_tab, (lua_Integer)(uintptr_t)p);
      if (ttisfulluserdata(tv)) {
        setobj2s(L, L->top, tv);
        L->top++;
        return true;
      }
    }
    if (r_tomo == LUA_NOREF) { lua_pushnil(L); return false; }
    lua_rawgeti(L, REG, r_tomo);
    lua_pushinteger(L, (lua_Integer)(uintptr_t)p);
    if (pcall(L, 1, 1) != 0) {
      pop(L, 1);
      lua_pushnil(L);
      return false;
    }
    if (lua_type(L, -1) == TUD) learn_obj_mt(L, -1);
    return lua_type(L, -1) == TUD;
  }
};

} // namespace RFBridge
