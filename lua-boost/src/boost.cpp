// DD2 Lua Boost: a REFramework plugin that speeds up Lua mods without changing them.
//
// It replaces the slow parts of REFramework's Lua bindings (sdk calls, field reads, vector access) with cached versions
// that do the same work. Everything still runs in REFramework's own Lua, and game methods are still called through
// REFramework's own invoke.
//
// Rules this file follows:
//  1. Never raise a Lua error from this copy of Lua. REFramework's copy may unwind differently, so errors are raised by
//     calling REFramework's own `error` function (see raise()).
//  2. Never run a Lua function from this copy of Lua. Lua code is run through REFramework's own `pcall`.
//  3. Decide between the fast and the original path BEFORE calling a game method, so it never runs twice.
//  4. Memory of game objects is only touched inside guarded(). REFramework turns a fault there into a Lua error, so do we.
//  5. The first uses of every getter and field are compared with the original. A mismatch turns that one off for good.

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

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

namespace {

#define UPV(i) lua_upvalueindex(i)
constexpr int MAX_ARGS = 6;
constexpr int VERIFY_COUNT = 2;   // matching comparisons needed before a getter or field uses the fast path
constexpr int MAX_BAD = 6;        // mismatches before it is turned off (values can change between two reads)
constexpr const char* VERSION = "0.1.3";

const REFrameworkPluginInitializeParam* g_param = nullptr;
const REFrameworkSDKData* g_sdk = nullptr;
bool g_typed_numbers = false;     // since plugin API 1.16 REFramework converts number arguments to the parameter's type
volatile uint32_t g_frame = 1;    // advanced by on_present

void logf(const char* fmt, ...) {
    char b[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    if (g_param && g_param->functions && g_param->functions->log_info) g_param->functions->log_info("[LuaBoost] %s", b);
}

// ---------------------------------------------------------------- value kinds

enum Kind : uint8_t {
    K_NONE, K_VOID, K_BOOL, K_I8, K_U8, K_I16, K_U16, K_I32, K_U32, K_I64, K_F32, K_F64, K_STR,
    K_VEC2, K_VEC3, K_VEC4, K_QUAT, K_OBJ, K_COUNT
};

// Same type switch as REFramework's parse_data, done once per method instead of on every call.
Kind kind_of(REFrameworkTypeDefinitionHandle t) {
    if (!t) return K_NONE;
    const auto td = g_sdk->type_definition;
    auto named = t;
    if (td->is_enum(t)) {
        named = td->get_underlying_type(t);
        if (!named) return K_NONE;
    }
    char n[256] = {};
    unsigned int len = 0;
    if (td->get_full_name(named, n, sizeof(n) - 1, &len) != REFRAMEWORK_ERROR_NONE) return K_NONE;
    static const struct { const char* name; Kind k; } map[] = {
        {"System.Void", K_VOID}, {"System.Boolean", K_BOOL}, {"System.SByte", K_I8}, {"System.Byte", K_U8},
        {"System.Int16", K_I16}, {"System.UInt16", K_U16}, {"System.Int32", K_I32}, {"System.UInt32", K_U32},
        {"System.Int64", K_I64}, {"System.UInt64", K_I64}, {"System.Single", K_F32}, {"System.Double", K_F64},
        {"System.String", K_STR}, {"via.vec2", K_VEC2}, {"via.Float2", K_VEC2}, {"via.vec3", K_VEC3},
        {"via.Float3", K_VEC3}, {"via.vec4", K_VEC4}, {"via.Float4", K_VEC4}, {"via.Quaternion", K_QUAT},
    };
    for (const auto& m : map) if (!strcmp(n, m.name)) return m.k;
    if (!strcmp(n, "via.mat4") || !strcmp(n, "via.GameObjectRef") || td->is_valuetype(t)) return K_NONE;
    const auto vm = td->get_vm_obj_type(t);
    return vm > REFRAMEWORK_VM_OBJ_TYPE_NULL && vm < REFRAMEWORK_VM_OBJ_TYPE_VALTYPE ? K_OBJ : K_NONE;
}

// ---------------------------------------------------------------- caches

enum Param : uint8_t { P_OTHER, P_FLOATING, P_INTEGRAL };

// REFramework's classify_numeric_param (plugin API 1.16 and newer).
Param param_of(REFrameworkTypeDefinitionHandle t) {
    if (t && g_sdk->type_definition->is_enum(t)) t = g_sdk->type_definition->get_underlying_type(t);
    if (!t) return P_OTHER;
    const Kind k = kind_of(t);
    if (k == K_F32 || k == K_F64) return P_FLOATING;
    if (k >= K_BOOL && k <= K_I64) return P_INTEGRAL;
    char n[64] = {};
    unsigned int len = 0;
    if (g_sdk->type_definition->get_full_name(t, n, sizeof(n) - 1, &len) == REFRAMEWORK_ERROR_NONE && !strcmp(n, "System.Char")) return P_INTEGRAL;
    return P_OTHER;
}

enum Mode : uint8_t { M_VERIFY, M_FAST, M_ORIGINAL, M_LEARN_VOID, M_WAIT_KIND };

struct Entry {
    void* owner;        // type definition, or the method / field itself
    const void* name;   // interned Lua string, or null when keyed by method / field
    void* target;       // method or field handle
    int void_ref;       // what the original returned for a void method
    Mode mode;
    Kind kind;
    uint8_t nparams, ok, bad;
    bool is_static;
    bool index_ok, index_hidden;   // fields: was obj.name asked from the original, and did it give a function of the wrapper instead
    uint8_t param[MAX_ARGS];   // how each parameter takes a number, see Param
};

template <unsigned N> struct Cache {
    Entry e[N];
    unsigned used;
    // Returns the slot for a key. `fresh` is set when the slot is new. Null when the cache is full.
    Entry* find(void* owner, const void* name, bool& fresh) {
        unsigned h = (unsigned)((((uintptr_t)owner >> 4) * 0x9E3779B1u) ^ ((uintptr_t)name >> 4) * 0x85EBCA6Bu);
        h = (h ^ (h >> 15)) & (N - 1);
        while (e[h].owner) {
            if (e[h].owner == owner && e[h].name == name) { fresh = false; return &e[h]; }
            h = (h + 1) & (N - 1);
        }
        if (used >= N - N / 4) return nullptr;
        used++;
        fresh = true;
        memset(&e[h], 0, sizeof(Entry));
        e[h].owner = owner;
        e[h].name = name;
        e[h].void_ref = LUA_NOREF;
        e[h].mode = M_ORIGINAL;
        return &e[h];
    }
};

struct RefSlot { void* owner; const void* name; int ref; };
struct LongName { unsigned hash, len; const TString* canon; };   // names over 40 characters are not interned by Lua
struct Patch { int table_ref, key_ref, orig_ref, new_ref; };

struct Ctx {
    lua_State* main;
    bool on, broken;
    Table* objs;                 // REFramework's weak table: address -> wrapper
    int r_error, r_pcall, r_tomo, r_gc, r_step;
    const Table* mt_obj[8]; int n_obj;        // metatables of managed object wrappers
    const Table* mt_seen[64]; int n_seen;
    const Table *mt_v2, *mt_v3, *mt_v4, *mt_q, *mt_method, *mt_field, *mt_type;
    Table *t_v2, *t_v3, *t_v4, *t_q;
    int q_off[4];                // where w, x, y, z of a quaternion are stored
    int str_data;                // offset of the text inside a System.String, 0 = unknown
    bool kind_ok[K_COUNT];
    Cache<8192> methods;
    Cache<4096> fields;
    Cache<2048> by_handle;       // methods and fields reached through their definition
    RefSlot memo[8192]; unsigned n_memo;      // results that can never change (type database lookups)
    LongName longs[512]; unsigned n_long;
    Patch patch[96]; int n_patch;
    const TString *s_call, *s_get_field, *s_get_address, *s_get_type_definition, *s_get_data, *s_get_method, *s_get_field_td, *s_get_full_name, *s_get_name, *s_get_type, *s_get_return_type;
    // statistics
    uint64_t n_fast, n_orig, n_mismatch;
    // timing
    struct Timer { char name[96]; double ms; uint64_t calls; } timer[512];
    int n_timer;
    struct { int id; int64_t start; int64_t child; } stack[64];
    int depth;
};

// ---------------------------------------------------------------- small helpers

inline const TValue* arg(lua_State* L, int i) { return s2v(L->ci->func + i); }
inline int argc(lua_State* L) { return (int)(L->top - (L->ci->func + 1)); }

// Allocate without letting this copy of Lua run a garbage collection step (it could run Lua finalizers, see rule 2).
// The debt stays, so REFramework's copy does the step at its next allocation.
#define NO_GC(L, stmt) do { global_State* g_ = G(L); const lu_byte run_ = g_->gcrunning; g_->gcrunning = 0; stmt; g_->gcrunning = run_; } while (0)

// Is there room for a nested call? Without it this copy of Lua would raise "stack overflow" or "C stack overflow" itself,
// or grow the stack, which runs a garbage collection step (see rules 1 and 2). The original is used instead then.
inline bool room(lua_State* L) { return getCcalls(L) < LUAI_MAXCCALLS - 10 && (L->stack_last - L->top > 80 || lua_checkstack(L, 80)); }

// Raises an error the way REFramework's copy of Lua does. Does not return.
int raise(Ctx* c, lua_State* L, const char* msg) {
    lua_rawgeti(L, LUA_REGISTRYINDEX, c->r_error);
    NO_GC(L, lua_pushstring(L, msg));
    lua_pushinteger(L, 0);
    lua_callk(L, 2, 0, 0, nullptr);
    return 0;
}

// Continues as the original function kept in an upvalue, with the current arguments, like a tail call. It takes the place
// of this function in the current call, so stack limits, errors and garbage collection are exactly those of the original.
int original(lua_State* L, int upv) {
    const TValue* f = &clCvalue(s2v(L->ci->func))->upvalue[upv - 1];
    if (ttisCclosure(f)) {
        const lua_CFunction fn = clCvalue(f)->f;
        setobj2s(L, L->ci->func, f);
        return fn(L);
    }
    const lua_CFunction fn = fvalue(f);   // only C functions are ever replaced
    setobj2s(L, L->ci->func, f);
    return fn(L);
}

// Values made here do not start a collection. A long loop that only makes such values would never free any, so let
// REFramework's copy do a step when much has piled up.
void relieve(Ctx* c, lua_State* L) {
    if (!G(L)->gcrunning || G(L)->GCdebt < 256 * 1024 || !c->r_gc || !room(L)) return;
    lua_rawgeti(L, LUA_REGISTRYINDEX, c->r_gc);
    lua_rawgeti(L, LUA_REGISTRYINDEX, c->r_step);
    lua_pushinteger(L, 1);
    lua_callk(L, 2, 0, 0, nullptr);
}

inline void* pointer_in(const TValue* o) { return *(void**)getudatamem(uvalue(o)); }   // sol2 stores the pointer first
inline const Table* mt_of(const TValue* o) { return ttisfulluserdata(o) ? uvalue(o)->metatable : nullptr; }
inline bool is_obj_mt(const Ctx* c, const Table* mt) {
    if (!mt) return false;
    for (int i = 0; i < c->n_obj; i++) if (c->mt_obj[i] == mt) return true;
    return false;
}
// The managed object behind an argument, or null when it is anything else.
inline void* object_arg(const Ctx* c, const TValue* o) { return is_obj_mt(c, mt_of(o)) ? pointer_in(o) : nullptr; }

// The type of an object, or null when the game has freed the object. The original then handles the call: it knows which of
// its functions still work on such an object, and gives REFramework's own error for the others.
void* type_of(void* obj) {
    struct A { void* obj; void* td; } a = {obj, nullptr};
    return guarded([](void* p) { auto* q = (A*)p; q->td = g_sdk->managed_object->get_type_definition((REFrameworkManagedObjectHandle)q->obj); }, &a) ? a.td : nullptr;
}

int ref_top(lua_State* L) { return luaL_ref(L, LUA_REGISTRYINDEX); }

// A stable identity for a name. Lua interns names up to 40 characters, longer ones are looked up by content.
const void* name_key(Ctx* c, lua_State* L, int idx) {
    const TString* s = tsvalue(arg(L, idx));
    if (s->tt == LUA_VSHRSTR) return s;
    const char* p = getstr(s);
    const unsigned len = (unsigned)s->u.lnglen;
    unsigned h = len;
    for (unsigned i = 0; i < len; i++) h = h * 31 + (unsigned char)p[i];
    if (!h) h = 1;
    unsigned i = h & 511;
    while (c->longs[i].hash) {
        const LongName& l = c->longs[i];
        if (l.hash == h && l.len == len && !memcmp(getstr(l.canon), p, len)) return l.canon;
        i = (i + 1) & 511;
    }
    if (c->n_long >= 384) return nullptr;
    c->n_long++;
    lua_pushvalue(L, idx);
    ref_top(L);   // keep it alive for as long as the state
    c->longs[i] = {h, len, s};
    return s;
}
void anchor(lua_State* L, int idx) { lua_pushvalue(L, idx); ref_top(L); }

RefSlot* memo_slot(Ctx* c, void* owner, const void* name) {
    unsigned h = (unsigned)(((uintptr_t)owner >> 4) * 31 ^ ((uintptr_t)name >> 4) * 0x9E3779B1u);
    h = (h ^ (h >> 13)) & 8191;
    while (c->memo[h].owner && (c->memo[h].owner != owner || c->memo[h].name != name)) h = (h + 1) & 8191;
    return &c->memo[h];
}

// ---------------------------------------------------------------- pushing results

// Wrappers are never kept alive here. A wrapper holds a reference on its game object, and Lua's generational collector
// stops looking at anything that survives two collections, so holding one for a moment can hold the object for minutes.
// (0.1.0 and 0.1.1 did that. test/lifetime.lua checks it.)
void learn_wrapper(Ctx* c, lua_State* L);

void push_object(Ctx* c, lua_State* L, void* p) {
    if (!p) { lua_pushnil(L); return; }
    if (c->objs) {
        const TValue* tv = luaH_getint(c->objs, (lua_Integer)(uintptr_t)p);
        if (ttisfulluserdata(tv)) {
            setobj2s(L, L->top, tv);
            L->top++;
            return;
        }
    }
    // Not wrapped yet: REFramework creates the wrapper and does its own reference counting.
    lua_rawgeti(L, LUA_REGISTRYINDEX, c->r_tomo);
    lua_pushinteger(L, (lua_Integer)(uintptr_t)p);
    lua_callk(L, 1, 1, 0, nullptr);
    learn_wrapper(c, L);
}

void push_floats(Ctx* c, lua_State* L, Table* mt, const float* v, int n) {
    // Same layout as sol2: a pointer to the value, followed by the value.
    char* m;
    NO_GC(L, m = (char*)lua_newuserdatauv(L, 8 + 16 + 16, 1));
    float* d = (float*)(((uintptr_t)m + 8 + 15) & ~(uintptr_t)15);
    *(float**)m = d;
    memcpy(d, v, (size_t)n * sizeof(float));
    Udata* u = uvalue(s2v(L->top - 1));
    u->metatable = mt;
    luaC_objbarrier(L, u, mt);
    luaC_checkfinalizer(L, obj2gco(u), mt);
    relieve(c, L);
}

struct Utf { const uint16_t* s; char* out; size_t n; char small[256]; };
void to_utf8(void* p) {
    Utf* u = (Utf*)p;
    const uint16_t* s = u->s;
    size_t n = 0, o = 0;
    while (s[n]) n++;
    if (n * 3 >= sizeof(u->small)) { char* big = (char*)malloc(n * 3 + 1); if (!big) return; u->out = big; }
    char* out = u->out;
    for (size_t i = 0; i < n; i++) {
        uint32_t ch = s[i];
        if (ch >= 0xD800 && ch < 0xDC00 && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000) { ch = 0x10000 + ((ch - 0xD800) << 10) + (s[i + 1] - 0xDC00); i++; }
        else if (ch >= 0xD800 && ch < 0xE000) ch = 0xFFFD;
        if (ch < 0x80) out[o++] = (char)ch;
        else if (ch < 0x800) { out[o++] = (char)(0xC0 | ch >> 6); out[o++] = (char)(0x80 | (ch & 63)); }
        else if (ch < 0x10000) { out[o++] = (char)(0xE0 | ch >> 12); out[o++] = (char)(0x80 | (ch >> 6 & 63)); out[o++] = (char)(0x80 | (ch & 63)); }
        else { out[o++] = (char)(0xF0 | ch >> 18); out[o++] = (char)(0x80 | (ch >> 12 & 63)); out[o++] = (char)(0x80 | (ch >> 6 & 63)); out[o++] = (char)(0x80 | (ch & 63)); }
    }
    u->n = o;
}
void push_utf16(Ctx* c, lua_State* L, const uint16_t* s) {
    Utf u;
    u.s = s;
    u.out = u.small;
    u.n = 0;
    const bool ok = guarded(to_utf8, &u);
    if (ok) NO_GC(L, lua_pushlstring(L, u.out, u.n));
    if (u.out != u.small) free(u.out);
    if (!ok) raise(c, L, "access violation reading a game string");
    relieve(c, L);
}

// Pushes a value of a known kind. `method` results hold a Single as a double, fields hold it as a float.
void push_value(Ctx* c, lua_State* L, Kind k, const void* d, bool method) {
    switch (k) {
    case K_BOOL: lua_pushboolean(L, *(const uint8_t*)d != 0); break;
    case K_I8: lua_pushinteger(L, *(const int8_t*)d); break;
    case K_U8: lua_pushinteger(L, *(const uint8_t*)d); break;
    case K_I16: lua_pushinteger(L, *(const int16_t*)d); break;
    case K_U16: lua_pushinteger(L, *(const uint16_t*)d); break;
    case K_I32: lua_pushinteger(L, *(const int32_t*)d); break;
    case K_U32: lua_pushinteger(L, *(const uint32_t*)d); break;
    case K_I64: lua_pushinteger(L, *(const int64_t*)d); break;
    case K_F32: lua_pushnumber(L, method ? *(const double*)d : (double)*(const float*)d); break;
    case K_F64: lua_pushnumber(L, *(const double*)d); break;
    case K_STR: {
        const char* s = *(const char* const*)d;
        if (s) push_utf16(c, L, (const uint16_t*)(s + c->str_data)); else lua_pushnil(L);
        break;
    }
    case K_VEC2: push_floats(c, L, c->t_v2, (const float*)d, 2); break;
    case K_VEC3: push_floats(c, L, c->t_v3, (const float*)d, 3); break;
    case K_VEC4: push_floats(c, L, c->t_v4, (const float*)d, 4); break;
    case K_QUAT: push_floats(c, L, c->t_q, (const float*)d, 4); break;
    case K_OBJ: push_object(c, L, *(void* const*)d); break;
    default: lua_pushnil(L); break;
    }
}

bool kind_supported(const Ctx* c, Kind k) {
    switch (k) {
    case K_NONE: return false;
    case K_STR: return c->str_data != 0;
    case K_VEC2: return c->t_v2 != nullptr;
    case K_VEC3: return c->t_v3 != nullptr;
    case K_VEC4: return c->t_v4 != nullptr;
    case K_QUAT: return c->t_q != nullptr;
    default: return true;
    }
}

// Are the values at two stack positions the same result?
bool same_result(Ctx* c, lua_State* L, int a, int b) {
    if (lua_type(L, a) != lua_type(L, b)) return false;
    if (lua_type(L, a) == LUA_TNUMBER && lua_isinteger(L, a) != lua_isinteger(L, b)) return false;
    if (lua_rawequal(L, a, b)) return true;
    if (lua_type(L, a) == LUA_TNUMBER) { const double x = lua_tonumber(L, a), y = lua_tonumber(L, b); return x != x && y != y; }
    const TValue *x = s2v(L->ci->func + a), *y = s2v(L->ci->func + b);
    const Table* mt = mt_of(x);
    if (!mt || mt != mt_of(y)) return false;
    const int n = mt == c->mt_v2 ? 2 : mt == c->mt_v3 ? 3 : mt == c->mt_v4 || mt == c->mt_q ? 4 : 0;
    return n && !memcmp(pointer_in(x), pointer_in(y), (size_t)n * sizeof(float));
}

void count_check(Ctx* c, Entry* e, bool same, const char* what) {
    if (same) {
        if (++e->ok >= VERIFY_COUNT) { e->mode = M_FAST; c->kind_ok[e->kind] = true; }
        return;
    }
    e->ok = 0;
    // A different object each time means the getter makes a new one per call. Do not make more of them than needed.
    if (++e->bad >= MAX_BAD || e->kind == K_OBJ) {
        e->mode = M_ORIGINAL;
        c->n_mismatch++;
        logf("%s keeps the original path: results differed", what);
    }
}

// ---------------------------------------------------------------- calling game methods

void fill_method(const Ctx* c, Entry* e, REFrameworkMethodHandle m) {
    e->target = m;
    e->mode = M_ORIGINAL;
    if (!m) return;
    const auto api = g_sdk->method;
    const unsigned np = api->get_num_params(m);
    e->nparams = (uint8_t)np;
    e->is_static = api->is_static(m);
    e->kind = kind_of(api->get_return_type(m));
    if (np > MAX_ARGS || !kind_supported(c, e->kind)) return;
    // Methods of boxed structs need an adjusted `this` in some games. Rare, so REFramework keeps handling them.
    const auto owner = api->get_declaring_type(m);
    if (!owner || g_sdk->type_definition->is_valuetype(owner)) return;
    if (np) {
        REFrameworkMethodParameter ps[MAX_ARGS] = {};
        unsigned char mods[MAX_ARGS] = {};
        unsigned int got = 0;
        if (api->get_params(m, ps, sizeof(ps), &got) != REFRAMEWORK_ERROR_NONE || got != np) return;
        if (g_typed_numbers && (api->get_param_modifiers(m, mods, sizeof(mods), &got) != REFRAMEWORK_ERROR_NONE || got != np)) return;
        // An out/ref/pointer parameter takes an address, a number passed there is not converted.
        for (unsigned i = 0; i < np; i++) e->param[i] = mods[i] ? P_OTHER : param_of(ps[i].t);
    }
    const char* n = api->get_name(m);
    e->mode = e->kind == K_VOID ? M_LEARN_VOID : n && !strncmp(n, "get_", 4) ? M_VERIFY : M_WAIT_KIND;
}

struct InvokeResult { alignas(16) uint8_t bytes[160]; };

// Runs a game method. Returns the number of results, or -1 when the original has to handle this call.
// `first` is the stack position of the first method argument, `orig` the upvalue holding the original function.
int run_method(Ctx* c, lua_State* L, Entry* e, void* self, int first, int orig) {
    const int top = argc(L), n = top - first + 1;
    if (e->mode == M_ORIGINAL || n != e->nparams) return -1;
    if (e->mode == M_WAIT_KIND) {
        if (!c->kind_ok[e->kind]) return -1;
        e->mode = M_FAST;
    }
    void* a[MAX_ARGS + 1];
    alignas(16) float vec[MAX_ARGS + 1][4];
    for (int i = 0; i < n; i++) {
        const TValue* o = arg(L, first + i);
        switch (ttypetag(o)) {
        case LUA_VNIL: a[i] = nullptr; break;
        case LUA_VFALSE: a[i] = nullptr; break;
        case LUA_VTRUE: a[i] = (void*)1; break;
        case LUA_VNUMINT:
            if (g_typed_numbers && e->param[i] == P_FLOATING) { const double d = (double)ivalue(o); memcpy(&a[i], &d, 8); }
            else a[i] = (void*)(intptr_t)ivalue(o);
            break;
        case LUA_VNUMFLT: {
            const double d = fltvalue(o);
            if (g_typed_numbers && e->param[i] == P_INTEGRAL) {
                if (!(d > -9.2e18 && d < 9.2e18)) return -1;
                a[i] = (void*)(intptr_t)(int64_t)d;
            } else memcpy(&a[i], &d, 8);
            break;
        }
        case LUA_VUSERDATA: {
            const Table* mt = mt_of(o);
            if (!mt) return -1;
            if (is_obj_mt(c, mt)) { if (e->param[i] != P_OTHER) return -1; a[i] = pointer_in(o); }   // maybe a boxed number
            else if (mt == c->mt_v3) { const float* v = (const float*)pointer_in(o); vec[i][0] = v[0]; vec[i][1] = v[1]; vec[i][2] = v[2]; vec[i][3] = 0; a[i] = vec[i]; }
            else if (mt == c->mt_v2) { const float* v = (const float*)pointer_in(o); vec[i][0] = v[0]; vec[i][1] = v[1]; vec[i][2] = vec[i][3] = 0; a[i] = vec[i]; }
            else if (mt == c->mt_q || mt == c->mt_v4) a[i] = pointer_in(o);
            else return -1;
            break;
        }
        default: return -1;
        }
    }
    if (e->mode == M_LEARN_VOID) {
        const int r = original(L, orig);
        if (r >= 1 && !lua_isnil(L, -r)) { lua_pushvalue(L, -r); e->void_ref = ref_top(L); }
        e->mode = M_FAST;
        return r;
    }
    InvokeResult ret;
    memset(&ret, 0, 136);
    const auto res = g_sdk->method->invoke((REFrameworkMethodHandle)e->target, self, a, (unsigned)(n * sizeof(void*)), &ret, sizeof(ret));
    if (res == REFRAMEWORK_ERROR_EXCEPTION) return raise(c, L, "lua: error: Invoke threw an exception");
    if (res != REFRAMEWORK_ERROR_NONE) { e->mode = M_ORIGINAL; return -1; }   // refused before the game was called
    c->n_fast++;
    if (e->kind == K_VOID) {
        if (e->void_ref == LUA_NOREF) lua_pushnil(L); else lua_rawgeti(L, LUA_REGISTRYINDEX, e->void_ref);
        return 1;
    }
    push_value(c, L, e->kind, ret.bytes, true);
    if (e->mode != M_VERIFY) return 1;
    // Compare with the original. Only getters get here, so reading twice has no side effect.
    lua_pushvalue(L, UPV(orig));
    for (int i = 1; i <= top; i++) lua_pushvalue(L, i);
    lua_callk(L, top, 1, 0, nullptr);
    count_check(c, e, same_result(c, L, top + 1, top + 2), g_sdk->method->get_name((REFrameworkMethodHandle)e->target));
    return 1;   // the original's result is on top
}

// obj:call("name", ...)                      upvalues: ctx, original
int l_call(lua_State* L) {
    Ctx* c = (Ctx*)lua_touserdata(L, UPV(1));
    if (room(L) && argc(L) >= 2 && ttisstring(arg(L, 2))) {
        if (void* obj = object_arg(c, arg(L, 1))) {
            const void* key = name_key(c, L, 2);
            void* td = key ? type_of(obj) : nullptr;
            bool fresh = false;
            Entry* e = td ? c->methods.find(td, key, fresh) : nullptr;
            if (fresh) {
                anchor(L, 2);
                struct A { Ctx* c; Entry* e; void* td; const char* n; } a = {c, e, td, svalue(arg(L, 2))};
                if (!guarded([](void* p) { auto* q = (A*)p; fill_method(q->c, q->e, g_sdk->type_definition->find_method((REFrameworkTypeDefinitionHandle)q->td, q->n)); }, &a)) e->mode = M_ORIGINAL;
            }
            if (e) { const int r = run_method(c, L, e, obj, 3, 2); if (r >= 0) return r; }
        }
    }
    c->n_orig++;
    return original(L, 2);
}

// method(obj, ...) and method:call(obj, ...)  upvalues: ctx, original
int l_method_call(lua_State* L) {
    Ctx* c = (Ctx*)lua_touserdata(L, UPV(1));
    if (room(L) && argc(L) >= 2 && mt_of(arg(L, 1)) == c->mt_method) {
        void* m = pointer_in(arg(L, 1));
        void* obj = object_arg(c, arg(L, 2));
        if (m && (obj || ttisnil(arg(L, 2)))) {
            bool fresh = false;
            Entry* e = c->by_handle.find(m, nullptr, fresh);
            if (fresh) fill_method(c, e, (REFrameworkMethodHandle)m);
            if (e && (obj || e->is_static)) { const int r = run_method(c, L, e, obj, 3, 2); if (r >= 0) return r; }
        }
    }
    c->n_orig++;
    return original(L, 2);
}

// ---------------------------------------------------------------- reading fields

void fill_field(const Ctx* c, Entry* e, REFrameworkFieldHandle f) {
    e->target = f;
    e->mode = M_ORIGINAL;
    if (!f || g_sdk->field->is_static(f) || g_sdk->field->is_literal(f)) return;
    e->kind = kind_of(g_sdk->field->get_type(f));
    if (e->kind != K_VOID && kind_supported(c, e->kind)) e->mode = M_VERIFY;
}

int run_field(Ctx* c, lua_State* L, Entry* e, void* obj, int orig) {
    if (e->mode == M_ORIGINAL) return -1;
    struct A { void *field, *obj; Kind k; bool found; alignas(16) uint8_t v[16]; } a = {e->target, obj, e->kind, false, {}};
    const bool readable = guarded([](void* p) {
        auto* q = (A*)p;
        const void* d = g_sdk->field->get_data_raw((REFrameworkFieldHandle)q->field, q->obj, false);
        if (!d) return;
        static const uint8_t size[K_COUNT] = {0, 0, 1, 1, 1, 2, 2, 4, 4, 8, 4, 8, 8, 8, 12, 16, 16, 8};
        memcpy(q->v, d, size[q->k]);
        q->found = true;
    }, &a);
    if (!readable || !a.found) return -1;   // the original raises REFramework's own error
    const void* d = a.v;
    const int top = argc(L);
    c->n_fast++;
    push_value(c, L, e->kind, d, false);
    if (e->mode != M_VERIFY) return 1;
    lua_pushvalue(L, UPV(orig));
    for (int i = 1; i <= top; i++) lua_pushvalue(L, i);
    lua_callk(L, top, 1, 0, nullptr);
    count_check(c, e, same_result(c, L, top + 1, top + 2), g_sdk->field->get_name((REFrameworkFieldHandle)e->target));
    return 1;
}

Entry* field_entry(Ctx* c, lua_State* L, void* obj, int name) {
    const void* key = name_key(c, L, name);
    void* td = key ? type_of(obj) : nullptr;
    bool fresh = false;
    Entry* e = td ? c->fields.find(td, key, fresh) : nullptr;
    if (fresh) {
        anchor(L, name);
        struct A { Ctx* c; Entry* e; void* td; const char* n; } a = {c, e, td, svalue(arg(L, name))};
        if (!guarded([](void* p) { auto* q = (A*)p; fill_field(q->c, q->e, g_sdk->type_definition->find_field((REFrameworkTypeDefinitionHandle)q->td, q->n)); }, &a)) e->mode = M_ORIGINAL;
    }
    return e;
}

// obj:get_field("name")                      upvalues: ctx, original
int l_get_field(lua_State* L) {
    Ctx* c = (Ctx*)lua_touserdata(L, UPV(1));
    if (room(L) && argc(L) == 2 && ttisstring(arg(L, 2))) {
        if (void* obj = object_arg(c, arg(L, 1))) {
            Entry* e = field_entry(c, L, obj, 2);
            if (e) { const int r = run_field(c, L, e, obj, 2); if (r >= 0) return r; }
        }
    }
    c->n_orig++;
    return original(L, 2);
}

// field:get_data(obj)                        upvalues: ctx, original
int l_get_data(lua_State* L) {
    Ctx* c = (Ctx*)lua_touserdata(L, UPV(1));
    if (room(L) && argc(L) == 2 && mt_of(arg(L, 1)) == c->mt_field) {
        void* f = pointer_in(arg(L, 1));
        void* obj = object_arg(c, arg(L, 2));
        if (f && obj) {
            bool fresh = false;
            Entry* e = c->by_handle.find(f, nullptr, fresh);
            if (fresh) fill_field(c, e, (REFrameworkFieldHandle)f);
            if (e) { const int r = run_field(c, L, e, obj, 2); if (r >= 0) return r; }
        }
    }
    c->n_orig++;
    return original(L, 2);
}

// ---------------------------------------------------------------- results that never change

// Remembers the answer of a type database lookup. Those are fixed while the game runs. `nil` is not remembered.
int remember(Ctx* c, lua_State* L, void* owner, const void* name, int name_idx, int orig) {
    RefSlot* s = owner && c->n_memo < 6000 ? memo_slot(c, owner, name) : nullptr;
    if (s && s->owner) { lua_rawgeti(L, LUA_REGISTRYINDEX, s->ref); return 1; }
    const int n = argc(L);
    if (s && name_idx) { lua_pushvalue(L, name_idx); lua_insert(L, 1); }   // keep the name for anchoring below
    const int shift = s && name_idx ? 1 : 0;
    lua_pushvalue(L, UPV(orig));
    lua_insert(L, 1 + shift);
    lua_callk(L, n, LUA_MULTRET, 0, nullptr);
    const int r = argc(L) - shift;
    if (s && r == 1 && !lua_isnil(L, -1)) {
        s = memo_slot(c, owner, name);   // the call may have filled the table
        if (!s->owner) {
            if (shift) { lua_pushvalue(L, 1); ref_top(L); }
            lua_pushvalue(L, -1);
            s->ref = ref_top(L);
            s->owner = owner;
            s->name = name;
            c->n_memo++;
        }
    }
    return r;
}

// obj:get_type_definition()                  upvalues: ctx, original
int l_get_type_definition(lua_State* L) {
    Ctx* c = (Ctx*)lua_touserdata(L, UPV(1));
    if (argc(L) == 1 && room(L))
        if (void* obj = object_arg(c, arg(L, 1)))
            return remember(c, L, type_of(obj), c->s_get_type_definition, 0, 2);
    return original(L, 2);
}

// obj:get_address()                          upvalues: ctx, original
int l_get_address(lua_State* L) {
    Ctx* c = (Ctx*)lua_touserdata(L, UPV(1));
    if (argc(L) == 1)
        if (void* obj = object_arg(c, arg(L, 1))) { lua_pushinteger(L, (lua_Integer)(uintptr_t)obj); return 1; }
    return original(L, 2);
}

// type:get_method("name"), type:get_field("name")          upvalues: ctx, original
// The two lookups share a table, so the owner pointer is tagged to keep them apart.
template <int TAG> int l_type_lookup(lua_State* L) {
    Ctx* c = (Ctx*)lua_touserdata(L, UPV(1));
    if (room(L) && argc(L) == 2 && mt_of(arg(L, 1)) == c->mt_type && ttisstring(arg(L, 2))) {
        char* td = (char*)pointer_in(arg(L, 1));
        const void* key = name_key(c, L, 2);
        if (td && key) return remember(c, L, td + TAG, key, 2, 2);
    }
    return original(L, 2);
}

// Getters without arguments on type, method and field definitions: get_full_name, get_name, get_type, get_return_type.
template <int TAG> int l_static_getter(lua_State* L) {
    Ctx* c = (Ctx*)lua_touserdata(L, UPV(1));
    if (argc(L) == 1 && room(L)) {
        const Table* mt = mt_of(arg(L, 1));
        if (mt && (mt == c->mt_type || mt == c->mt_method || mt == c->mt_field)) {
            char* p = (char*)pointer_in(arg(L, 1));
            if (p) return remember(c, L, p, (const char*)c + TAG, 0, 2);
        }
    }
    return original(L, 2);
}

// sdk.find_type_definition("name")           upvalues: ctx, original
int l_find_type(lua_State* L) {
    Ctx* c = (Ctx*)lua_touserdata(L, UPV(1));
    if (room(L) && argc(L) == 1 && ttisstring(arg(L, 1)))
        if (const void* key = name_key(c, L, 1)) return remember(c, L, c, key, 1, 2);
    return original(L, 2);
}

// ---------------------------------------------------------------- __index

// obj.name for managed objects.
// upvalues: ctx, original __index, then the replacements for call, get_address, get_field, get_type_definition
int l_object_index(lua_State* L) {
    Ctx* c = (Ctx*)lua_touserdata(L, UPV(1));
    if (room(L) && argc(L) == 2 && ttisstring(arg(L, 2))) {   // room() may move the stack, so it comes first
        const TString* s = tsvalue(arg(L, 2));
        if (s == c->s_call) { lua_pushvalue(L, UPV(3)); return 1; }
        if (s == c->s_get_address) { lua_pushvalue(L, UPV(4)); return 1; }
        if (s == c->s_get_field) { lua_pushvalue(L, UPV(5)); return 1; }
        if (s == c->s_get_type_definition) { lua_pushvalue(L, UPV(6)); return 1; }
        if (void* obj = object_arg(c, arg(L, 1))) {
            // obj.field: the comparison with the original also covers names that are really functions of the wrapper.
            Entry* e = field_entry(c, L, obj, 2);
            if (e && e->mode != M_ORIGINAL && !e->index_ok) {   // get_field may have verified the entry, that says nothing about obj.name
                const int r = original(L, 2);
                e->index_ok = true;
                e->index_hidden = r >= 1 && (lua_isfunction(L, -r) || (c->mt_method && mt_of(s2v(L->top - r)) == c->mt_method));
                return r;
            }
            if (e && e->mode != M_ORIGINAL && !e->index_hidden) { const int r = run_field(c, L, e, obj, 2); if (r >= 0) return r; }
            // obj.method: remember the method definition, it never changes for a type.
            if (e) {
                RefSlot* m = memo_slot(c, (char*)e->owner + 3, e->name);
                if (m->owner) { lua_rawgeti(L, LUA_REGISTRYINDEX, m->ref); return 1; }
                void* owner = (char*)e->owner + 3;
                const void* name = e->name;
                const int r = original(L, 2);
                if (r == 1 && mt_of(s2v(L->top - 1)) == c->mt_method && c->mt_method && c->n_memo < 6000) {
                    m = memo_slot(c, owner, name);
                    if (!m->owner) { lua_pushvalue(L, -1); m->ref = ref_top(L); m->owner = owner; m->name = name; c->n_memo++; }
                }
                return r;
            }
        }
    }
    return original(L, 2);
}

// __index for wrappers of definitions: hands out a few replaced functions, everything else is the original.
// upvalues: ctx, original __index, count, then pairs of (name, replacement)
int l_definition_index(lua_State* L) {
    const TValue* k = arg(L, 2);
    if (argc(L) == 2 && ttisstring(k)) {
        const TString* s = tsvalue(k);
        const CClosure* f = clCvalue(s2v(L->ci->func));
        const int n = (int)ivalue(&f->upvalue[2]);
        for (int i = 0; i < n; i++)
            if (tsvalue(&f->upvalue[3 + i * 2]) == s) { lua_pushvalue(L, UPV(5 + i * 2)); return 1; }
    }
    return original(L, 2);
}

// v.x, v.y, ...                              upvalues: ctx, original __index
template <int N> int l_vector_index(lua_State* L) {
    const TValue* k = arg(L, 2);
    if (ttisshrstring(k) && tsvalue(k)->shrlen == 1 && ttisfulluserdata(arg(L, 1))) {
        const char ch = *svalue(k);
        const int i = ch == 'w' ? 3 : ch >= 'x' && ch <= 'z' ? ch - 'x' : N;
        if (i < N) { lua_pushnumber(L, ((const float*)pointer_in(arg(L, 1)))[i]); return 1; }
    }
    return original(L, 2);
}
int l_quat_index(lua_State* L) {
    const TValue* k = arg(L, 2);
    if (ttisshrstring(k) && tsvalue(k)->shrlen == 1 && ttisfulluserdata(arg(L, 1))) {
        const Ctx* c = (Ctx*)lua_touserdata(L, UPV(1));
        const char ch = *svalue(k);
        const int i = ch == 'w' ? 0 : ch - 'x' + 1;
        if (i >= 0 && i < 4) { lua_pushnumber(L, ((const float*)pointer_in(arg(L, 1)))[c->q_off[i]]); return 1; }
    }
    return original(L, 2);
}

// Vector3f.new(x, y, z) and friends          upvalues: ctx, original
template <int N, bool QUAT> int l_vector_new(lua_State* L) {
    if (argc(L) == N) {
        float v[4];
        int i = 0;
        for (; i < N; i++) {
            const TValue* o = arg(L, i + 1);
            if (ttisfloat(o)) v[i] = (float)fltvalue(o);
            else if (ttisinteger(o)) v[i] = (float)(double)ivalue(o);   // through double, like the original
            else break;
        }
        if (i == N) {
            Ctx* c = (Ctx*)lua_touserdata(L, UPV(1));
            if (QUAT) { float q[4]; for (int j = 0; j < 4; j++) q[c->q_off[j]] = v[j]; push_floats(c, L, c->t_q, q, 4); }
            else push_floats(c, L, N == 2 ? c->t_v2 : N == 3 ? c->t_v3 : c->t_v4, v, N);
            return 1;
        }
    }
    return original(L, 2);
}

// tostring(integer)                          upvalues: ctx, original
int l_tostring(lua_State* L) {
    if (argc(L) == 1 && ttisinteger(arg(L, 1))) {
        const lua_Integer v = ivalue(arg(L, 1));
        char b[24];
        char* p = b + sizeof(b);
        uint64_t u = v < 0 ? 0 - (uint64_t)v : (uint64_t)v;
        do { *--p = (char)('0' + u % 10); u /= 10; } while (u);
        if (v < 0) *--p = '-';
        NO_GC(L, lua_pushlstring(L, p, (size_t)(b + sizeof(b) - p)));
        relieve((Ctx*)lua_touserdata(L, UPV(1)), L);
        return 1;
    }
    return original(L, 2);
}

// ---------------------------------------------------------------- installing

// Remembers a replaced table entry so the boost can be switched off and on again.
// Stack: table, key, replacement -> table
void add_patch(Ctx* c, lua_State* L) {
    const int t = lua_gettop(L) - 2;
    if (c->n_patch >= 96) { lua_settop(L, t); return; }
    Patch& p = c->patch[c->n_patch++];
    lua_pushvalue(L, t); p.table_ref = ref_top(L);
    lua_pushvalue(L, t + 1); p.key_ref = ref_top(L);
    lua_pushvalue(L, t + 1); lua_rawget(L, t);
    p.orig_ref = lua_isnil(L, -1) ? LUA_NOREF : 0;
    if (p.orig_ref == LUA_NOREF) lua_pop(L, 1); else p.orig_ref = ref_top(L);
    lua_pushvalue(L, t + 2); p.new_ref = ref_top(L);
    if (c->on) lua_rawset(L, t); else lua_pop(L, 2);
}

void set_enabled(Ctx* c, lua_State* L, bool on) {
    if (c->on == on) return;
    c->on = on;
    for (int i = 0; i < c->n_patch; i++) {
        const Patch& p = c->patch[i];
        lua_rawgeti(L, LUA_REGISTRYINDEX, p.table_ref);
        lua_rawgeti(L, LUA_REGISTRYINDEX, p.key_ref);
        const int r = on ? p.new_ref : p.orig_ref, now = on ? p.orig_ref : p.new_ref;
        lua_pushvalue(L, -1);
        lua_rawget(L, -3);
        if (now == LUA_NOREF) lua_pushnil(L); else lua_rawgeti(L, LUA_REGISTRYINDEX, now);
        const bool ours = lua_rawequal(L, -1, -2);   // a mod may have put its own function here since. Leave that alone.
        lua_pop(L, 2);
        if (!ours) { lua_pop(L, 2); continue; }
        if (r == LUA_NOREF) lua_pushnil(L); else lua_rawgeti(L, LUA_REGISTRYINDEX, r);
        lua_rawset(L, -3);
        lua_pop(L, 1);
    }
}

// Pushes a closure over (ctx, value on top of the stack), replacing that value.
void wrap(Ctx* c, lua_State* L, lua_CFunction f) {
    lua_pushlightuserdata(L, c);
    lua_insert(L, -2);
    NO_GC(L, lua_pushcclosure(L, f, 2));
}

// Asks the original __index at `idx_index` for `obj[name]`. Pushes the answer.
// sol2 uses a function when the type has variables or its own index function, otherwise a plain table of functions.
void ask_index(lua_State* L, int idx_index, int obj, const char* name) {
    if (lua_istable(L, idx_index)) {
        NO_GC(L, lua_pushstring(L, name));
        lua_rawget(L, idx_index);
        return;
    }
    lua_pushvalue(L, idx_index);
    lua_pushvalue(L, obj);
    NO_GC(L, lua_pushstring(L, name));
    lua_callk(L, 2, 1, 0, nullptr);
}

const TString* intern(lua_State* L, const char* s) {
    lua_pushstring(L, s);
    const TString* t = tsvalue(s2v(L->top - 1));
    ref_top(L);
    return t;
}

// Called with a fresh wrapper on top of the stack. Replaces __index on its metatable when it is a kind not seen before.
void learn_wrapper(Ctx* c, lua_State* L) {
    const TValue* o = s2v(L->top - 1);
    const Table* mt = mt_of(o);
    if (!mt) return;
    for (int i = 0; i < c->n_seen; i++) if (c->mt_seen[i] == mt) return;
    if (c->n_seen >= 64 || c->n_obj >= 8) return;
    const int obj = lua_gettop(L);
    if (!lua_checkstack(L, 20)) return;
    c->mt_seen[c->n_seen++] = mt;
    lua_getmetatable(L, obj);
    const int m = obj + 1;
    lua_pushvalue(L, m); ref_top(L);   // keep the metatable's address valid
    void* p = pointer_in(o);
    NO_GC(L, lua_pushliteral(L, "__index"));
    lua_rawget(L, m);
    const int ix = m + 1;
    bool ok = p && lua_iscfunction(L, ix) && g_sdk->managed_object->is_managed_object(p)
        && g_sdk->managed_object->get_vm_obj_type((REFrameworkManagedObjectHandle)p) != REFRAMEWORK_VM_OBJ_TYPE_ARRAY;
    if (ok) {   // the wrapper has to hold the object's address where we expect it
        ask_index(L, ix, obj, "get_address");
        ok = lua_iscfunction(L, -1);
        if (ok) {
            lua_pushvalue(L, obj);
            lua_callk(L, 1, 1, 0, nullptr);
            ok = lua_isinteger(L, -1) && lua_tointeger(L, -1) == (lua_Integer)(uintptr_t)p;
        }
        lua_settop(L, ix);
    }
    if (ok) {
        lua_pushvalue(L, m);
        NO_GC(L, lua_pushliteral(L, "__index"));
        lua_pushlightuserdata(L, c);
        lua_pushvalue(L, ix);
        static const struct { const char* name; lua_CFunction f; } fn[] = {
            {"call", l_call}, {"get_address", l_get_address}, {"get_field", l_get_field}, {"get_type_definition", l_get_type_definition}};
        for (const auto& f : fn) {
            ask_index(L, ix, obj, f.name);
            if (!lua_iscfunction(L, -1)) { ok = false; break; }
            wrap(c, L, f.f);
        }
        if (ok) {
            NO_GC(L, lua_pushcclosure(L, l_object_index, 6));
            c->mt_obj[c->n_obj++] = mt;
            add_patch(c, L);
        }
    }
    lua_settop(L, obj);
}

// Replaces functions of a definition wrapper (type, method, field) found on top of the stack.
struct Repl { const char* name; lua_CFunction f; };
bool patch_definition(Ctx* c, lua_State* L, const Repl* r, int n, lua_CFunction call) {
    const int obj = lua_gettop(L);
    if (!lua_getmetatable(L, obj)) return false;
    const int m = obj + 1;
    lua_pushliteral(L, "__index");
    lua_rawget(L, m);
    const int ix = m + 1;
    bool ok = lua_iscfunction(L, ix) || lua_istable(L, ix);
    for (int i = 0; i < n && ok; i++) {   // all of them have to be there before anything is replaced
        ask_index(L, ix, obj, r[i].name);
        ok = lua_iscfunction(L, -1);
        lua_settop(L, ix);
    }
    if (ok && lua_istable(L, ix)) {
        for (int i = 0; i < n; i++) {
            lua_pushvalue(L, ix);
            lua_pushstring(L, r[i].name);
            ask_index(L, ix, obj, r[i].name);
            wrap(c, L, r[i].f);
            add_patch(c, L);
            lua_settop(L, ix);
        }
    } else if (ok) {
        lua_pushvalue(L, m);
        lua_pushliteral(L, "__index");
        lua_pushlightuserdata(L, c);
        lua_pushvalue(L, ix);
        lua_pushinteger(L, n);
        for (int i = 0; i < n; i++) {
            lua_pushstring(L, r[i].name);
            ask_index(L, ix, obj, r[i].name);
            wrap(c, L, r[i].f);
        }
        lua_pushcclosure(L, l_definition_index, 3 + 2 * n);
        add_patch(c, L);
        lua_settop(L, ix);
    }
    if (ok && call) {
        lua_pushvalue(L, m);
        lua_pushliteral(L, "__call");
        lua_pushvalue(L, -1);
        lua_rawget(L, m);
        if (lua_iscfunction(L, -1)) { wrap(c, L, call); add_patch(c, L); }
    }
    lua_settop(L, obj);
    return ok;
}

// Learns the metatable and layout of Vector2f, Vector3f, Vector4f or Quaternion, checks them, and replaces __index and new.
void patch_vector(Ctx* c, lua_State* L, const char* global, int n, bool quat, const Table** mt_out, Table** t_out, lua_CFunction index, lua_CFunction make) {
    const int base = lua_gettop(L);
    lua_getglobal(L, global);
    if (lua_istable(L, -1) || lua_isuserdata(L, -1)) {
        const int g = base + 1;
        lua_getfield(L, g, "new");
        const int mk = base + 2;
        if (lua_iscfunction(L, mk)) {
            lua_pushvalue(L, mk);
            for (int i = 0; i < n; i++) lua_pushnumber(L, i + 1.5);
            lua_callk(L, n, 1, 0, nullptr);
            const int v = base + 3;
            const Table* mt = mt_of(s2v(L->top - 1));
            const char* mem = mt ? (const char*)lua_touserdata(L, v) : nullptr;
            const float* d = mem ? *(const float* const*)mem : nullptr;
            bool ok = mt && (const char*)d > mem && (const char*)d + n * 4 <= mem + lua_rawlen(L, v);   // value stored inline, pointer first
            for (int i = 0; ok && i < n; i++) {   // find where each component is stored
                int at = -1;
                for (int j = 0; j < n; j++) if (d[j] == i + 1.5f) at = j;
                if (quat) c->q_off[i] = at; else ok = at == i;
                if (at < 0) ok = false;
            }
            if (ok) {
                lua_getmetatable(L, v);
                lua_pushvalue(L, -1); ref_top(L);
                lua_pushliteral(L, "__index");
                lua_pushvalue(L, -1);
                lua_rawget(L, base + 4);
                if (lua_iscfunction(L, -1)) {
                    *mt_out = mt;
                    *t_out = (Table*)mt;
                    wrap(c, L, index);
                    add_patch(c, L);
                    if (lua_istable(L, g)) {
                        lua_settop(L, mk);
                        lua_pushvalue(L, g);
                        lua_pushliteral(L, "new");
                        lua_pushvalue(L, mk);
                        wrap(c, L, make);
                        add_patch(c, L);
                    }
                }
            }
            if (!*mt_out) logf("%s is stored differently than expected, left alone", global);
        }
    }
    lua_settop(L, base);
}

// ---------------------------------------------------------------- Lua side: timing and the settings panel

int l_enter(lua_State* L) {   // enter(id)
    Ctx* c = (Ctx*)lua_touserdata(L, UPV(1));
    if (c->depth < 64) c->stack[c->depth] = {(int)lua_tointeger(L, 1), qpc(), 0};
    c->depth++;
    return 0;
}
int l_leave(lua_State* L) {   // leave(id, ...) returns ...
    Ctx* c = (Ctx*)lua_touserdata(L, UPV(1));
    const int id = (int)lua_tointeger(L, 1);
    const int64_t now = qpc();
    // A callback that raised an error never left. Drop such entries.
    while (c->depth > 0 && (c->depth > 64 || c->stack[c->depth - 1].id != id)) c->depth--;
    if (c->depth > 0) {
        auto& s = c->stack[--c->depth];
        const int64_t total = now - s.start;
        c->timer[id].ms += (double)(total - s.child) * 1000.0 / qpf();
        c->timer[id].calls++;
        if (c->depth > 0 && c->depth <= 64) c->stack[c->depth - 1].child += total;
    }
    return lua_gettop(L) - 1;
}
int l_new_timer(lua_State* L) {   // new_timer(name) -> id
    Ctx* c = (Ctx*)lua_touserdata(L, UPV(1));
    const char* n = lua_tostring(L, 1);
    for (int i = 0; i < c->n_timer; i++) if (!strcmp(c->timer[i].name, n ? n : "?")) { lua_pushinteger(L, i); return 1; }
    const int i = c->n_timer < 511 ? c->n_timer++ : 511;
    snprintf(c->timer[i].name, sizeof(c->timer[i].name), "%s", n ? n : "?");
    lua_pushinteger(L, i);
    return 1;
}
int l_timers_(lua_State* L) {   // timers(reset) -> {{name, ms, calls}, ...}
    Ctx* c = (Ctx*)lua_touserdata(L, UPV(1));
    const bool reset = lua_toboolean(L, 1);
    lua_createtable(L, c->n_timer, 0);
    for (int i = 0; i < c->n_timer; i++) {
        lua_createtable(L, 0, 3);
        lua_pushstring(L, c->timer[i].name); lua_setfield(L, -2, "name");
        lua_pushnumber(L, c->timer[i].ms); lua_setfield(L, -2, "ms");
        lua_pushinteger(L, (lua_Integer)c->timer[i].calls); lua_setfield(L, -2, "calls");
        lua_rawseti(L, -2, i + 1);
        if (reset) { c->timer[i].ms = 0; c->timer[i].calls = 0; }
    }
    return 1;
}
int l_set(lua_State* L) {   // set(on)
    Ctx* c = (Ctx*)lua_touserdata(L, UPV(1));
    if (!c->broken) set_enabled(c, L, lua_toboolean(L, 1));
    return 0;
}
int l_stats_(lua_State* L) {
    Ctx* c = (Ctx*)lua_touserdata(L, UPV(1));
    int fast = 0, orig = 0, wait = 0;
    auto scan = [&](const Entry* e, unsigned n) { for (unsigned i = 0; i < n; i++) if (e[i].owner && e[i].target) (e[i].mode == M_FAST ? fast : e[i].mode == M_ORIGINAL ? orig : wait)++; };
    scan(c->methods.e, 8192); scan(c->fields.e, 4096); scan(c->by_handle.e, 2048);
    lua_createtable(L, 0, 8);
    auto put = [&](const char* k, lua_Integer v) { lua_pushinteger(L, v); lua_setfield(L, -2, k); };
    put("fast_calls", (lua_Integer)c->n_fast); put("original_calls", (lua_Integer)c->n_orig); put("mismatches", (lua_Integer)c->n_mismatch);
    put("fast_entries", fast); put("original_entries", orig); put("checking_entries", wait); put("wrapper_kinds", c->n_obj); put("frame", g_frame);
    lua_pushboolean(L, c->on); lua_setfield(L, -2, "on");
    return 1;
}

// The panel reads these while the game runs, so they must not start a collection either (rule 2). Nothing in them calls Lua.
int l_timers(lua_State* L) { int r; NO_GC(L, r = l_timers_(L)); return r; }
int l_stats(lua_State* L) { int r; NO_GC(L, r = l_stats_(L)); return r; }

const char* PANEL =
#include "panel.inc"
;

// Everything here runs under REFramework's pcall, so a failure leaves REFramework as it was.
int l_install(lua_State* L) {
    Ctx* c = (Ctx*)lua_touserdata(L, 1);
    lua_settop(L, 0);
    lua_checkstack(L, 60);

    // The two copies of Lua have to agree on how strings are stored. REFramework made this string, we look it up.
    lua_getglobal(L, "sdk");
    if (!lua_istable(L, 1)) { logf("sdk table not found"); return 0; }
    lua_getglobal(L, "load");
    lua_pushliteral(L, "return 'lua_boost_probe'");
    lua_callk(L, 1, 1, 0, nullptr);
    lua_rawgeti(L, LUA_REGISTRYINDEX, c->r_pcall);
    lua_insert(L, -2);
    lua_callk(L, 1, 2, 0, nullptr);
    lua_pushliteral(L, "lua_boost_probe");
    if (lua_topointer(L, 1) == nullptr || !lua_isstring(L, -2) || tsvalue(s2v(L->top - 1)) != tsvalue(s2v(L->top - 2))) { logf("REFramework uses a different Lua build"); return 0; }
    lua_settop(L, 1);

    lua_getfield(L, 1, "to_managed_object");
    if (!lua_iscfunction(L, -1)) { logf("sdk.to_managed_object not found"); return 0; }
    c->r_tomo = ref_top(L);
    lua_getglobal(L, "_sol_lua_push_objects");
    if (lua_istable(L, -1)) { c->objs = (Table*)lua_topointer(L, -1); ref_top(L); } else lua_pop(L, 1);

    c->s_call = intern(L, "call"); c->s_get_field = intern(L, "get_field"); c->s_get_address = intern(L, "get_address");
    c->s_get_type_definition = intern(L, "get_type_definition");

    c->on = true;
    // Wrappers of managed objects. Any object will do, the type object of a basic type always exists.
    lua_getfield(L, 1, "typeof");
    if (lua_iscfunction(L, -1)) {
        lua_pushliteral(L, "System.String");
        lua_callk(L, 1, 1, 0, nullptr);
        learn_wrapper(c, L);
    }
    lua_pushboolean(L, 1);
    return 1;
}

int l_install_vectors(lua_State* L) {
    Ctx* c = (Ctx*)lua_touserdata(L, 1);
    lua_checkstack(L, 60);
    patch_vector(c, L, "Vector2f", 2, false, &c->mt_v2, &c->t_v2, l_vector_index<2>, l_vector_new<2, false>);
    patch_vector(c, L, "Vector3f", 3, false, &c->mt_v3, &c->t_v3, l_vector_index<3>, l_vector_new<3, false>);
    patch_vector(c, L, "Vector4f", 4, false, &c->mt_v4, &c->t_v4, l_vector_index<4>, l_vector_new<4, false>);
    patch_vector(c, L, "Quaternion", 4, true, &c->mt_q, &c->t_q, l_quat_index, l_vector_new<4, true>);
    return 0;
}

int l_install_strings(lua_State* L) {
    Ctx* c = (Ctx*)lua_touserdata(L, 1);
    lua_checkstack(L, 60);
    lua_settop(L, 0);
    lua_getglobal(L, "sdk");

    // Where does a System.String keep its text? Make one and look.
    lua_getfield(L, 1, "create_managed_string");
    if (lua_iscfunction(L, -1)) {
        lua_pushliteral(L, "LuaBoostProbe");
        lua_callk(L, 1, 1, 0, nullptr);
        if (mt_of(s2v(L->top - 1))) {
            static const uint16_t want[] = {'L','u','a','B','o','o','s','t','P','r','o','b','e',0};
            const char* p = (const char*)pointer_in(s2v(L->top - 1));
            if (p && g_sdk->managed_object->is_managed_object((void*)p))
                for (int o = 8; o <= 48; o += 2) if (!memcmp(p + o, want, sizeof(want))) { c->str_data = o; break; }
            learn_wrapper(c, L);
        }
    }
    return 0;
}

int l_install_definitions(lua_State* L) {
    Ctx* c = (Ctx*)lua_touserdata(L, 1);
    lua_checkstack(L, 60);
    lua_settop(L, 0);
    lua_getglobal(L, "sdk");
    // Wrappers of type, method and field definitions.
    lua_getfield(L, 1, "find_type_definition");
    if (lua_iscfunction(L, -1)) {
        lua_pushvalue(L, -1);
        lua_pushliteral(L, "System.String");
        lua_callk(L, 1, 1, 0, nullptr);
        const int td = lua_gettop(L);
        if (const Table* mt = mt_of(s2v(L->top - 1))) {
            const auto real = g_sdk->tdb->find_type(g_sdk->functions->get_tdb(), "System.String");
            if (pointer_in(s2v(L->top - 1)) == (void*)real && real) {
                auto def = [&](const char* getter, const char* name, const Table** out, void* expect, const Repl* r, int n, lua_CFunction call) {
                    luaL_getmetafield(L, td, "__index");
                    ask_index(L, lua_gettop(L), td, getter);
                    if (lua_iscfunction(L, -1)) {
                        lua_pushvalue(L, td);
                        lua_pushstring(L, name);
                        lua_callk(L, 2, 1, 0, nullptr);
                        const Table* t = mt_of(s2v(L->top - 1));
                        if (t && expect && pointer_in(s2v(L->top - 1)) == expect) { *out = t; if (!patch_definition(c, L, r, n, call)) *out = nullptr; }
                    }
                    lua_settop(L, td);
                };
                static const Repl rm[] = {{"call", l_method_call}, {"get_name", l_static_getter<1>}, {"get_return_type", l_static_getter<2>}};
                static const Repl rf[] = {{"get_data", l_get_data}, {"get_name", l_static_getter<3>}, {"get_type", l_static_getter<4>}};
                static const Repl rt[] = {{"get_method", l_type_lookup<1>}, {"get_field", l_type_lookup<2>}, {"get_full_name", l_static_getter<5>}, {"get_name", l_static_getter<6>}};
                def("get_method", "get_Length", &c->mt_method, g_sdk->type_definition->find_method(real, "get_Length"), rm, 3, l_method_call);
                REFrameworkFieldHandle f0 = nullptr;
                REFrameworkFieldHandle fs[64] = {};
                unsigned int nf = 0;
                if (g_sdk->type_definition->get_num_fields(real) <= 64 && g_sdk->type_definition->get_fields(real, fs, sizeof(fs), &nf) == REFRAMEWORK_ERROR_NONE && nf) f0 = fs[0];
                if (f0) def("get_field", g_sdk->field->get_name(f0), &c->mt_field, g_sdk->type_definition->find_field(real, g_sdk->field->get_name(f0)), rf, 3, nullptr);
                c->mt_type = mt;
                lua_pushvalue(L, td);
                if (!patch_definition(c, L, rt, 4, nullptr)) c->mt_type = nullptr;
                lua_settop(L, td);
                lua_pushvalue(L, 1);
                lua_pushliteral(L, "find_type_definition");
                lua_pushvalue(L, 2);
                wrap(c, L, l_find_type);
                add_patch(c, L);
            }
        }
    }
    return 0;
}

int l_install_tostring(lua_State* L) {
    Ctx* c = (Ctx*)lua_touserdata(L, 1);
    lua_settop(L, 0);
    lua_rawgeti(L, LUA_REGISTRYINDEX, LUA_RIDX_GLOBALS);
    lua_pushliteral(L, "tostring");
    lua_getglobal(L, "tostring");
    if (lua_iscfunction(L, -1)) { wrap(c, L, l_tostring); add_patch(c, L); }
    return 0;
}

int l_panel(lua_State* L) {
    Ctx* c = (Ctx*)lua_touserdata(L, 1);
    lua_getglobal(L, "load");
    lua_pushstring(L, PANEL);
    lua_pushliteral(L, "=LuaBoost");
    lua_callk(L, 2, 2, 0, nullptr);
    if (!lua_isfunction(L, -2)) { logf("panel: %s", lua_tostring(L, -1)); return 0; }
    lua_pop(L, 1);
    lua_createtable(L, 0, 8);
    static const struct { const char* n; lua_CFunction f; } fn[] = {{"enter", l_enter}, {"leave", l_leave}, {"new_timer", l_new_timer}, {"timers", l_timers}, {"set", l_set}, {"stats", l_stats}};
    for (const auto& f : fn) { lua_pushlightuserdata(L, c); lua_pushcclosure(L, f.f, 1); lua_setfield(L, -2, f.n); }
    lua_pushstring(L, VERSION); lua_setfield(L, -2, "version");
    lua_pushboolean(L, !c->broken); lua_setfield(L, -2, "active");
    lua_rawgeti(L, LUA_REGISTRYINDEX, c->r_pcall);   // rule 2: Lua code runs in REFramework's copy
    lua_insert(L, -3);
    lua_callk(L, 2, 2, 0, nullptr);
    if (!lua_toboolean(L, -2)) logf("panel: %s", lua_tostring(L, -1));
    return 0;
}

// Runs one of our C functions under REFramework's pcall. Returns true when it returned a true value.
bool protected_run(Ctx* c, lua_State* L, lua_CFunction f, const char* what) {
    const int top = lua_gettop(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, c->r_pcall);
    lua_pushcclosure(L, f, 0);
    lua_pushlightuserdata(L, c);
    lua_callk(L, 2, 2, 0, nullptr);
    const bool ran = lua_toboolean(L, -2);
    if (!ran) logf("%s failed: %s", what, lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "?");
    const bool ok = ran && lua_toboolean(L, -1);
    lua_settop(L, top);
    return ok;
}

struct State { lua_State* L; Ctx* c; };
State g_states[16];

void on_state_created(lua_State* L) {
    if (!L || lua_version(L) != LUA_VERSION_NUM) { logf("unexpected Lua version, not active"); return; }
    State* slot = nullptr;
    for (auto& s : g_states) if (!s.L) { slot = &s; break; }
    if (!slot) return;
    Ctx* c = (Ctx*)calloc(1, sizeof(Ctx));
    if (!c) return;
    c->main = L;
    const int top = lua_gettop(L);
    lua_getglobal(L, "error");
    const bool have_error = lua_iscfunction(L, -1);
    c->r_error = ref_top(L);
    lua_getglobal(L, "pcall");
    const bool have_pcall = lua_iscfunction(L, -1);
    c->r_pcall = ref_top(L);
    lua_getglobal(L, "collectgarbage");
    if (lua_iscfunction(L, -1)) { c->r_gc = ref_top(L); lua_pushliteral(L, "step"); c->r_step = ref_top(L); } else lua_pop(L, 1);
    if (!have_error || !have_pcall) { logf("basic Lua functions missing, not active"); lua_settop(L, top); free(c); return; }
    *slot = {L, c};
    // Vectors and strings first: what a getter may return decides whether it can use the fast path.
    if (protected_run(c, L, l_install, "install")) {
        protected_run(c, L, l_install_vectors, "vectors");
        protected_run(c, L, l_install_strings, "strings");
        protected_run(c, L, l_install_definitions, "definitions");
        protected_run(c, L, l_install_tostring, "tostring");
    }
    if (!c->n_obj) {   // without object wrappers there is nothing to gain
        set_enabled(c, L, false);   // puts back everything replaced so far
        c->broken = true;
    }
    protected_run(c, L, l_panel, "panel");
    logf("version %s %s: object wrappers %d, vectors %s, strings %s, definitions %s, plugin API %d.%d", VERSION, c->broken ? "NOT ACTIVE" : "active",
        c->n_obj, c->mt_v3 && c->mt_q ? "ok" : "off", c->str_data ? "ok" : "off", c->mt_method && c->mt_type ? "ok" : "off", g_param->version->major, g_param->version->minor);
}

void on_state_destroyed(lua_State* L) {
    // The state is closed after this and may still call our functions from finalizers, so its context is kept until some
    // more states have come and gone.
    static Ctx* retired[16];   // as many as g_states, so a batch of states that is reported first and closed later is safe
    static unsigned next = 0;
    for (auto& s : g_states) if (s.L == L) { free(retired[next & 15]); retired[next++ & 15] = s.c; s = {}; }
}

void on_present() { g_frame = g_frame + 1; }

}  // namespace

extern "C" BOOST_EXPORT void reframework_plugin_required_version(REFrameworkPluginVersion* v) {
    // Oldest plugin API this was checked against. The header in third_party is newer, but only adds functions at the end.
    v->major = 1;
    v->minor = 15;
    v->patch = 0;
    v->game_name = "DD2";
}

extern "C" BOOST_EXPORT bool reframework_plugin_initialize(const REFrameworkPluginInitializeParam* p) {
    if (!p || !p->functions || !p->sdk || !p->version || p->version->major != 1) return false;
    g_param = p;
    g_sdk = p->sdk;
    g_typed_numbers = p->version->major > 1 || p->version->minor >= 16;
    p->functions->on_present(on_present);
    p->functions->on_lua_state_destroyed(on_state_destroyed);
    p->functions->on_lua_state_created(on_state_created);
    return true;
}
