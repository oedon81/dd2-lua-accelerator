#pragma once
// FastLua 5.4.3 VM + optional x86-64 JIT core wired to the real REFramework C plugin API.
// Generated from town.cpp with all fake engine code removed and all static-Lua ABI rules enforced.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdarg>
#include <climits>
#include <ctime>
#include <algorithm>
#include <array>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <chrono>
#include <functional>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
static inline const void* fl_memmem(const void* haystack, size_t hlen, const void* needle, size_t nlen) {
  if (nlen == 0) return haystack;
  if (nlen > hlen) return nullptr;
  const uint8_t* h = (const uint8_t*)haystack;
  const uint8_t* n = (const uint8_t*)needle;
  uint8_t first = n[0];
  size_t lim = hlen - nlen + 1;
  for (size_t i = 0; i < lim; i++) {
    if (h[i] == first && memcmp(h + i, n, nlen) == 0) return h + i;
  }
  return nullptr;
}
#define memmem fl_memmem
static inline struct tm* gmtime_r(const time_t* t, struct tm* out) {
  return gmtime_s(out, t) == 0 ? out : nullptr;
}
static inline struct tm* localtime_r(const time_t* t, struct tm* out) {
  return localtime_s(out, t) == 0 ? out : nullptr;
}
#else
#include <sys/mman.h>
#endif

#include "rf_bridge.hpp"

#ifdef _WIN32
static inline void* vm_alloc_pages(size_t sz) { return VirtualAlloc(nullptr, sz, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); }
static inline void vm_free_pages(void* p, size_t) { if (p) VirtualFree(p, 0, MEM_RELEASE); }
static inline void* jit_alloc_exec(size_t sz) { return VirtualAlloc(nullptr, sz, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); }
static inline void jit_free_exec(void* p, size_t) { if (p) VirtualFree(p, 0, MEM_RELEASE); }
#else
static inline void* vm_alloc_pages(size_t sz) {
  void* p = mmap(nullptr, sz, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  return p == MAP_FAILED ? nullptr : p;
}
static inline void vm_free_pages(void* p, size_t sz) { if (p) munmap(p, sz); }
static inline void* jit_alloc_exec(size_t sz) {
  void* p = mmap(nullptr, sz, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  return p == MAP_FAILED ? nullptr : p;
}
static inline void jit_free_exec(void* p, size_t sz) { if (p) munmap(p, sz); }
#endif

namespace FastLua {
using Val = uint64_t;
static constexpr Val QNAN         = 0xFFF8000000000000ULL;
static constexpr Val TAG_MASK     = 0xFFFF000000000000ULL;
static constexpr Val PAYLOAD_MASK = 0x0000FFFFFFFFFFFFULL;
static constexpr Val V_NIL        = 0xFFF8000000000000ULL;
static constexpr Val V_FALSE      = 0xFFF8000000000001ULL;
static constexpr Val V_TRUE       = 0xFFF8000000000002ULL;
static constexpr Val V_DEADKEY    = 0xFFF8000000000003ULL;
static constexpr Val TAG_INT      = 0xFFF9000000000000ULL;
static constexpr Val TAG_STR      = 0xFFFA000000000000ULL;
static constexpr Val TAG_TAB      = 0xFFFB000000000000ULL;
static constexpr Val TAG_CLOS     = 0xFFFC000000000000ULL;
static constexpr Val TAG_CFN      = 0xFFFD000000000000ULL;
static constexpr Val TAG_OBJ      = 0xFFFE000000000000ULL;
static constexpr Val TAG_BOX      = 0xFFFF000000000000ULL;

enum GCKind : uint8_t {
  GC_TAB=1, GC_CLOS=2, GC_UPVAL=3,
  BOX_VEC3=4, BOX_VEC4=5, BOX_QUAT=6, BOX_MAT4=7,
  BOX_TYPE=8, BOX_METHOD=9, BOX_FIELD=10, BOX_BIGINT=11, BOX_HOST=12, BOX_BOUND=13,
  GC_OBJ=14, GC_THREAD=15, BOX_COWRAP=16, GC_STR=17, BOX_GMATCH=18, BOX_LUD=19
};
struct GCHdr { GCHdr* next; uint8_t kind; uint8_t mark; uint8_t gen; uint8_t age; uint8_t extra; };
struct ObjBox : GCHdr { void* o; int host_ref; int16_t mt_idx; uint16_t _pad; };
static_assert(sizeof(ObjBox) <= 32, "ObjBox fits in fl_box32");

struct RFMethodEntry {
  REFrameworkMethodHandle h = nullptr;
  uint8_t nparams = 0;
  RFBridge::RFKind ret_kind = RFBridge::RFK_NONE;
  RFBridge::RFParam param_kind[8] = {};
  bool is_static = false;
  bool fast_ok = false;
  bool void_learned = false;
  Val void_val = 0xFFF8000000000000ULL;
};
struct RFFieldEntry {
  REFrameworkFieldHandle h = nullptr;
  RFBridge::RFKind kind = RFBridge::RFK_NONE;
  bool fast_ok = false;
};
struct Str : GCHdr { uint32_t len; uint32_t hash; char data[1]; };
static inline size_t str_alloc_bytes(uint32_t len) {
  size_t need = offsetof(Str, data) + (size_t)len + 1;
  if (need <= 64) return 64;
  if (need <= 4096) return 1ULL << (64 - __builtin_clzll(need - 1));
  return need;
}
struct Entry { Val key; Val val; };
struct Tab : GCHdr {
  Val* arr; uint32_t acap; uint32_t asize;
  Entry* entries; uint32_t hcap; uint32_t hcount;
  Tab* mt;
  bool is_env;
  uint8_t flags; // bit 0: registered in finalizables
  uint8_t host_ns; // 0=unknown, 1=json, 2=fs, 3=imgui, 4=other
  uint32_t ver;  // 0 = unwatched, 1 = pinned, 2 = poisoned/mutable
  uint64_t pinned_mask; // hash&63 bitset of pinned string keys
  int host_ref; // 0 = pure VM table; >0 = REG ref to authoritative real host Lua table
  const void* host_ptr;
  Val small_arr[8];
  Entry small[8];
};
struct Upval : GCHdr { Val* loc; Val closed; Upval* next_open; };
struct Proto;
struct Clos : GCHdr { Proto* p; uint32_t nup; Upval* upvs[1]; };
struct IC;
struct Thread;
struct Box : GCHdr {
  union {
    float v[16];
    struct { float* vp; int host_ref; } pv;  // promoted BOX_VEC3/BOX_VEC4/BOX_QUAT (extra == 1)
    struct { void* ptr; int host_ref; } def; // BOX_TYPE, BOX_METHOD, BOX_FIELD, BOX_LUD
    int64_t bi;
    int host_ref;
    struct { RFMethodEntry* m; } bound;
    Thread* co;
  };
};
static inline float* box_floats(Box* b) { return b->extra ? b->pv.vp : b->v; }

enum ThreadStatus : uint8_t { TH_SUSPENDED=0, TH_RUNNING=1, TH_NORMAL=2, TH_DEAD=3 };
enum MMCont : uint8_t { MMC_NONE=0, MMC_COND=1, MMC_COND_NEG=2, MMC_CONCAT=3 };
struct Frame {
  Clos* cl;
  const uint32_t* code;
  IC* ics;
  const Val* K;
  Upval** U;
  Val* base;
  Val* top_save;
  Val* dst;
  uint32_t pc;
  uint32_t varg_off;
  uint32_t saved_varg_top;
  int nvararg;
  int nret;
  int pcall_cr;
  bool is_pcall;
  bool is_xpcall;
  Val xpcall_msgh;
  MMCont mm_cont = MMC_NONE;
  uint8_t mm_a = 0;
  uint8_t mm_k = 0;
  uint16_t mm_concat_top = 0;
};
struct Thread : GCHdr {
  ThreadStatus status = TH_SUSPENDED;
  bool started = false;
  bool had_err = false;
  bool yield_is_tail = false;
  bool stk_dirty = true; // ran since its unused stack was last cleared
  Val entry_fn = V_NIL;
  Val err_obj = V_NIL;
  Val* stack = nullptr;
  Val* stack_lim = nullptr;
  Val* stack_hwm = nullptr;
  size_t stack_cap = 0;
  Val* top = nullptr;
  Val* vargs = nullptr;
  size_t varg_cap = 0;
  uint32_t varg_top = 0;
  Upval* open_upvs = nullptr;
  std::vector<Val*> tbc;
  int tbc_top = 0;
  std::vector<Frame> frames;
  int yield_a = 0;
  int yield_cr = 0;
  int c_depth = 0;
  int call_depth = 0;
};

struct VM;
struct IC {
  uint32_t slot;
  uint8_t ret_k; // 0 = unknown, 0xFC = tab_only, 0xFD = Vec/Quat box field, 0xFE = polymorphic
  uint8_t hg_lsz; // cached rf.host_g->lsizenode
  const void* t; // REFrameworkTypeDefinitionHandle
  Str* name;
  void* ptr;     // RFMethodEntry* or RFFieldEntry*
  Val fb_fn;
  Val fb_pcall_fn;
  Node* hg_base;         // cached rf.host_g->node
  Node* hg_node;         // cached Node* within rf.host_g->node
  const TString* hg_key; // pinned host TString* for this key
};
static_assert(sizeof(Node) == 24, "Lua 5.4 Node size mismatch");
struct Clos;
using JitFn = int (*)(VM* vm, Clos* cl, Val* base, Val* dst, int nret, int nargs);
struct UpDesc { uint8_t instack, idx, kind; };
struct Proto {
  struct AbsLineInfo { int32_t pc; int32_t line; };
  struct LocVar { Str* name; int32_t startpc; int32_t endpc; };
  uint8_t numparams, flag, maxstack, tier;
  bool from_55 = false;
  bool no_jit = false;   // contains OP 86 (SELF with the name in a register), only the interpreter knows it
  Str* source = nullptr;
  int32_t linedefined = 0, lastlinedefined = 0;
  uint32_t ncode, nk, nup, np;
  uint32_t* code = nullptr;
  IC* ic = nullptr;
  Val* k = nullptr;
  UpDesc* updescs = nullptr;
  Proto** protos = nullptr;
  uint32_t nlineinfo = 0, nabslineinfo = 0, nlocvars = 0, nupvnames = 0;
  int8_t* lineinfo = nullptr;
  AbsLineInfo* abslineinfo = nullptr;
  LocVar* locvars = nullptr;
  Str** upvnames = nullptr;
  char short_src[64] = "?";
  JitFn jit_fn = nullptr;
  uint32_t calls = 0;
  std::vector<GCHdr*> jit_deps;
  ~Proto() {
    free(code); free(ic); free(k); free(updescs); free(protos);
    free(lineinfo); free(abslineinfo); free(locvars); free(upvnames);
  }

  void compute_short_src() {
    static constexpr size_t IDSIZE = 60;
    if (!source || source->len == 0) { strcpy(short_src, "?"); return; }
    const char* s = source->data;
    size_t len = source->len;
    if (*s == '=') {
      size_t n = std::min(len - 1, IDSIZE - 1);
      memcpy(short_src, s + 1, n);
      short_src[n] = '\0';
    } else if (*s == '@') {
      const char* fn = s + 1;
      size_t fnlen = len - 1;
      if (fnlen < IDSIZE) {
        memcpy(short_src, fn, fnlen);
        short_src[fnlen] = '\0';
      } else {
        size_t keep = IDSIZE - 4;
        strcpy(short_src, "...");
        memcpy(short_src + 3, fn + (fnlen - keep), keep);
        short_src[3 + keep] = '\0';
      }
    } else {
      const char* nl = (const char*)memchr(s, '\n', len);
      size_t pre = strlen("[string \"");
      size_t suf = strlen("\"]");
      size_t avail = IDSIZE - 1 - pre - suf;
      bool trunc = false;
      size_t slen = len;
      if (nl) { slen = (size_t)(nl - s); trunc = true; }
      if (slen > avail) { slen = avail - 3; trunc = true; }
      if (trunc && slen > avail - 3) slen = avail - 3;
      char* out = short_src;
      memcpy(out, "[string \"", pre); out += pre;
      memcpy(out, s, slen); out += slen;
      if (trunc) { memcpy(out, "...", 3); out += 3; }
      memcpy(out, "\"]", suf); out += suf;
      *out = '\0';
    }
  }
  int get_line(int pc) const {
    if (!lineinfo || pc < 0 || (uint32_t)pc >= nlineinfo) return 0;
    int baseline = linedefined;
    int basepc = -1;
    if (nabslineinfo > 0 && pc >= abslineinfo[0].pc) {
      uint32_t lo = 0, hi = nabslineinfo - 1;
      while (lo < hi) {
        uint32_t mid = (lo + hi + 1) >> 1;
        if (abslineinfo[mid].pc <= pc) lo = mid; else hi = mid - 1;
      }
      basepc = abslineinfo[lo].pc;
      baseline = abslineinfo[lo].line;
    }
    int line = baseline;
    for (int i = basepc + 1; i <= pc; i++) {
      int8_t d = lineinfo[i];
      if (d != -128) line += d;
    }
    return line;
  }
  Str* get_local_name(int local_number, int pc) const {
    if (!locvars || local_number <= 0) return nullptr;
    for (uint32_t i = 0; i < nlocvars && locvars[i].startpc <= pc; i++) {
      if (pc < locvars[i].endpc) {
        local_number--;
        if (local_number == 0) return locvars[i].name;
      }
    }
    return nullptr;
  }
};

enum NativeId : uint32_t {
  NF_NONE=0,
  NF_PCALL, NF_XPCALL, NF_ERROR, NF_ASSERT, NF_TYPE, NF_TOSTRING, NF_TONUMBER,
  NF_PAIRS, NF_IPAIRS, NF_IPAIRS_ITER, NF_NEXT, NF_SELECT,
  NF_RAWGET, NF_RAWSET, NF_RAWEQUAL, NF_RAWLEN, NF_GETMT, NF_SETMT,
  NF_PRINT, NF_COLLECTGARBAGE, NF_LOADFILE, NF_LOAD, NF_REQUIRE,
  NF_MATH_ABS, NF_MATH_SQRT, NF_MATH_SIN, NF_MATH_COS, NF_MATH_TAN,
  NF_MATH_ASIN, NF_MATH_ACOS, NF_MATH_ATAN, NF_MATH_RAD, NF_MATH_DEG,
  NF_MATH_FLOOR, NF_MATH_CEIL, NF_MATH_MIN, NF_MATH_MAX, NF_MATH_FMOD,
  NF_MATH_MODF, NF_MATH_EXP, NF_MATH_LOG, NF_MATH_TOINT, NF_MATH_TYPE, NF_MATH_ULT,
  NF_MATH_RANDOM, NF_MATH_RANDOMSEED,
  NF_TAB_INSERT, NF_TAB_REMOVE, NF_TAB_CONCAT, NF_TAB_SORT, NF_TAB_MOVE, NF_TAB_PACK, NF_TAB_UNPACK,
  NF_STR_LOWER, NF_STR_UPPER, NF_STR_SUB, NF_STR_BYTE, NF_STR_CHAR, NF_STR_LEN,
  NF_STR_REP, NF_STR_REVERSE, NF_STR_FIND, NF_STR_MATCH, NF_STR_GMATCH, NF_STR_GMATCH_ITER, NF_STR_GSUB, NF_STR_FORMAT,
  NF_STR_PACK, NF_STR_UNPACK, NF_STR_PACKSIZE,
  NF_OS_CLOCK, NF_OS_GETENV, NF_OS_TIME, NF_OS_DIFFTIME, NF_OS_DATE, NF_OS_REMOVE, NF_OS_RENAME,
  NF_DEBUG_TRACEBACK, NF_DEBUG_GETINFO,
  NF_CO_CREATE, NF_CO_RESUME, NF_CO_YIELD, NF_CO_WRAP, NF_CO_STATUS, NF_CO_RUNNING, NF_CO_ISYIELDABLE, NF_CO_CLOSE,
  NF_V3_NEW, NF_V4_NEW, NF_Q_NEW, NF_VEC_LENGTH,
  NF_OBJ_CALL, NF_OBJ_FIELD, NF_OBJ_ADDR, NF_OBJ_TD, NF_OBJ_SIZE, NF_OBJ_ELEM, NF_OBJ_POS,
  NF_TD_FULL, NF_TD_METHOD, NF_TD_FIELD, NF_TD_METHODS, NF_TD_FIELDS,
  NF_MD_CALL, NF_MD_NAME, NF_MD_RET, NF_MD_STATIC, NF_MD_NP, NF_MD_PS,
  NF_FD_NAME, NF_FD_TYPE, NF_FD_DATA,
  NF_SDK_FIND, NF_SDK_TYPEOF, NF_SDK_SINGLE, NF_SDK_NATIVE, NF_SDK_CAM, NF_SDK_SCENE,
  NF_COUNT
};

struct GMatchState : GCHdr { Str* s; Str* pat; uint32_t pos; int32_t lastmatch; };

static inline bool is_flt(Val v) { return v < QNAN; }
static inline bool is_nil(Val v) { return v == V_NIL; }
static inline bool is_bool(Val v) { return v == V_FALSE || v == V_TRUE; }
static inline bool is_falsy(Val v) { return (v - V_NIL) <= 1ULL; }
static inline bool is_truthy(Val v) { return (v - V_NIL) > 1ULL; }
static inline bool is_int48(Val v) { return (v & TAG_MASK) == TAG_INT; }
static inline bool is_str(Val v) { return (v & TAG_MASK) == TAG_STR; }
static inline bool is_tab(Val v) { return (v & TAG_MASK) == TAG_TAB; }
static inline bool is_clos(Val v) { return (v & TAG_MASK) == TAG_CLOS; }
static inline bool is_cfn(Val v) { return (v & TAG_MASK) == TAG_CFN; }
static inline bool is_obj(Val v) { return (v & TAG_MASK) == TAG_OBJ; }
static inline bool is_box(Val v) { return (v & TAG_MASK) == TAG_BOX; }

static inline Val make_flt(double d) {
  if (d != d) return 0x7FF8000000000000ULL;
  Val v; memcpy(&v, &d, 8); return v;
}
static inline double as_flt(Val v) { double d; memcpy(&d, &v, 8); return d; }
static inline int64_t as_int48(Val v) { return (int64_t)(v << 16) >> 16; }
static inline Val make_ptr(Val tag, void* p) { return tag | ((uint64_t)(uintptr_t)p & PAYLOAD_MASK); }
static inline void* as_ptr(Val v) { return (void*)(uintptr_t)(v & PAYLOAD_MASK); }
static inline Str* as_str(Val v) { return (Str*)as_ptr(v); }
static inline Tab* as_tab(Val v) { return (Tab*)as_ptr(v); }
static inline Clos* as_clos(Val v) { return (Clos*)as_ptr(v); }
static inline ObjBox* as_objbox(Val v) { return (ObjBox*)as_ptr(v); }
static inline void* as_obj(Val v) { return ((ObjBox*)as_ptr(v))->o; }
static inline Box* as_box(Val v) { return (Box*)as_ptr(v); }
static inline bool is_thread(Val v) { return is_box(v) && as_box(v)->kind == GC_THREAD; }
static inline Thread* as_thread(Val v) { return (Thread*)as_ptr(v); }
static inline uint32_t as_cfn(Val v) { return (uint32_t)(v & 0xFFFFFFFFULL); }
static inline Val make_cfn(NativeId id) { return TAG_CFN | (uint64_t)id; }

struct VM {
  LS* L = nullptr;
  bool inited = false;
  bool closing = false;
  int orig_loadfile_ref = -2;
  int orig_load_ref = -2;
  int orig_searcher2_ref = -2;
  int host_str_refs[8] = {-2,-2,-2,-2,-2,-2,-2,-2}; // find, match, gmatch, gsub, format, pack, unpack, packsize
  int host_math_refs[2] = {-2,-2}; // random, randomseed
  int clos_proxy_cache_ref = -2;
  int clos_pin_mt_ref = -2;
  int cfn_proxy_cache_ref = -2;
  int box_proxy_cache_ref = -2;
  int box_pin_mt_ref = -2;
  int thread_proxy_cache_ref = -2;
  int thread_pin_tab_ref = -2;
  int thread_pin_mt_ref = -2;
  int pure_fn_cache_ref = -2;
  int host_str_index_ref = -2;
  Tab* host_sentinel_mt = nullptr;
  std::unordered_map<Clos*, uint32_t> host_pinned_clos;
  std::unordered_map<const void*, Clos*> pure_fn_fast_cache;
  struct HostKeyEnt { Str* s; int ref; };
  static constexpr uint32_t HK_MASK = 255;
  HostKeyEnt host_key_cache[256] = {};
  std::unordered_map<Box*, uint32_t> host_pinned_boxes;
  std::unordered_map<Thread*, uint32_t> host_pinned_threads;
  std::unordered_map<const void*, Tab*> host_tab_to_vm;
  struct HTabFast { const void* p; Tab* t; };
  static constexpr uint32_t HTF_MASK = 1023;
  HTabFast htab_fast[1024] = {};
  static inline uint32_t htab_fast_idx(const void* p) {
    uintptr_t x = (uintptr_t)p;
    return (uint32_t)((x >> 4) ^ (x >> 14)) & HTF_MASK;
  }
  inline Tab* lookup_host_tab(const void* p) {
    uint32_t h = htab_fast_idx(p);
    if (__builtin_expect(htab_fast[h].p == p, 1)) return htab_fast[h].t;
    auto it = host_tab_to_vm.find(p);
    if (it == host_tab_to_vm.end()) return nullptr;
    htab_fast[h] = {p, it->second};
    return it->second;
  }
  std::unordered_map<const void*, Thread*> host_thread_to_vm;
  std::unordered_map<const void*, Box*> host_fn_to_vm;
  std::unordered_map<Box*, const void*> box_to_host_fn_ptr;
  Val* ret_buf = nullptr;
  static constexpr size_t RET_BUF_CAP = 131072;
  size_t ret_buf_top = 0;

  // Stack & vararg stack (active thread state, demand-paged mmap)
  static constexpr size_t STACK_CAP = 1000000;
  static constexpr size_t VARG_CAP = 1000000;
  static constexpr size_t CO_STACK_CAP = 524288;
  static constexpr size_t CO_VARG_CAP = 65536;
  Val* stack = nullptr;
  Val* stack_lim = nullptr;
  Val* top = nullptr;
  Val* vargs = nullptr;
  size_t varg_cap = 0;
  uint32_t varg_top = 0;
  int depth = 0;
  int call_depth = 0;

  // Unified active call-segment stack (used by GC root scanning and error stack walks)
  enum SegKind : uint8_t { SEG_EXEC = 0, SEG_JIT = 1, SEG_C = 2 };
  static constexpr int SMALL_FRAMES = 8;
  struct CallSeg {
    CallSeg* prev = nullptr;
    SegKind kind = SEG_EXEC;
    // SEG_EXEC:
    Frame* small_frames = nullptr;
    std::vector<Frame>* heap_frames = nullptr;
    int* fp_ptr = nullptr;
    Clos* cur_cl = nullptr;
    Proto* cur_p = nullptr;
    int32_t cur_pc = -1;
    bool cur_is_pcall = false;
    Val cur_msgh = V_NIL;
    // SEG_JIT:
    uintptr_t leaf_rip = 0;
    void* leaf_rbp = nullptr;
  };
  CallSeg* cur_seg = nullptr;

  // Zero-fast-path-overhead JIT error location tables
  struct JitSite { uintptr_t ret_ip; Proto* p; int32_t pc; int32_t parent_idx; bool is_tail = false; };
  struct JitInlineFrame { Proto* p; int32_t pc; int32_t parent_idx; }; // p==nullptr marks virtual C frame (e.g. inlined pcall)
  std::vector<JitSite> jit_sites;
  std::vector<JitInlineFrame> jit_inline_frames;
  void* jit_rbp = nullptr;

  struct CFrameGuard {
    VM* vm;
    CallSeg seg{};
    CFrameGuard(VM* v) : vm(v) {
      seg.prev = vm->cur_seg;
      seg.kind = SEG_C;
      vm->cur_seg = &seg;
    }
    ~CFrameGuard() { vm->cur_seg = seg.prev; }
  };

  // Coroutines
  Thread* main_thread = nullptr;
  Thread* cur_thread = nullptr;
  std::vector<Thread*> live_threads;
  bool yielding = false;
  std::vector<Val> yield_buf;

  inline void save_thread(Thread* th) {
    if (top > th->stack_hwm) th->stack_hwm = top;
    th->stack = stack; th->stack_lim = stack_lim; th->top = top;
    th->vargs = vargs; th->varg_cap = varg_cap; th->varg_top = varg_top;
    th->open_upvs = open_upvs;
    th->tbc = tbc;
    th->tbc_top = tbc_top;
    th->call_depth = call_depth;
  }
  inline void load_thread(Thread* th) {
    th->stk_dirty = true;
    stack = th->stack; stack_lim = th->stack_lim; top = th->top;
    if (top > th->stack_hwm) th->stack_hwm = top;
    vargs = th->vargs; varg_cap = th->varg_cap; varg_top = th->varg_top;
    open_upvs = th->open_upvs;
    tbc = th->tbc;
    tbc_top = th->tbc_top;
    call_depth = th->call_depth;
  }
  struct FreeCo { Val* stack; Val* vargs; };
  static constexpr uint32_t MAX_FREE_CO = 256;
  FreeCo free_co[MAX_FREE_CO]; uint32_t n_free_co = 0;
  std::vector<Thread*> fl_thread;
  Thread* alloc_thread(Val entry_fn, size_t scap = CO_STACK_CAP, size_t vcap = CO_VARG_CAP) {
    Thread* th;
    if (!fl_thread.empty()) {
      th = fl_thread.back(); fl_thread.pop_back();
      th->status = TH_SUSPENDED; th->started = false; th->had_err = false; th->yield_is_tail = false; th->stk_dirty = true;
      th->err_obj = V_NIL; th->open_upvs = nullptr; th->tbc.clear(); th->tbc_top = 0; th->frames.clear();
      th->yield_a = 0; th->yield_cr = 0; th->call_depth = 0; th->c_depth = 0;
    } else {
      th = new Thread();
    }
    th->next = young_head; th->kind = GC_THREAD; th->mark = 0; th->gen = 0; th->age = 0;
    young_head = th; young_allocs += 8;
    th->entry_fn = entry_fn;
    // Reuse the stacks of collected coroutines: mapping, faulting and unmapping two regions per coroutine costs far more than the coroutine.
    bool std_caps = scap == CO_STACK_CAP && vcap == CO_VARG_CAP;
    if (std_caps && n_free_co) {
      n_free_co--;
      th->stack = free_co[n_free_co].stack; th->stack_cap = scap; th->stack_lim = th->stack + scap - 1024; th->top = th->stack; th->stack_hwm = th->stack;
      th->vargs = free_co[n_free_co].vargs; th->varg_cap = vcap; th->varg_top = 0;
      live_threads.push_back(th);
      return th;
    }
    void* sm = vm_alloc_pages(scap * sizeof(Val));
    if (!sm) sm = calloc(scap, sizeof(Val));
    th->stack = (Val*)sm;
    th->stack_cap = scap;
    th->stack_lim = th->stack + scap - 1024;
    th->top = th->stack;
    th->stack_hwm = th->stack;
    void* vm_ = vm_alloc_pages(vcap * sizeof(Val));
    if (!vm_) vm_ = calloc(vcap, sizeof(Val));
    th->vargs = (Val*)vm_;
    th->varg_cap = vcap;
    th->varg_top = 0;
    live_threads.push_back(th);
    return th;
  }

  void recycle_thread_stack(Thread* th) {
    if (!th || !th->stack) return;
    if (th->stack_cap == CO_STACK_CAP && th->varg_cap == CO_VARG_CAP && n_free_co < MAX_FREE_CO) {
      size_t hwm_bytes = (th->stack_hwm > th->stack) ? (size_t)((char*)th->stack_hwm - (char*)th->stack) : 0;
      size_t max_bytes = th->stack_cap * sizeof(Val);
      if (hwm_bytes > max_bytes) hwm_bytes = max_bytes;
      size_t zbytes = (hwm_bytes + 4095) & ~4095ULL;
      if (zbytes < 4096) zbytes = 4096;
      if (zbytes <= 16384) {
        memset(th->stack, 0, zbytes);
      } else {
        memset(th->stack, 0, 16384);
        #ifndef _WIN32
        madvise((char*)th->stack + 16384, max_bytes - 16384, MADV_DONTNEED);
        #else
        memset((char*)th->stack + 16384, 0, zbytes - 16384);
        #endif
      }
      free_co[n_free_co++] = {th->stack, th->vargs};
    } else {
      vm_free_pages(th->stack, th->stack_cap * sizeof(Val));
      vm_free_pages(th->vargs, th->varg_cap * sizeof(Val));
    }
    th->stack = nullptr; th->stack_lim = nullptr; th->top = nullptr; th->stack_hwm = nullptr;
    th->vargs = nullptr; th->varg_top = 0; th->stack_cap = 0; th->varg_cap = 0;
  }
  // Error state (zero-setjmp pcall)
  bool err = false;
  Val err_val = V_NIL;

  // Open upvalues (sorted by loc descending) & To-Be-Closed stack
  Upval* open_upvs = nullptr;
  std::vector<Val*> tbc;
  int tbc_top = 0;

  // GC & pools (2-generation nursery + old-gen)
  GCHdr* young_head = nullptr;
  GCHdr* old_head = nullptr;
  std::vector<GCHdr*> dirty_old;
  std::vector<Tab*> finalizables;
  std::vector<Tab*> tobefnz;
  std::vector<Tab*> gc_weak_v, gc_ephemerons, gc_weak_kv, gc_tomb_tabs;
  bool in_gc = false;
  bool gc_stopped = false;
  uint32_t young_allocs = 0;
  uint32_t old_count = 0;
  uint32_t old_threshold = 65536;
  uint32_t young_threshold = 8192;
  // Fast verified cstr -> Str* cache for engine R_STR returns
  struct CStrCache { const char* ptr; Str* str; } cstr_cache[1024] = {};
  char* arena = nullptr;
  size_t arena_pos = 0;
  static constexpr size_t ARENA_CHUNK = 64ULL << 20;
  std::vector<char*> arena_chunks;
  void* fl_tab = nullptr;
  void* fl_upv = nullptr;
  void* fl_box32 = nullptr; // Box for vec3/vec4/quat/type/method/field/bigint/host (32 bytes)
  void* fl_box80 = nullptr; // Box for mat4 (80 bytes)
  void* fl_clos[9] = {};    // Clos with 0..8 upvalues
  void* fl_buf[7] = {};     // Pooled power-of-2 Tab::arr/entries heap buffers: 64..4096 bytes
  uint32_t fl_buf_cnt[7] = {};

  inline void* alloc_buf(size_t bytes) {
    if (__builtin_expect(bytes >= 64 && bytes <= 4096 && (bytes & (bytes - 1)) == 0, 1)) {
      uint32_t cls = (uint32_t)__builtin_ctz((unsigned)bytes) - 6;
      if (__builtin_expect(fl_buf[cls] != nullptr, 1)) {
        void* p = fl_buf[cls];
        fl_buf[cls] = *(void**)p;
        fl_buf_cnt[cls]--;
        return p;
      }
    }
    return malloc(bytes);
  }
  inline void free_buf(void* p, size_t bytes) {
    if (__builtin_expect(bytes >= 64 && bytes <= 4096 && (bytes & (bytes - 1)) == 0, 1)) {
      uint32_t cls = (uint32_t)__builtin_ctz((unsigned)bytes) - 6;
      if (__builtin_expect(fl_buf_cnt[cls] < 4096, 1)) {
        *(void**)p = fl_buf[cls];
        fl_buf[cls] = p;
        fl_buf_cnt[cls]++;
        return;
      }
    }
    free(p);
  }

  // Interned strings
  static inline Str* str_tomb() { return (Str*)(uintptr_t)1; }
  Str** str_tab = nullptr;
  uint32_t str_cap = 0;
  uint32_t str_cnt = 0;
  uint32_t str_tombs = 0;
  std::vector<Str*> pinned_strs;

  // Integer -> Str* cache for fast tostring(int)
  static constexpr uint32_t I2S_MASK = 4095;
  struct I2S { int64_t k; Str* s; bool used; } i2s[4096] = {};

  // Real REFramework runtime bindings & SDK method/field caches
  RFBridge::HostState rf;
  bool state_destroying = false;
  uint32_t freed_obj_count = 0;
  uint32_t cum_freed_objs = 0;
  uint32_t last_host_gc_frame = 0;

  std::deque<RFMethodEntry> rf_method_pool;
  std::deque<RFFieldEntry> rf_field_pool;
  std::unordered_map<REFrameworkMethodHandle, RFMethodEntry*> mhandle_cache;
  std::unordered_map<REFrameworkFieldHandle, RFFieldEntry*> fhandle_cache;

  struct WIdxEntry { bool is_fn; Val fn; };
  std::unordered_map<uint64_t, WIdxEntry> widx_cache; // key = ((uint64_t)mt_idx << 56) ^ (uintptr_t)Str*
  std::unordered_map<const void*, Box*> host_vec_to_box;
  std::unordered_map<Box*, const void*> box_to_host_vec_ptr;
  std::unordered_set<Str*> stdlib_globals;
  int host_str_pin_ref = LUA_NOREF;
  std::unordered_map<Str*, const TString*> str_to_host_ts;
  std::unordered_map<const void*, Val> host_stdlib_tab_to_vm;

  static constexpr uint32_t MC_MASK = 4095;
  struct MCE { REFrameworkTypeDefinitionHandle t; Str* s; RFMethodEntry* m; } mcache[4096] = {};
  static constexpr uint32_t FC_MASK = 1023;
  struct FCE { REFrameworkTypeDefinitionHandle t; Str* s; RFFieldEntry* f; } fcache[1024] = {};
  uint32_t mcache_n = 0, fcache_n = 0;
  bool mcache_has_dyn = false, fcache_has_dyn = false;

  inline bool rf_kind_supported(RFBridge::RFKind k) const {
    switch (k) {
      case RFBridge::RFK_NONE: return false;
      case RFBridge::RFK_STR: return rf.str_data != 0;
      case RFBridge::RFK_VEC3: return rf.t_v3 != nullptr;
      case RFBridge::RFK_VEC4: return rf.t_v4 != nullptr;
      case RFBridge::RFK_QUAT: return rf.t_q != nullptr;
      case RFBridge::RFK_OBJ: return rf.r_tomo != LUA_NOREF;
      default: return true;
    }
  }

  RFMethodEntry* get_or_build_method_entry(REFrameworkMethodHandle mh) {
    if (!mh) return nullptr;
    auto it = mhandle_cache.find(mh);
    if (it != mhandle_cache.end()) return it->second;
    RFMethodEntry& e = rf_method_pool.emplace_back();
    e.h = mh;
    e.fast_ok = false;
    e.void_val = V_NIL;
    if (RFBridge::g_sdk && RFBridge::g_sdk->method && RFBridge::g_sdk->type_definition) {
      const auto api = RFBridge::g_sdk->method;
      unsigned np = api->get_num_params(mh);
      e.nparams = (uint8_t)np;
      e.is_static = api->is_static(mh);
      e.ret_kind = RFBridge::classify_type(api->get_return_type(mh));
      REFrameworkTypeDefinitionHandle owner = api->get_declaring_type(mh);
      if (np <= 8 && rf_kind_supported(e.ret_kind) && owner && !RFBridge::g_sdk->type_definition->is_valuetype(owner)) {
        bool ok = true;
        if (np > 0) {
          REFrameworkMethodParameter ps[8] = {};
          unsigned char mods[8] = {};
          unsigned int got = 0;
          if (api->get_params(mh, ps, sizeof(ps), &got) != REFRAMEWORK_ERROR_NONE || got != np) ok = false;
          if (ok && RFBridge::g_typed_numbers &&
              (!api->get_param_modifiers || api->get_param_modifiers(mh, mods, sizeof(mods), &got) != REFRAMEWORK_ERROR_NONE || got != np))
            ok = false;
          if (ok) {
            for (unsigned i = 0; i < np; i++)
              e.param_kind[i] = mods[i] ? RFBridge::RFP_OTHER : RFBridge::classify_param(ps[i].t);
          }
        }
        e.fast_ok = ok;
      }
    }
    mhandle_cache[mh] = &e;
    return &e;
  }

  RFFieldEntry* get_or_build_field_entry(REFrameworkFieldHandle fh) {
    if (!fh) return nullptr;
    auto it = fhandle_cache.find(fh);
    if (it != fhandle_cache.end()) return it->second;
    RFFieldEntry& e = rf_field_pool.emplace_back();
    e.h = fh;
    e.fast_ok = false;
    if (RFBridge::g_sdk && RFBridge::g_sdk->field) {
      const auto api = RFBridge::g_sdk->field;
      if (!api->is_static(fh) && !api->is_literal(fh)) {
        e.kind = RFBridge::classify_type(api->get_type(fh));
        if (e.kind != RFBridge::RFK_VOID && rf_kind_supported(e.kind)) e.fast_ok = true;
      }
    }
    fhandle_cache[fh] = &e;
    return &e;
  }

  inline RFMethodEntry* lookup_method(REFrameworkTypeDefinitionHandle t, Str* s) {
    if (!t) return nullptr;
    uint32_t h = (uint32_t)((((uintptr_t)t >> 4) * 31) ^ s->hash) & MC_MASK;
    while (mcache[h].t && (mcache[h].t != t || mcache[h].s != s)) h = (h + 1) & MC_MASK;
    if (!mcache[h].t) {
      if (++mcache_n > 3072) { memset(mcache, 0, sizeof mcache); mcache_n = 1; mcache_has_dyn = false; }
      if (s->gen != 3) mcache_has_dyn = true;
      REFrameworkMethodHandle mh = RFBridge::safe_find_method(t, s->data);
      mcache[h].t = t; mcache[h].s = s; mcache[h].m = get_or_build_method_entry(mh);
    }
    return mcache[h].m;
  }

  inline RFFieldEntry* lookup_field(REFrameworkTypeDefinitionHandle t, Str* s) {
    if (!t) return nullptr;
    uint32_t h = (uint32_t)((((uintptr_t)t >> 4) * 31) ^ s->hash) & FC_MASK;
    while (fcache[h].t && (fcache[h].t != t || fcache[h].s != s)) h = (h + 1) & FC_MASK;
    if (!fcache[h].t) {
      if (++fcache_n > 768) { memset(fcache, 0, sizeof fcache); fcache_n = 1; fcache_has_dyn = false; }
      if (s->gen != 3) fcache_has_dyn = true;
      REFrameworkFieldHandle fh = RFBridge::safe_find_field(t, s->data);
      fcache[h].t = t; fcache[h].s = s; fcache[h].f = get_or_build_field_entry(fh);
    }
    return fcache[h].f;
  }

  void set_jit_enabled(bool on) {
    if (on == use_jit) return;
    if (on) {
      if (!jit_mem) {
        void* jm = jit_alloc_exec(JIT_CAP);
        if (!jm) return;
        jit_mem = (uint8_t*)jm;
        #ifdef _WIN32
        init_win64_jit_trampoline();
        #endif
      }
      use_jit = true;
    } else {
      use_jit = false;
      for (Proto* pr : protos) { pr->jit_fn = nullptr; pr->tier = 0; pr->calls = 0; }
    }
  }

  // Roots
  Tab* G = nullptr;
  Tab* string_tab = nullptr;
  Tab* string_mt = nullptr;
  Tab* sdk_tab = nullptr;
  std::vector<Proto*> protos;
  std::vector<Clos*> rooted_closures;

  // Native x86-64 JIT code buffer
  uint8_t* jit_mem = nullptr;
  size_t jit_pos = 0;
  size_t jit_base_pos = 0;
  static constexpr size_t JIT_CAP = 32ULL << 20;
  bool use_jit = false;
  #ifdef _WIN32
  using Win64JitEntry = int (*)(JitFn fn, VM* vm, Clos* cl, Val* base, Val* dst, int nret, int nargs);
  Win64JitEntry jit_win64_entry = nullptr;
  RUNTIME_FUNCTION jit_entry_pdata{};
  bool jit_entry_pdata_registered = false;
  std::deque<std::array<RUNTIME_FUNCTION, 4>> jit_rfs;
  void init_win64_jit_trampoline();
  void clear_win64_jit_rfs() {
    for (auto& rf : jit_rfs) RtlDeleteFunctionTable(rf.data());
    jit_rfs.clear();
  }
  #endif
  JitFn compile_jit(Proto* p, bool tier2 = false, Clos* hint_cl = nullptr);
  int call_jit(Clos* cl, Val* args, int nargs, Val* dst, int nret);
  void reset_jit_cache() {
    for (Proto* pr : protos) {
      pr->jit_fn = nullptr;
      pr->tier = 0;
      pr->calls = 0;
      pr->jit_deps.clear();
    }
    young_dep_protos.clear();
    young_fb_ics.clear();
    for (const InlineICArr& ia : inline_ics) free(ia.ptr);
    inline_ics.clear();
    jit_sites.clear();
    #ifdef _WIN32
    clear_win64_jit_rfs();
    #endif
    jit_pos = jit_base_pos;
  }
  struct InlineICArr { IC* ptr; uint32_t n; };
  std::vector<InlineICArr> inline_ics;
  std::vector<IC*> young_fb_ics;
  std::vector<Proto*> young_dep_protos;
  std::unordered_map<Tab*, std::vector<Val>> pinned_tab_keys;
  inline void pin_tab_key(Tab* t, Val ks) {
    if (t->host_ref != 0 || as_str(ks)->gen != 3) return;
    t->ver = 1;
    t->pinned_mask |= (1ULL << (as_str(ks)->hash & 63));
    auto& vec = pinned_tab_keys[t];
    for (Val k : vec) if (k == ks) return;
    vec.push_back(ks);
  }
  inline void add_jit_dep(Proto* pr, GCHdr* obj) {
    if (obj->gen >= 3) return;
    pr->jit_deps.push_back(obj);
    if (obj->gen == 0 && (young_dep_protos.empty() || young_dep_protos.back() != pr)) {
      young_dep_protos.push_back(pr);
    }
  }
  bool freed_host_ref = false;
  bool freed_obj_ref = false;

  // Pre-interned common strings
  Str *S_call, *S_get_field, *S_get_address, *S_get_type_definition, *S_get_size, *S_get_element, *S_get_position;
  Str *S_x, *S_y, *S_z, *S_w, *S_length;
  Str *S_get_full_name, *S_get_method, *S_get_methods, *S_get_fields;
  Str *S_get_name, *S_get_return_type, *S_is_static, *S_get_num_params, *S_get_param_types;
  Str *S_get_type, *S_get_data;
  Str *S_mm_index, *S_mm_newindex, *S_mm_call, *S_mm_tostring, *S_mm_len, *S_mm_pairs, *S_mm_eq, *S_mm_lt, *S_mm_le;
  Str *S_mm_add, *S_mm_sub, *S_mm_mul, *S_mm_mod, *S_mm_pow, *S_mm_div, *S_mm_idiv;
  Str *S_mm_band, *S_mm_bor, *S_mm_bxor, *S_mm_shl, *S_mm_shr, *S_mm_unm, *S_mm_bnot;
  Str *S_mm_concat, *S_mm_gc, *S_mm_mode, *S_mm_close, *S_mm_metatable, *S_mm_name;
  Str *S_nil, *S_boolean, *S_number, *S_string, *S_table, *S_function, *S_userdata, *S_thread;
  Str *S_true, *S_false, *S_empty, *S_integer, *S_float;
  Str *S_json = nullptr, *S_fs = nullptr, *S_imgui = nullptr;
  Str *S_load_file = nullptr, *S_dump_file = nullptr, *S_load_string = nullptr, *S_dump_string = nullptr;
  Str *S_glob = nullptr, *S_combo = nullptr;
  enum : uint8_t { VC_NONE = 0, VC_COPY_OUT = 1, VC_COPY_IN = 2 };
  inline bool is_vc_field_name(Str* f) const {
    return f == S_dump_file || f == S_dump_string ||
           f == S_load_file || f == S_load_string ||
           f == S_glob || f == S_combo;
  }
  inline uint8_t vc_flags_for_ns(uint8_t ns, Str* f) const {
    if (ns == 1) {
      if (f == S_dump_file || f == S_dump_string) return VC_COPY_OUT;
      if (f == S_load_file || f == S_load_string) return VC_COPY_IN;
    } else if (ns == 2) {
      if (f == S_glob) return VC_COPY_IN;
    } else if (ns == 3) {
      if (f == S_combo) return VC_COPY_OUT;
    }
    return VC_NONE;
  }
  uint8_t resolve_host_ns(Tab* t) {
    if (!t || t->host_ref == 0) return 0;
    if (t->host_ns != 0) return t->host_ns;
    int top0 = lua_gettop(L);
    const char* names[3] = {"json", "fs", "imgui"};
    for (int i = 0; i < 3; i++) {
      FL_NOGC(L, lua_getglobal(L, names[i]));
      if (lua_type(L, -1) == TTAB && lua_topointer(L, -1) == t->host_ptr) {
        lua_settop(L, top0);
        t->host_ns = (uint8_t)(i + 1);
        return t->host_ns;
      }
      pop(L, 1);
    }
    lua_settop(L, top0);
    t->host_ns = 4;
    return 4;
  }

  __attribute__((noinline)) void grow_arena(size_t need) {
    size_t csz = need > ARENA_CHUNK ? ((need + 4095) & ~4095ULL) : ARENA_CHUNK;
    arena = (char*)malloc(csz);
    arena_chunks.push_back(arena);
    arena_pos = 0;
  }
  inline void* bump(size_t sz) {
    sz = (sz + 15) & ~15ULL;
    if (__builtin_expect(arena_pos + sz > ARENA_CHUNK, 0)) grow_arena(sz);
    void* p = arena + arena_pos;
    arena_pos += sz;
    return p;
  }

  static inline uint32_t hash_str_bytes(const char* s, size_t len) {
    uint64_t h64 = 14695981039346656037ULL;
    size_t i = 0;
    for (; i + 8 <= len; i += 8) {
      uint64_t w; memcpy(&w, s + i, 8);
      h64 ^= w; h64 *= 1099511628211ULL;
    }
    for (; i < len; i++) { h64 ^= (uint8_t)s[i]; h64 *= 1099511628211ULL; }
    uint32_t h = (uint32_t)(h64 ^ (h64 >> 32));
    return h ? h : 1;
  }
  __attribute__((noinline)) void intern_rehash() {
    uint32_t ncap = !str_cap ? 4096 : (str_cnt * 4 >= str_cap ? str_cap * 2 : str_cap);
    Str** nt = (Str**)calloc(ncap, sizeof(Str*));
    uint32_t m = ncap - 1;
    Str* tomb = str_tomb();
    for (uint32_t i = 0; i < str_cap; i++) if (str_tab[i] && str_tab[i] != tomb) {
      uint32_t idx = str_tab[i]->hash & m;
      while (nt[idx]) idx = (idx + 1) & m;
      nt[idx] = str_tab[i];
    }
    free(str_tab); str_tab = nt; str_cap = ncap; str_tombs = 0;
  }
  inline Str* intern_const(const char* s, size_t len) {
    uint32_t h = hash_str_bytes(s, len);
    if (__builtin_expect((str_cnt + str_tombs) * 2 >= str_cap, 0)) intern_rehash();
    Str* tomb = str_tomb();
    uint32_t m = str_cap - 1, idx = h & m, first_tomb = UINT32_MAX;
    while (Str* cur = str_tab[idx]) {
      if (cur == tomb) { if (first_tomb == UINT32_MAX) first_tomb = idx; }
      else if (cur->hash == h && cur->len == len && (len == 0 || memcmp(cur->data, s, len) == 0)) {
        if (cur->gen != 3 && cur->age != 255) { cur->age = 255; pinned_strs.push_back(cur); }
        return cur;
      }
      idx = (idx + 1) & m;
    }
    uint32_t ins = (first_tomb != UINT32_MAX) ? first_tomb : idx;
    if (first_tomb != UINT32_MAX) str_tombs--;
    Str* ns = (Str*)bump(offsetof(Str, data) + len + 1);
    ns->next = nullptr; ns->kind = GC_STR; ns->mark = 1; ns->gen = 3; ns->age = 255;
    ns->len = (uint32_t)len; ns->hash = h;
    if (len) memcpy(ns->data, s, len);
    ns->data[len] = '\0';
    str_tab[ins] = ns; str_cnt++;
    return ns;
  }
  inline Str* intern_const(const char* s) { return intern_const(s, strlen(s)); }
  inline Str* intern(const char* s, size_t len) {
    uint32_t h = hash_str_bytes(s, len);
    if (__builtin_expect((str_cnt + str_tombs) * 2 >= str_cap, 0)) intern_rehash();
    Str* tomb = str_tomb();
    uint32_t m = str_cap - 1, idx = h & m, first_tomb = UINT32_MAX;
    while (Str* cur = str_tab[idx]) {
      if (cur == tomb) { if (first_tomb == UINT32_MAX) first_tomb = idx; }
      else if (cur->hash == h && cur->len == len && (len == 0 || memcmp(cur->data, s, len) == 0)) return cur;
      idx = (idx + 1) & m;
    }
    uint32_t ins = (first_tomb != UINT32_MAX) ? first_tomb : idx;
    if (first_tomb != UINT32_MAX) str_tombs--;
    Str* ns = (Str*)alloc_buf(str_alloc_bytes((uint32_t)len));
    ns->next = young_head; ns->kind = GC_STR; ns->mark = 0; ns->gen = 0; ns->age = 0;
    young_head = ns; young_allocs += (len > 256 ? 4u : 1u);
    ns->len = (uint32_t)len; ns->hash = h;
    if (len) memcpy(ns->data, s, len);
    ns->data[len] = '\0';
    str_tab[ins] = ns; str_cnt++;
    return ns;
  }
  inline Str* intern_cstr_fast(const char* s) {
    uintptr_t p = (uintptr_t)s;
    uint32_t h = (uint32_t)((p >> 4) ^ (p >> 12)) & 1023;
    CStrCache& e = cstr_cache[h];
    if (__builtin_expect(e.ptr == s && e.str != nullptr, 1)) {
      Str* st = e.str;
      const char* a = s; const char* b = st->data;
      while (*a == *b) {
        if (*a == '\0') return st;
        a++; b++;
      }
    }
    Str* r = intern(s, strlen(s));
    e.ptr = s; e.str = r;
    return r;
  }
  static inline bool is_gc_val(Val v) {
    uint32_t tag = (uint32_t)(v >> 48);
    return tag >= 0xFFFA && tag != 0xFFFD;
  }
  inline void wb_obj(GCHdr* o) {
    if (__builtin_expect(o->gen == 1, 0)) { o->gen = 2; dirty_old.push_back(o); }
  }
  inline void wb_val(GCHdr* o, Val v) {
    if (__builtin_expect(o->gen == 1 && is_gc_val(v) && ((GCHdr*)as_ptr(v))->gen == 0, 0)) {
      o->gen = 2; dirty_old.push_back(o);
    }
  }
  inline Str* intern(const char* s) { return intern(s, strlen(s)); }
  inline Val make_str(const char* s, size_t len) { return make_ptr(TAG_STR, intern(s, len)); }
  inline Val make_str(const char* s) { return make_ptr(TAG_STR, intern(s, strlen(s))); }

  inline Val make_int(int64_t i) {
    int64_t hi = i >> 47;
    if (hi == 0 || hi == -1) return TAG_INT | ((uint64_t)i & PAYLOAD_MASK);
    Box* b = alloc_box(BOX_BIGINT); b->bi = i; return make_ptr(TAG_BOX, b);
  }
  inline Val make_const_int(int64_t i) {
    int64_t hi = i >> 47;
    if (hi == 0 || hi == -1) return TAG_INT | ((uint64_t)i & PAYLOAD_MASK);
    Box* b = (Box*)bump(32);
    b->next = nullptr; b->kind = BOX_BIGINT; b->mark = 1; b->gen = 3; b->age = 0;
    b->bi = i;
    return make_ptr(TAG_BOX, b);
  }
  inline bool is_int(Val v) const {
    if (is_int48(v)) return true;
    return is_box(v) && as_box(v)->kind == BOX_BIGINT;
  }
  inline int64_t as_int(Val v) const {
    if (is_int48(v)) return as_int48(v);
    return as_box(v)->bi;
  }
  inline bool is_num(Val v) const { return is_flt(v) || is_int(v); }
  inline double to_num(Val v) const { return is_flt(v) ? as_flt(v) : (double)as_int(v); }

  inline Tab* alloc_tab(uint32_t acap_hint = 0, uint32_t hcap_hint = 0) {
    Tab* t;
    if (fl_tab) { t = (Tab*)fl_tab; fl_tab = *(void**)t; }
    else t = (Tab*)bump(sizeof(Tab));
    t->next = young_head; t->kind = GC_TAB; t->mark = 0; t->gen = 0; t->age = 0; young_head = t; young_allocs++;
    t->mt = nullptr; t->is_env = false; t->flags = 0; t->host_ns = 0; t->ver = 0; t->pinned_mask = 0; t->host_ref = 0; t->host_ptr = nullptr; t->asize = 0; t->hcount = 0;
    if (acap_hint <= 8) {
      t->arr = t->small_arr; t->acap = 8;
      for (int i = 0; i < 8; i++) t->small_arr[i] = V_NIL;
    } else {
      uint32_t ac = 16; while (ac < acap_hint) ac <<= 1;
      t->arr = (Val*)alloc_buf(ac * sizeof(Val));
      for (uint32_t i = 0; i < ac; i++) t->arr[i] = V_NIL;
      t->acap = ac;
    }
    if (hcap_hint <= 8) {
      t->entries = t->small; t->hcap = 8;
      for (int i = 0; i < 8; i++) t->small[i].key = V_NIL;
    } else {
      uint32_t hc = 16; while (hc < hcap_hint) hc <<= 1;
      t->entries = (Entry*)alloc_buf(hc * sizeof(Entry));
      for (uint32_t i = 0; i < hc; i++) t->entries[i].key = V_NIL;
      t->hcap = hc;
    }
    return t;
  }

  inline Box* alloc_box(GCKind k) {
    Box* b;
    if (k == BOX_MAT4) {
      if (fl_box80) { b = (Box*)fl_box80; fl_box80 = *(void**)b; }
      else b = (Box*)bump(sizeof(Box));
    } else {
      if (fl_box32) { b = (Box*)fl_box32; fl_box32 = *(void**)b; }
      else b = (Box*)bump(32);
    }
    b->next = young_head; b->kind = k; b->mark = 0; b->gen = 0; b->age = 0; b->extra = 0; young_head = b; young_allocs++;
    return b;
  }

  inline Upval* alloc_upv(Val* loc) {
    Upval* u;
    if (fl_upv) { u = (Upval*)fl_upv; fl_upv = *(void**)u; }
    else u = (Upval*)bump(sizeof(Upval));
    u->next = young_head; u->kind = GC_UPVAL; u->mark = 0; u->gen = 0; u->age = 0; young_head = u; young_allocs++;
    u->loc = loc; u->closed = V_NIL; u->next_open = nullptr;
    return u;
  }

  inline Clos* alloc_clos(Proto* p) {
    uint32_t n = p->nup;
    Clos* c;
    if (n <= 8 && fl_clos[n]) { c = (Clos*)fl_clos[n]; fl_clos[n] = *(void**)c; }
    else c = (Clos*)bump(sizeof(Clos) + (n > 1 ? (n - 1) * sizeof(Upval*) : 0));
    c->next = young_head; c->kind = GC_CLOS; c->mark = 0; c->gen = 0; c->age = 0; young_head = c; young_allocs++;
    c->p = p; c->nup = n;
    return c;
  }

  // Weak object reference cache (ObjBox allocated in young_head so dead per-frame objects release promptly!)
  struct ObjCacheEntry { void* k; ObjBox* v; };
  ObjCacheEntry* obj_cache = nullptr;
  uint32_t obj_cache_cap = 0;
  uint32_t obj_cache_cnt = 0;
  uint32_t obj_cache_tombs = 0;
  struct StaticUDEntry { const void* k; Box* v; };
  StaticUDEntry* sud_cache = nullptr;
  uint32_t sud_cap = 0;
  uint32_t sud_cnt = 0;

  void sud_rehash(uint32_t ncap) {
    StaticUDEntry* nt = (StaticUDEntry*)calloc(ncap, sizeof(StaticUDEntry));
    uint32_t m = ncap - 1;
    for (uint32_t i = 0; i < sud_cap; i++) {
      if (sud_cache[i].k) {
        uint32_t h = (uint32_t)(((uintptr_t)sud_cache[i].k >> 4) * 2654435761u) & m;
        while (nt[h].k) h = (h + 1) & m;
        nt[h] = sud_cache[i];
      }
    }
    free(sud_cache); sud_cache = nt; sud_cap = ncap;
  }
  inline Box* sud_get(const void* k) {
    uint32_t m = sud_cap - 1;
    uint32_t h = (uint32_t)(((uintptr_t)k >> 4) * 2654435761u) & m;
    for (;;) {
      const void* ek = sud_cache[h].k;
      if (__builtin_expect(ek == k, 1)) return sud_cache[h].v;
      if (!ek) return nullptr;
      h = (h + 1) & m;
    }
  }
  void sud_put(const void* k, Box* b) {
    if ((sud_cnt + 1) * 4 >= sud_cap * 3) sud_rehash(sud_cap * 2);
    uint32_t m = sud_cap - 1;
    uint32_t h = (uint32_t)(((uintptr_t)k >> 4) * 2654435761u) & m;
    while (sud_cache[h].k && sud_cache[h].k != k) h = (h + 1) & m;
    if (!sud_cache[h].k) sud_cnt++;
    sud_cache[h] = {k, b};
  }

  void obj_cache_rehash(uint32_t ncap) {
    ObjCacheEntry* nt = (ObjCacheEntry*)calloc(ncap, sizeof(ObjCacheEntry));
    uint32_t m = ncap - 1, cnt = 0;
    for (uint32_t i = 0; i < obj_cache_cap; i++) {
      void* k = obj_cache[i].k;
      if (k && k != (void*)1) {
        uint32_t h = (uint32_t)(((uintptr_t)k >> 4) * 2654435761u) & m;
        while (nt[h].k) h = (h + 1) & m;
        nt[h] = obj_cache[i]; cnt++;
      }
    }
    free(obj_cache); obj_cache = nt; obj_cache_cap = ncap; obj_cache_cnt = cnt; obj_cache_tombs = 0;
  }
  inline void obj_cache_remove(void* o, ObjBox* b) {
    if (!obj_cache_cap) return;
    uint32_t m = obj_cache_cap - 1;
    uint32_t h = (uint32_t)(((uintptr_t)o >> 4) * 2654435761u) & m;
    for (;;) {
      void* k = obj_cache[h].k;
      if (!k) return;
      if (k == o) {
        if (obj_cache[h].v == b) { obj_cache[h].k = (void*)1; obj_cache[h].v = nullptr; obj_cache_cnt--; obj_cache_tombs++; }
        return;
      }
      h = (h + 1) & m;
    }
  }
  __attribute__((noinline)) Val make_obj_from_stack(void* o, int ud_idx, int16_t mt_idx) {
    if (!o) return V_NIL;
    uint32_t m = obj_cache_cap - 1;
    uint32_t h = (uint32_t)(((uintptr_t)o >> 4) * 2654435761u) & m;
    uint32_t first_tomb = UINT32_MAX;
    for (;;) {
      void* k = obj_cache[h].k;
      if (__builtin_expect(k == o, 1)) return make_ptr(TAG_OBJ, obj_cache[h].v);
      if (!k) break;
      if (k == (void*)1 && first_tomb == UINT32_MAX) first_tomb = h;
      h = (h + 1) & m;
    }
    if ((obj_cache_cnt + obj_cache_tombs + 1) * 4 >= obj_cache_cap * 3) {
      uint32_t ncap = (obj_cache_cnt * 4 >= obj_cache_cap) ? obj_cache_cap * 2 : obj_cache_cap;
      obj_cache_rehash(ncap);
      m = obj_cache_cap - 1;
      h = (uint32_t)(((uintptr_t)o >> 4) * 2654435761u) & m;
      while (obj_cache[h].k) h = (h + 1) & m;
      first_tomb = UINT32_MAX;
    }
    uint32_t dst_slot = (first_tomb != UINT32_MAX) ? first_tomb : h;
    if (first_tomb != UINT32_MAX) obj_cache_tombs--;
    int href = LUA_NOREF;
    lua_pushvalue(L, ud_idx);
    FL_NOGC(L, href = luaL_ref(L, REG));
    ObjBox* b;
    if (fl_box32) { b = (ObjBox*)fl_box32; fl_box32 = *(void**)b; }
    else b = (ObjBox*)bump(32);
    // Place ObjBox in young_head so transient per-frame objects are collected promptly on minor GC (lifetime.lua)!
    b->next = young_head; b->kind = GC_OBJ; b->mark = 0; b->gen = 0; b->age = 0;
    b->o = o; b->host_ref = href; b->mt_idx = mt_idx; b->_pad = 0;
    young_head = b; young_allocs += 2;
    obj_cache[dst_slot] = {o, b};
    obj_cache_cnt++;
    return make_ptr(TAG_OBJ, b);
  }
  __attribute__((noinline)) Val make_obj_slow(void* o, uint32_t h, uint32_t first_tomb) {
    if (!rf.push_managed_obj(L, o)) { pop(L, 1); return V_NIL; }
    int mt_idx = rf.find_obj_mt(RFBridge::ud_mt(L, -1));
    if (mt_idx < 0) mt_idx = rf.learn_obj_mt(L, -1);
    if (mt_idx < 0) {
      int href = LUA_NOREF;
      FL_NOGC(L, href = luaL_ref(L, REG));
      return make_host(href);
    }
    Val rv = make_obj_from_stack(o, lua_gettop(L), (int16_t)mt_idx);
    pop(L, 1);
    (void)h; (void)first_tomb;
    return rv;
  }
  __attribute__((always_inline)) inline Val make_obj(void* o) {
    if (__builtin_expect(!o, 0)) return V_NIL;
    uint32_t m = obj_cache_cap - 1;
    uint32_t h = (uint32_t)(((uintptr_t)o >> 4) * 2654435761u) & m;
    uint32_t first_tomb = UINT32_MAX;
    for (;;) {
      void* k = obj_cache[h].k;
      if (__builtin_expect(k == o, 1)) return make_ptr(TAG_OBJ, obj_cache[h].v);
      if (!k) break;
      if (k == (void*)1 && first_tomb == UINT32_MAX) first_tomb = h;
      h = (h + 1) & m;
    }
    return make_obj_slow(o, h, first_tomb);
  }

  inline Val make_vec3(const float* v) { Box* b = alloc_box(BOX_VEC3); memcpy(b->v, v, 12); return make_ptr(TAG_BOX, b); }
  inline Val make_vec4(const float* v) { Box* b = alloc_box(BOX_VEC4); memcpy(b->v, v, 16); return make_ptr(TAG_BOX, b); }
  inline Val make_quat(const float* v) { Box* b = alloc_box(BOX_QUAT); memcpy(b->v, v, 16); return make_ptr(TAG_BOX, b); }
  inline Val make_mat4(const float* v) { Box* b = alloc_box(BOX_MAT4); memcpy(b->v, v, 64); return make_ptr(TAG_BOX, b); }
  inline Box* alloc_old_box32(GCKind k) {
    Box* b;
    if (fl_box32) { b = (Box*)fl_box32; fl_box32 = *(void**)b; }
    else b = (Box*)bump(32);
    b->next = old_head; b->kind = k; b->mark = 0; b->gen = 1; b->age = 1;
    old_head = b; old_count++;
    return b;
  }
  inline Val make_def_from_stack(GCKind k, void* ptr, int ud_idx) {
    if (!ptr) return V_NIL;
    if (Box* b = sud_get(ptr)) {
      if (b->def.host_ref == 0 && ud_idx != 0) {
        lua_pushvalue(L, ud_idx);
        FL_NOGC(L, b->def.host_ref = luaL_ref(L, REG));
      }
      return make_ptr(TAG_BOX, b);
    }
    Box* b = alloc_old_box32(k);
    b->def.ptr = ptr;
    b->def.host_ref = 0;
    if (ud_idx != 0) {
      lua_pushvalue(L, ud_idx);
      FL_NOGC(L, b->def.host_ref = luaL_ref(L, REG));
    }
    sud_put(ptr, b);
    return make_ptr(TAG_BOX, b);
  }
  inline Val make_host(int ref) { Box* b = alloc_box(BOX_HOST); b->host_ref = ref; return make_ptr(TAG_BOX, b); }

  // Real REFramework value decoder from raw SDK return / field bytes
  Val rf_val_from_bytes(RFBridge::RFKind k, const uint8_t* d, bool is_method) {
    switch (k) {
      case RFBridge::RFK_BOOL: return *(const uint8_t*)d ? V_TRUE : V_FALSE;
      case RFBridge::RFK_I8:   return make_int(*(const int8_t*)d);
      case RFBridge::RFK_U8:   return make_int(*(const uint8_t*)d);
      case RFBridge::RFK_I16:  return make_int(*(const int16_t*)d);
      case RFBridge::RFK_U16:  return make_int(*(const uint16_t*)d);
      case RFBridge::RFK_I32:  return make_int(*(const int32_t*)d);
      case RFBridge::RFK_U32:  return make_int(*(const uint32_t*)d);
      case RFBridge::RFK_I64:  return make_int(*(const int64_t*)d);
      case RFBridge::RFK_F32:  return make_flt(is_method ? *(const double*)d : (double)*(const float*)d);
      case RFBridge::RFK_F64:  return make_flt(*(const double*)d);
      case RFBridge::RFK_STR: {
        const char* s = *(const char* const*)d;
        if (!s) return V_NIL;
        std::string u8;
        if (!RFBridge::safe_read_utf16(s, rf.str_data, u8)) {
          raise("access violation reading a game string");
          return V_NIL;
        }
        return make_str(u8.data(), u8.size());
      }
      case RFBridge::RFK_VEC3: return make_vec3((const float*)d);
      case RFBridge::RFK_VEC4: return make_vec4((const float*)d);
      case RFBridge::RFK_QUAT: return make_quat((const float*)d);
      case RFBridge::RFK_OBJ:  return make_obj(*(void* const*)d);
      default: return V_NIL;
    }
  }

  bool rf_pack_args(const RFMethodEntry* e, const Val* args, int nargs, void* out_a[8], float vec_buf[8][4]) const {
    for (int i = 0; i < nargs; i++) {
      Val v = args[i];
      if (v == V_NIL || v == V_FALSE) { out_a[i] = nullptr; continue; }
      if (v == V_TRUE) { out_a[i] = (void*)1; continue; }
      if (is_int(v)) {
        int64_t iv = as_int(v);
        if (RFBridge::g_typed_numbers && e->param_kind[i] == RFBridge::RFP_FLOATING) {
          double d = (double)iv; memcpy(&out_a[i], &d, 8);
        } else {
          out_a[i] = (void*)(intptr_t)iv;
        }
        continue;
      }
      if (is_flt(v)) {
        double d = as_flt(v);
        if (RFBridge::g_typed_numbers && e->param_kind[i] == RFBridge::RFP_INTEGRAL) {
          if (!(d > -9.2e18 && d < 9.2e18)) return false;
          out_a[i] = (void*)(intptr_t)(int64_t)d;
        } else {
          memcpy(&out_a[i], &d, 8);
        }
        continue;
      }
      if (is_obj(v)) {
        if (e->param_kind[i] != RFBridge::RFP_OTHER) return false;
        out_a[i] = as_obj(v);
        continue;
      }
      if (is_box(v)) {
        Box* b = as_box(v);
        if (b->kind == BOX_VEC3) {
          const float* fv = box_floats(b);
          vec_buf[i][0] = fv[0]; vec_buf[i][1] = fv[1]; vec_buf[i][2] = fv[2]; vec_buf[i][3] = 0.f;
          out_a[i] = vec_buf[i];
          continue;
        }
        if (b->kind == BOX_VEC4 || b->kind == BOX_QUAT) {
          memcpy(vec_buf[i], box_floats(b), 16);
          out_a[i] = vec_buf[i];
          continue;
        }
      }
      return false;
    }
    return true;
  }

  // Returns true if handled (either succeeded with result in out_res or raised vm->err); returns false to fall back to host Lua.
  bool rf_try_invoke_method(RFMethodEntry* e, void* self, const Val* margs, int n_margs, Val& out_res) {
    if (!e || !e->fast_ok || n_margs != (int)e->nparams) return false;
    if (e->ret_kind == RFBridge::RFK_VOID && !e->void_learned) return false; // learn void return value via host once
    void* a[8] = {};
    alignas(16) float vec_buf[8][4];
    if (!rf_pack_args(e, margs, n_margs, a, vec_buf)) return false;
    RFBridge::InvokeResult ret;
    memset(&ret, 0, 136);
    auto res = RFBridge::g_sdk->method->invoke(e->h, self, a, (unsigned)(n_margs * sizeof(void*)), &ret, sizeof(ret));
    if (res == REFRAMEWORK_ERROR_EXCEPTION) {
      raise_val(make_str("lua: error: Invoke threw an exception"));
      return true;
    }
    if (res != REFRAMEWORK_ERROR_NONE) {
      e->fast_ok = false;
      return false;
    }
    rf.n_fast_calls++;
    if (e->ret_kind == RFBridge::RFK_VOID) {
      out_res = e->void_val;
      return true;
    }
    out_res = rf_val_from_bytes(e->ret_kind, ret.bytes, true);
    return true;
  }

  // Safe host fallback for obj:method(...) / def:method(...) / obj[key]
  Val host_gettable_val(Val obj, Val key) {
    if (!RFBridge::host_room(L)) { raise("C stack overflow"); return V_NIL; }
    int top0 = lua_gettop(L);
    push_to_host(L, obj);
    push_to_host(L, key);
    if (rf.safe_gettable(L) != 0) {
      Val ev = from_host(L, -1);
      lua_settop(L, top0);
      raise_val(ev);
      return V_NIL;
    }
    Val res = from_host(L, -1);
    lua_settop(L, top0);
    return res;
  }

  void host_settable_val(Val obj, Val key, Val val) {
    if (!RFBridge::host_room(L)) { raise("C stack overflow"); return; }
    int top0 = lua_gettop(L);
    push_to_host(L, obj);
    push_to_host(L, key);
    push_to_host(L, val);
    if (rf.safe_settable(L) != 0) {
      Val ev = from_host(L, -1);
      lua_settop(L, top0);
      raise_val(ev);
      return;
    }
    lua_settop(L, top0);
  }

  int host_invoke_method_fallback(Val recv, const char* method_name, Val* args, int nargs, Val* dst, int nret, RFMethodEntry* learn_void = nullptr) {
    if (!RFBridge::host_room(L)) { raise("C stack overflow"); return 0; }
    rf.n_host_fallbacks++;
    int top0 = lua_gettop(L);
    push_to_host(L, recv);
    FL_NOGC(L, lua_pushstring(L, method_name));
    if (rf.safe_gettable(L) != 0) {
      Val ev = from_host(L, -1);
      lua_settop(L, top0);
      raise_val(ev);
      return 0;
    }
    for (int i = 0; i < nargs; i++) push_to_host(L, args[i]);
    int want = (nret >= 0) ? nret : -1;
    if (learn_void && want == 0) want = 1;
    if (rf.pcall(L, nargs, want) != 0) {
      Val ev = from_host(L, -1);
      lua_settop(L, top0);
      raise_val(ev);
      return 0;
    }
    int got = lua_gettop(L) - top0;
    if (learn_void && !learn_void->void_learned) {
      learn_void->void_val = (got >= 1) ? from_host(L, top0 + 1) : V_NIL;
      learn_void->void_learned = true;
    }
    if (nret == 0) { lua_settop(L, top0); return 0; }
    if (nret < 0) {
      for (int i = 0; i < got; i++) dst[i] = from_host(L, top0 + 1 + i);
      lua_settop(L, top0);
      return got;
    }
    for (int i = 0; i < nret; i++) dst[i] = (i < got) ? from_host(L, top0 + 1 + i) : V_NIL;
    lua_settop(L, top0);
    return nret;
  }

  int host_call_ud_fallback(Val ud_fn, Val* args, int nargs, Val* dst, int nret, RFMethodEntry* learn_void = nullptr) {
    if (!RFBridge::host_room(L)) { raise("C stack overflow"); return 0; }
    rf.n_host_fallbacks++;
    int top0 = lua_gettop(L);
    push_to_host(L, ud_fn);
    for (int i = 0; i < nargs; i++) push_to_host(L, args[i]);
    int want = (nret >= 0) ? nret : -1;
    if (learn_void && want == 0) want = 1;
    if (rf.pcall(L, nargs, want) != 0) {
      Val ev = from_host(L, -1);
      lua_settop(L, top0);
      raise_val(ev);
      return 0;
    }
    int got = lua_gettop(L) - top0;
    if (learn_void && !learn_void->void_learned) {
      learn_void->void_val = (got >= 1) ? from_host(L, top0 + 1) : V_NIL;
      learn_void->void_learned = true;
    }
    if (nret == 0) { lua_settop(L, top0); return 0; }
    if (nret < 0) {
      for (int i = 0; i < got; i++) dst[i] = from_host(L, top0 + 1 + i);
      lua_settop(L, top0);
      return got;
    }
    for (int i = 0; i < nret; i++) dst[i] = (i < got) ? from_host(L, top0 + 1 + i) : V_NIL;
    lua_settop(L, top0);
    return nret;
  }

  // ---- Table operations ----
  static inline uint32_t hash_int64(int64_t i) {
    uint64_t x = (uint64_t)i;
    x ^= x >> 33; x *= 0xff51afd7ed558ccdULL; x ^= x >> 33;
    return (uint32_t)x;
  }
  static inline uint32_t val_hash(Val k) {
    if (is_str(k)) return as_str(k)->hash;
    if (is_int48(k)) return hash_int64(as_int48(k));
    if (is_box(k)) {
      Box* b = as_box(k);
      if (b->kind == BOX_BIGINT) return hash_int64(b->bi);
      if (b->kind == BOX_LUD) return hash_int64((int64_t)(uintptr_t)b->def.ptr);
    }
    uint64_t x = k;
    x ^= x >> 33; x *= 0xff51afd7ed558ccdULL; x ^= x >> 33;
    return (uint32_t)x;
  }
  static inline bool key_eq(Val a, Val b) {
    if (a == b) return true;
    if (is_box(a) && is_box(b)) {
      Box *ba = as_box(a), *bb = as_box(b);
      if (ba->kind == BOX_BIGINT && bb->kind == BOX_BIGINT) return ba->bi == bb->bi;
      if (ba->kind == BOX_LUD && bb->kind == BOX_LUD) return ba->def.ptr == bb->def.ptr;
    }
    return false;
  }
  inline Val norm_key(Val k) {
    if (is_flt(k)) {
      double d = as_flt(k);
      if (d == 0.0) return make_int(0);
      if (d >= -9223372036854775808.0 && d < 9223372036854775808.0) {
        int64_t i = (int64_t)d;
        if ((double)i == d) return make_int(i);
      }
    }
    return k;
  }
  void tab_rehash(Tab* t, uint32_t ncap) {
    Entry* ne = (Entry*)alloc_buf(ncap * sizeof(Entry));
    for (uint32_t i = 0; i < ncap; i++) ne[i].key = V_NIL;
    uint32_t nm = ncap - 1, cnt = 0;
    for (uint32_t i = 0; i < t->hcap; i++) {
      Val k = t->entries[i].key;
      if (k != V_NIL && k != V_DEADKEY && t->entries[i].val != V_NIL) {
        uint32_t idx = val_hash(k) & nm;
        while (ne[idx].key != V_NIL) idx = (idx + 1) & nm;
        ne[idx] = t->entries[i]; cnt++;
      }
    }
    if (t->entries != t->small) free_buf(t->entries, t->hcap * sizeof(Entry));
    t->entries = ne; t->hcap = ncap; t->hcount = cnt;
  }
  // {a, nil, c}, {...} and {f()} make an array of exactly n slots in Lua 5.4, so #t is n when the last value is not nil.
  void tab_exact_arr(Tab* t, uint32_t n) {
    if (t->acap == n || t->asize != 0 || (n > t->acap && t->hcount != 0)) { if (n > t->acap) tab_grow_arr(t, n); return; }
    if (t->arr != t->small_arr) free_buf(t->arr, t->acap * sizeof(Val));
    if (n <= 8) t->arr = t->small_arr; else t->arr = (Val*)alloc_buf(n * sizeof(Val));
    for (uint32_t i = 0; i < n; i++) t->arr[i] = V_NIL;
    t->acap = n;
  }
  void tab_grow_arr(Tab* t, uint32_t need) {
    uint32_t old_acap = t->acap;
    uint32_t nc = old_acap ? old_acap * 2 : 8;
    while (nc < need) nc <<= 1;
    Val* na = (Val*)alloc_buf(nc * sizeof(Val));
    if (old_acap > 0) memcpy(na, t->arr, old_acap * sizeof(Val));
    if (t->arr && t->arr != t->small_arr) free_buf(t->arr, old_acap * sizeof(Val));
    for (uint32_t i = old_acap; i < nc; i++) na[i] = V_NIL;
    t->arr = na; t->acap = nc;
    // Migrate any existing integer hash keys in (old_acap, nc] into the array part!
    if (t->hcount > 0) {
      bool migrated = false;
      for (uint32_t i = 0; i < t->hcap; i++) {
        Val ek = t->entries[i].key;
        if (ek != V_NIL && ek != V_DEADKEY && is_int(ek)) {
          int64_t k = as_int(ek);
          if (k > (int64_t)old_acap && k <= (int64_t)nc) {
            Val ev = t->entries[i].val;
            if (ev != V_NIL) {
              t->arr[k - 1] = ev;
              if ((uint32_t)k > t->asize) t->asize = (uint32_t)k;
            }
            t->entries[i].key = V_NIL;
            t->entries[i].val = V_NIL;
            migrated = true;
          }
        }
      }
      if (migrated) tab_compact_hash(t);
    }
  }
  const TString* get_host_short_ts(Str* s) {
    if (!s || s->len > LUAI_MAXSHORTLEN) return nullptr;
    auto it = str_to_host_ts.find(s);
    if (it != str_to_host_ts.end()) return it->second;
    if (host_str_pin_ref == LUA_NOREF) return nullptr;
    int top0 = lua_gettop(L);
    const TString* ts = nullptr;
    FL_NOGC(L,
      lua_rawgeti(L, REG, host_str_pin_ref);
      lua_pushlstring(L, s->data, s->len);
      ts = tsvalue(s2v(L->top - 1));
      if (ts && ts->tt == LUA_VSHRSTR) {
        lua_pushboolean(L, 1);
        lua_rawset(L, -3);
      } else {
        ts = nullptr;
      }
    );
    lua_settop(L, top0);
    if (!ts) return nullptr;
    if (s->gen != 3 && s->age != 255) { s->age = 255; pinned_strs.push_back(s); }
    str_to_host_ts[s] = ts;
    return ts;
  }

  inline bool decode_host_tval_fast(const TValue* tv, Val& out) {
    uint8_t tt = tv->tt_;
    if (tt == LUA_VNUMFLT) { out = make_flt(tv->value_.n); return true; }
    if (tt == LUA_VNUMINT) { out = make_int(tv->value_.i); return true; }
    if (tt == LUA_VTRUE)   { out = V_TRUE; return true; }
    if (tt == LUA_VFALSE)  { out = V_FALSE; return true; }
    if ((tt & 0x0F) == LUA_TNIL) { out = V_NIL; return true; }
    if (tt == ctb(LUA_VCCL)) {
      CClosure* cc = clCvalue(tv);
      if (cc->f == vm_trampoline && cc->nupvalues >= 1 && ttisfulluserdata(&cc->upvalue[0])) {
        ClosPin* pin = (ClosPin*)getudatamem(uvalue(&cc->upvalue[0]));
        if (pin && pin->vm == this && pin->cl) { out = make_ptr(TAG_CLOS, pin->cl); return true; }
      }
      if (cc->f == vm_cfn_trampoline && cc->nupvalues >= 2 && ttisinteger(&cc->upvalue[1])) {
        out = make_cfn((NativeId)ivalue(&cc->upvalue[1])); return true;
      }
      if (cc->f == vm_box_call_trampoline && cc->nupvalues >= 1 && ttisfulluserdata(&cc->upvalue[0])) {
        BoxPin* pin = (BoxPin*)getudatamem(uvalue(&cc->upvalue[0]));
        if (pin && pin->vm == this && pin->b) { out = make_ptr(TAG_BOX, pin->b); return true; }
      }
      return false;
    }
    if (tt == ctb(LUA_VTABLE)) {
      if (Tab* t = lookup_host_tab(hvalue(tv))) { out = make_ptr(TAG_TAB, t); return true; }
      return false;
    }
    return false;
  }

  inline bool read_host_g_ic(IC* ic, Val& out) {
    Table* h = rf.host_g;
    if (__builtin_expect(h && !G->mt && !h->metatable && ic && ic->hg_node != nullptr &&
        ic->hg_base == h->node && ic->hg_lsz == h->lsizenode, 1)) {
      Node* n = ic->hg_node;
      if (__builtin_expect(keyisshrstr(n) && keystrval(n) == ic->hg_key, 1)) {
        return decode_host_tval_fast(&n->i_val, out);
      }
    }
    return false;
  }

  inline bool write_host_g_ic(IC* ic, Val val) {
    Table* h = rf.host_g;
    if (__builtin_expect(h && !G->mt && !h->metatable && ic && ic->hg_node != nullptr &&
        ic->hg_base == h->node && ic->hg_lsz == h->lsizenode, 1)) {
      Node* n = ic->hg_node;
      if (__builtin_expect(keyisshrstr(n) && keystrval(n) == ic->hg_key, 1)) {
        if (is_flt(val)) { setfltvalue(&n->i_val, as_flt(val)); return true; }
        if (is_int48(val)) { setivalue(&n->i_val, as_int48(val)); return true; }
        if (val == V_TRUE) { setbtvalue(&n->i_val); return true; }
        if (val == V_FALSE) { setbfvalue(&n->i_val); return true; }
      }
    }
    return false;
  }

  void cache_host_g_ic(Str* k, IC* ic) {
    if (!ic || !rf.host_g || !k || k->len > LUAI_MAXSHORTLEN) return;
    if (stdlib_globals.count(k)) return;
    const TString* ts = get_host_short_ts(k);
    if (!ts) return;
    Table* h = rf.host_g;
    const TValue* tv = luaH_getshortstr(h, (TString*)ts);
    Node* base = h->node;
    size_t cap = (size_t)1 << h->lsizenode;
    Node* n = (Node*)tv;
    if (n >= base && n < base + cap && keyisshrstr(n) && keystrval(n) == ts) {
      ic->hg_base = base;
      ic->hg_node = n;
      ic->hg_key = ts;
      ic->hg_lsz = h->lsizenode;
    }
  }

  __attribute__((noinline)) Val host_tab_rawget(Tab* t, Val k, IC* ic = nullptr) {
    Table* h = (Table*)t->host_ptr;
    if (__builtin_expect(h != nullptr, 1)) {
      if (is_int48(k)) {
        lua_Integer idx = as_int48(k);
        const TValue* tv = ((lua_Unsigned)idx - 1u < h->alimit) ? &h->array[idx - 1] : luaH_getint(h, idx);
        Val out;
        if (decode_host_tval_fast(tv, out)) return out;
      } else if (is_str(k) && as_str(k)->len <= LUAI_MAXSHORTLEN) {
        const TString* ts = get_host_short_ts(as_str(k));
        if (ts) {
          uint32_t cap = 1u << h->lsizenode;
          const TValue* tv = nullptr;
          if (ic && ic->slot < cap) {
            Node* n = &h->node[ic->slot];
            if (keyisshrstr(n) && keystrval(n) == ts) tv = &n->i_val;
          }
          if (!tv) {
            tv = luaH_getshortstr(h, (TString*)ts);
            if (ic) {
              Node* n = (Node*)tv;
              if (n >= h->node && n < h->node + cap && keyisshrstr(n) && keystrval(n) == ts) {
                ic->slot = (uint32_t)(n - h->node);
                ic->hg_key = ts;
              }
            }
          }
          Val out;
          if (decode_host_tval_fast(tv, out)) return out;
        }
      }
    }
    int top0 = lua_gettop(L);
    lua_rawgeti(L, REG, t->host_ref);
    if (is_str(k)) { push_host_key(L, as_str(k)); lua_rawget(L, -2); }
    else if (is_int(k)) { lua_rawgeti(L, -1, (I)as_int(k)); }
    else { push_to_host(L, k); lua_rawget(L, -2); }
    Val rv = from_host(L, -1);
    lua_settop(L, top0);
    return rv;
  }
  __attribute__((noinline)) void host_tab_rawset(Tab* t, Val k, Val v, IC* ic = nullptr) {
    if (k == V_NIL) { raise("table index is nil"); return; }
    if (is_flt(k) && as_flt(k) != as_flt(k)) { raise("table index is NaN"); return; }
    Table* h = (Table*)t->host_ptr;
    if (__builtin_expect(h != nullptr && (is_flt(v) || is_int48(v) || v == V_TRUE || v == V_FALSE), 1)) {
      TValue* slot_tv = nullptr;
      if (is_int48(k)) {
        lua_Integer idx = as_int48(k);
        if ((lua_Unsigned)idx - 1u < h->alimit) slot_tv = &h->array[idx - 1];
      } else if (is_str(k) && as_str(k)->len <= LUAI_MAXSHORTLEN) {
        const TString* ts = get_host_short_ts(as_str(k));
        if (ts) {
          uint32_t cap = 1u << h->lsizenode;
          if (ic && ic->slot < cap) {
            Node* n = &h->node[ic->slot];
            if (keyisshrstr(n) && keystrval(n) == ts) slot_tv = &n->i_val;
          }
          if (!slot_tv) {
            const TValue* tv = luaH_getshortstr(h, (TString*)ts);
            Node* n = (Node*)tv;
            if (n >= h->node && n < h->node + cap && keyisshrstr(n) && keystrval(n) == ts) {
              slot_tv = &n->i_val;
              if (ic) { ic->slot = (uint32_t)(n - h->node); ic->hg_key = ts; }
            }
          }
        }
      }
      if (slot_tv) {
        if (is_flt(v)) { setfltvalue(slot_tv, as_flt(v)); }
        else if (is_int48(v)) { setivalue(slot_tv, as_int48(v)); }
        else if (v == V_TRUE) { setbtvalue(slot_tv); }
        else { setbfvalue(slot_tv); }
        return;
      }
    }
    int top0 = lua_gettop(L);
    lua_rawgeti(L, REG, t->host_ref);
    if (is_str(k)) { push_host_key(L, as_str(k)); push_to_host(L, v); FL_NOGC(L, lua_rawset(L, -3)); }
    else if (is_int(k)) { push_to_host(L, v); FL_NOGC(L, lua_rawseti(L, -2, (I)as_int(k))); }
    else { push_to_host(L, k); push_to_host(L, v); FL_NOGC(L, lua_rawset(L, -3)); }
    lua_settop(L, top0);
  }
  __attribute__((noinline)) uint32_t host_tab_rawlen(Tab* t) {
    int top0 = lua_gettop(L);
    lua_rawgeti(L, REG, t->host_ref);
    size_t n = lua_rawlen(L, -1);
    lua_settop(L, top0);
    return (uint32_t)n;
  }
  inline Val tab_get_str(Tab* t, Val ks, uint32_t* slot_out = nullptr) {
    if (__builtin_expect(t->host_ref != 0, 0)) return host_tab_rawget(t, ks);
    uint32_t m = t->hcap - 1;
    uint32_t idx = as_str(ks)->hash & m;
    for (;;) {
      Val ek = t->entries[idx].key;
      if (ek == ks) { if (slot_out) *slot_out = idx; return t->entries[idx].val; }
      if (ek == V_NIL) return V_NIL;
      idx = (idx + 1) & m;
    }
  }
  // Guard pinned tables using exact (Tab*, key) tracking in `pinned_tab_keys`!
  // On `t->ver == 1`, `tab_bump_ver_str_slow` sets `t->ver = 2` ONLY if `ks` is actually pinned.
  // Once `t->ver == 2`, `t` is NEVER re-pinned (`t->ver <= 1` check in compile_jit).
  inline void tab_bump_ver_any(Tab* t) {
    if (__builtin_expect(t->ver == 1, 0)) { t->ver = 2; pinned_tab_keys.erase(t); }
  }
  __attribute__((noinline)) void tab_bump_ver_str_slow(Tab* t, Val ks) {
    auto it = pinned_tab_keys.find(t);
    if (it == pinned_tab_keys.end()) { t->ver = 2; return; }
    for (Val pk : it->second) {
      if (pk == ks) { t->ver = 2; pinned_tab_keys.erase(it); return; }
    }
  }
  inline void tab_bump_ver_str(Tab* t, Val ks) {
    if (__builtin_expect(t->ver == 1, 0)) {
      if (t->pinned_mask & (1ULL << (as_str(ks)->hash & 63))) tab_bump_ver_str_slow(t, ks);
    }
  }
  inline void tab_set_str(Tab* t, Val ks, Val v, uint32_t* slot_out = nullptr) {
    if (__builtin_expect(t->host_ref != 0, 0)) { host_tab_rawset(t, ks, v); return; }
    wb_val(t, ks);
    wb_val(t, v);
    if (t->hcount * 4 > t->hcap * 3) tab_rehash(t, t->hcap * 2);
    uint32_t m = t->hcap - 1;
    uint32_t idx = as_str(ks)->hash & m;
    uint32_t first_dead = UINT32_MAX;
    for (;;) {
      Val ek = t->entries[idx].key;
      if (ek == ks) {
        if (t->entries[idx].val != v) {
          t->entries[idx].val = v;
          if (t->ver == 1 && (t->pinned_mask & (1ULL << (as_str(ks)->hash & 63)))) tab_bump_ver_str_slow(t, ks);
        }
        if (slot_out) *slot_out = idx;
        return;
      }
      if (ek == V_DEADKEY) { if (first_dead == UINT32_MAX) first_dead = idx; }
      else if (ek == V_NIL) {
        if (v != V_NIL) {
          uint32_t ins = (first_dead != UINT32_MAX) ? first_dead : idx;
          t->entries[ins].key = ks; t->entries[ins].val = v;
          if (first_dead == UINT32_MAX) t->hcount++;
          tab_bump_ver_str(t, ks);
          if (slot_out) *slot_out = ins;
        }
        return;
      }
      idx = (idx + 1) & m;
    }
  }
  inline Val tab_get_int(Tab* t, int64_t i) {
    if (__builtin_expect(t->host_ref != 0, 0)) return host_tab_rawget(t, make_int(i));
    if ((uint64_t)(i - 1) < (uint64_t)t->acap) return t->arr[i - 1];
    uint32_t m = t->hcap - 1, idx = hash_int64(i) & m;
    int64_t hi = i >> 47;
    if (hi == 0 || hi == -1) {
      Val ki = TAG_INT | ((uint64_t)i & PAYLOAD_MASK);
      for (;;) {
        Val ek = t->entries[idx].key;
        if (ek == ki) return t->entries[idx].val;
        if (ek == V_NIL) return V_NIL;
        idx = (idx + 1) & m;
      }
    }
    for (;;) {
      Val ek = t->entries[idx].key;
      if (ek == V_NIL) return V_NIL;
      if (is_box(ek) && as_box(ek)->kind == BOX_BIGINT && as_box(ek)->bi == i) return t->entries[idx].val;
      idx = (idx + 1) & m;
    }
  }
  inline void tab_set_int(Tab* t, int64_t i, Val v) {
    if (__builtin_expect(t->host_ref != 0, 0)) { host_tab_rawset(t, make_int(i), v); return; }
    wb_val(t, v);
    if (i >= 1 && i <= (int64_t)t->acap) {
      t->arr[i - 1] = v;
      if (v != V_NIL && (uint32_t)i > t->asize) t->asize = (uint32_t)i;
      return;
    }
    if (i >= 1 && i <= (int64_t)(t->acap ? t->acap * 2 : 16) && i <= (1 << 20)) {
      if (v != V_NIL) { // nil must fall through: the key may still live in the hash part
        tab_grow_arr(t, (uint32_t)i);
        t->arr[i - 1] = v;
        if ((uint32_t)i > t->asize) t->asize = (uint32_t)i;
        return;
      }
    }
    if (t->hcount * 4 > t->hcap * 3) tab_rehash(t, t->hcap * 2);
    uint32_t m = t->hcap - 1, idx = hash_int64(i) & m;
    int64_t hi = i >> 47;
    uint32_t first_dead = UINT32_MAX;
    if (hi == 0 || hi == -1) {
      Val ki = TAG_INT | ((uint64_t)i & PAYLOAD_MASK);
      for (;;) {
        Val ek = t->entries[idx].key;
        if (ek == ki) { t->entries[idx].val = v; return; }
        if (ek == V_DEADKEY) { if (first_dead == UINT32_MAX) first_dead = idx; }
        else if (ek == V_NIL) {
          if (v != V_NIL) {
            uint32_t ins = (first_dead != UINT32_MAX) ? first_dead : idx;
            t->entries[ins].key = ki; t->entries[ins].val = v;
            if (first_dead == UINT32_MAX) t->hcount++;
          }
          return;
        }
        idx = (idx + 1) & m;
      }
    }
    for (;;) {
      Val ek = t->entries[idx].key;
      if (ek == V_DEADKEY) { if (first_dead == UINT32_MAX) first_dead = idx; }
      else if (ek == V_NIL) {
        if (v != V_NIL) {
          Val ki = make_int(i); wb_val(t, ki);
          uint32_t ins = (first_dead != UINT32_MAX) ? first_dead : idx;
          t->entries[ins].key = ki; t->entries[ins].val = v;
          if (first_dead == UINT32_MAX) t->hcount++;
        }
        return;
      }
      else if (is_box(ek) && as_box(ek)->kind == BOX_BIGINT && as_box(ek)->bi == i) {
        t->entries[idx].val = v; return;
      }
      idx = (idx + 1) & m;
    }
  }
  inline Val tab_rawget(Tab* t, Val k) {
    if (__builtin_expect(t->host_ref != 0, 0)) return host_tab_rawget(t, k);
    if (is_str(k)) return tab_get_str(t, k);
    if (is_int(k)) return tab_get_int(t, as_int(k));
    k = norm_key(k);
    if (is_int(k)) return tab_get_int(t, as_int(k));
    if (k == V_NIL) return V_NIL;
    uint32_t m = t->hcap - 1, idx = val_hash(k) & m;
    for (;;) {
      Val ek = t->entries[idx].key;
      if (key_eq(ek, k)) return t->entries[idx].val;
      if (ek == V_NIL) return V_NIL;
      idx = (idx + 1) & m;
    }
  }
  inline void tab_rawset(Tab* t, Val k, Val v) {
    if (__builtin_expect(t->host_ref != 0, 0)) { host_tab_rawset(t, k, v); return; }
    if (is_str(k)) { tab_set_str(t, k, v); return; }
    if (is_int(k)) { tab_set_int(t, as_int(k), v); return; }
    k = norm_key(k);
    if (is_int(k)) { tab_set_int(t, as_int(k), v); return; }
    if (k == V_NIL) { raise("table index is nil"); return; }
    if (is_flt(k) && as_flt(k) != as_flt(k)) { raise("table index is NaN"); return; }
    wb_val(t, k); wb_val(t, v);
    if (t->hcount * 4 > t->hcap * 3) tab_rehash(t, t->hcap * 2);
    uint32_t m = t->hcap - 1, idx = val_hash(k) & m;
    uint32_t first_dead = UINT32_MAX;
    for (;;) {
      Val ek = t->entries[idx].key;
      if (key_eq(ek, k)) { t->entries[idx].val = v; return; }
      if (ek == V_DEADKEY) { if (first_dead == UINT32_MAX) first_dead = idx; }
      else if (ek == V_NIL) {
        if (v != V_NIL) {
          uint32_t ins = (first_dead != UINT32_MAX) ? first_dead : idx;
          t->entries[ins].key = k; t->entries[ins].val = v;
          if (first_dead == UINT32_MAX) t->hcount++;
        }
        return;
      }
      idx = (idx + 1) & m;
    }
  }
  inline uint32_t tab_len(Tab* t) {
    if (__builtin_expect(t->host_ref != 0, 0)) return host_tab_rawlen(t);
    uint32_t j = t->acap;
    if (j > 0 && t->arr[j - 1] == V_NIL) {
      if (j >= 2 && t->arr[j - 2] != V_NIL) return j - 1;
      uint32_t lo = 0, hi = j;
      while (hi - lo > 1) {
        uint32_t mid = (lo + hi) >> 1;
        if (t->arr[mid - 1] == V_NIL) hi = mid; else lo = mid;
      }
      return lo;
    }
    // Check if hash extends beyond acap
    uint32_t n = j;
    if (t->hcount > 0 && tab_get_int(t, n + 1) != V_NIL) {
      uint32_t hi = n + 1;
      while (tab_get_int(t, hi) != V_NIL) { n = hi; hi *= 2; }
      while (hi - n > 1) {
        uint32_t mid = (n + hi) >> 1;
        if (tab_get_int(t, mid) == V_NIL) hi = mid; else n = mid;
      }
    }
    return n;
  }

  // ---- Errors & Debug Info (Lua 5.4.3 exact file:line + varname formatting) ----
  const JitSite* find_jit_site(uintptr_t rip) const {
    if (jit_sites.empty()) return nullptr;
    auto lookup = [&](uintptr_t key) -> const JitSite* {
      size_t lo = 0, hi = jit_sites.size();
      while (lo < hi) {
        size_t mid = (lo + hi) >> 1;
        if (jit_sites[mid].ret_ip < key) lo = mid + 1; else hi = mid;
      }
      if (lo < jit_sites.size() && jit_sites[lo].ret_ip == key) return &jit_sites[lo];
      return nullptr;
    };
    if (const JitSite* s = lookup(rip)) return s;
    #ifdef _WIN32
    if (const JitSite* s = lookup(rip + 4)) return s;
    #endif
    return nullptr;
  }
  // Returns 1 = Lua frame, 0 = C frame, -1 = level out of range
  int get_frame_info(int level, Proto*& out_p, int& out_pc) const {
    out_p = nullptr; out_pc = -1;
    if (level <= 0) return -1;
    int cur = 1;
    uintptr_t jlo = (uintptr_t)jit_mem;
    uintptr_t jhi = (uintptr_t)(jit_mem ? jit_mem + jit_pos : nullptr);
    for (CallSeg* s = cur_seg; s; s = s->prev) {
      if (s->kind == SEG_C) {
        if (cur == level) return 0;
        cur++;
      } else if (s->kind == SEG_EXEC) {
        bool prev_was_pcall = s->cur_is_pcall;
        if (s->cur_p) {
          if (cur == level) { out_p = s->cur_p; out_pc = s->cur_pc; return 1; }
          cur++;
        }
        int fp = s->fp_ptr ? *s->fp_ptr : 0;
        for (int i = fp - 1; i >= 0; i--) {
          const Frame& fr = (i < SMALL_FRAMES) ? s->small_frames[i] : (*s->heap_frames)[i - SMALL_FRAMES];
          if (prev_was_pcall) {
            if (cur == level) return 0;
            cur++;
          }
          if (fr.cl && fr.cl->p) {
            if (cur == level) { out_p = fr.cl->p; out_pc = (int)fr.pc - 1; return 1; }
            cur++;
          }
          prev_was_pcall = fr.is_pcall;
        }
        if (prev_was_pcall) {
          if (cur == level) return 0;
          cur++;
        }
      } else if (s->kind == SEG_JIT) {
        uintptr_t rip = s->leaf_rip;
        void* rbp = s->leaf_rbp;
        for (int guard = 0; guard < 256; guard++) {
          const JitSite* site = find_jit_site(rip);
          if (!site) break;
          bool is_caller = (guard > 0) || (s != cur_seg);
          if (!(is_caller && site->is_tail)) {
            if (site->p == nullptr) {
              if (cur == level) return 0;
              cur++;
            } else {
              if (cur == level) { out_p = site->p; out_pc = site->pc; return 1; }
              cur++;
            }
          }
          int32_t pidx = site->parent_idx;
          while (pidx >= 0 && (size_t)pidx < jit_inline_frames.size()) {
            const JitInlineFrame& inf = jit_inline_frames[pidx];
            if (inf.p == nullptr) {
              if (cur == level) return 0;
              cur++;
            } else {
              if (cur == level) { out_p = inf.p; out_pc = inf.pc; return 1; }
              cur++;
            }
            pidx = inf.parent_idx;
          }
          if (!rbp) break;
          uintptr_t caller_rip = ((uintptr_t*)rbp)[1];
          if (caller_rip < jlo || caller_rip >= jhi) break;
          rbp = ((void**)rbp)[0];
          rip = caller_rip;
        }
      }
    }
    return -1;
  }
  bool get_err_frame(int level, Proto*& out_p, int& out_pc) const {
    return get_frame_info(level, out_p, out_pc) == 1;
  }
  int format_where(int level, char* buf, size_t cap) const {
    if (cap == 0) return 0;
    Proto* p = nullptr; int pc = -1;
    if (!get_err_frame(level, p, pc) || !p) { buf[0] = '\0'; return 0; }
    int line = p->get_line(pc);
    if (line <= 0) { buf[0] = '\0'; return 0; }
    int n = snprintf(buf, cap, "%s:%d: ", p->short_src, line);
    if (n < 0) { buf[0] = '\0'; return 0; }
    if ((size_t)n >= cap) n = (int)cap - 1;
    return n;
  }
  static int findsetreg(const Proto* p, int lastpc, int reg) {
    if (!p || !p->code || lastpc < 0) return -1;
    int setpc = -1;
    int jmptarget = 0;
    for (int pc = 0; pc < lastpc; pc++) {
      uint32_t inst = p->code[pc];
      uint32_t op = inst & 0x7f;
      int a = (int)((inst >> 7) & 0xff);
      if (op == 56) { // JMP
        int dest = pc + 1 + ((int32_t)(inst >> 7) - 16777215);
        if (pc < dest && dest <= lastpc && dest > jmptarget) jmptarget = dest;
      } else if (op == 6) { // LFALSESKIP
        int dest = pc + 2;
        if (dest <= lastpc && dest > jmptarget) jmptarget = dest;
        if (a == reg && pc >= jmptarget) setpc = pc;
      } else if (op == 74) { // FORPREP
        int dest = pc + 1 + (int)(inst >> 15) + 1;
        if (dest <= lastpc && dest > jmptarget) jmptarget = dest;
        int end_r = a + (p->from_55 ? 2 : 3);
        if (reg >= a && reg <= end_r && pc >= jmptarget) setpc = pc;
      } else if (op == 75) { // TFORPREP
        int dest = pc + 1 + (int)(inst >> 15);
        if (dest <= lastpc && dest > jmptarget) jmptarget = dest;
      } else if (op == 8) {
        int b = (int)((inst >> 16) & 0xff);
        if (a <= reg && reg <= a + b) { if (pc >= jmptarget) setpc = pc; }
      } else if (op == 20) {
        if (a == reg || a + 1 == reg) { if (pc >= jmptarget) setpc = pc; }
      } else if (op == 68 || op == 69 || op == 80) {
        if (reg >= a) { if (pc >= jmptarget) setpc = pc; }
      } else if (op == 76) {
        if (reg >= a + (p->from_55 ? 3 : 4)) { if (pc >= jmptarget) setpc = pc; }
      } else if (op == 67) {
        if (a == reg) { if (pc >= jmptarget) setpc = pc; }
      } else if ((op <= 14) || (op >= 19 && op <= 45) || (op >= 49 && op <= 53) || op == 79 || op == 83) {
        if (a == reg) { if (pc >= jmptarget) setpc = pc; }
      }
    }
    return setpc;
  }
  static const char* kname(const Proto* p, int c) {
    if (!p || c < 0 || (uint32_t)c >= p->nk) return "?";
    return is_str(p->k[c]) ? as_str(p->k[c])->data : "?";
  }
  static const char* upvalname(const Proto* p, int uv) {
    if (!p || !p->upvnames || uv < 0 || (uint32_t)uv >= p->nupvnames || !p->upvnames[uv]) return "?";
    return p->upvnames[uv]->data;
  }
  static const char* get_obj_name(const Proto* p, int lastpc, int reg, const char** name_out, int depth = 0) {
    if (!p || lastpc < 0 || reg < 0 || depth > 8) return nullptr;
    Str* ln = p->get_local_name(reg + 1, lastpc);
    if (ln) { *name_out = ln->data; return "local"; }
    int pc = findsetreg(p, lastpc, reg);
    if (pc == -1) return nullptr;
    uint32_t inst = p->code[pc];
    uint32_t op = inst & 0x7f;
    int a = (int)((inst >> 7) & 0xff);
    int b = (int)((inst >> 16) & 0xff);
    int c = (int)((inst >> 24) & 0xff);
    switch (op) {
      case 0: // MOVE
        if (b < a) return get_obj_name(p, pc, b, name_out, depth + 1);
        break;
      case 11: { // GETTABUP
        const char* uv = upvalname(p, b);
        *name_out = kname(p, c);
        return (strcmp(uv, "_ENV") == 0) ? "global" : "field";
      }
      case 12: { // GETTABLE
        const char* bn = nullptr;
        const char* bk = get_obj_name(p, pc, b, &bn, depth + 1);
        const char* kn = "?";
        int kpc = findsetreg(p, pc, c);
        if (kpc >= 0) {
          uint32_t kinst = p->code[kpc];
          uint32_t kop = kinst & 0x7f;
          if (kop == 3) {
            uint32_t bx = kinst >> 15;
            if (bx < p->nk && is_str(p->k[bx])) kn = as_str(p->k[bx])->data;
          } else if (kop == 4 && (uint32_t)(kpc + 1) < p->ncode) {
            uint32_t ax = p->code[kpc + 1] >> 7;
            if (ax < p->nk && is_str(p->k[ax])) kn = as_str(p->k[ax])->data;
          }
        }
        *name_out = kn;
        return (bk && bn && strcmp(bn, "_ENV") == 0) ? "global" : "field";
      }
      case 13: // GETI
        *name_out = "integer index"; return "field";
      case 14: { // GETFIELD
        const char* bn = nullptr;
        const char* bk = get_obj_name(p, pc, b, &bn, depth + 1);
        *name_out = kname(p, c);
        return (bk && bn && strcmp(bn, "_ENV") == 0) ? "global" : "field";
      }
      case 9: // GETUPVAL
        *name_out = upvalname(p, b);
        return "upvalue";
      case 20: // SELF
        *name_out = kname(p, c);
        return "method";
      case 3: { // LOADK
        uint32_t bx = inst >> 15;
        if (bx < p->nk && is_str(p->k[bx])) { *name_out = as_str(p->k[bx])->data; return "constant"; }
        break;
      }
      case 4: { // LOADKX
        if ((uint32_t)(pc + 1) < p->ncode) {
          uint32_t ax = p->code[pc + 1] >> 7;
          if (ax < p->nk && is_str(p->k[ax])) { *name_out = as_str(p->k[ax])->data; return "constant"; }
        }
        break;
      }
      default: break;
    }
    return nullptr;
  }
  void format_varinfo(const Proto* p, int pc, int reg, int upv, char* buf, size_t cap) const {
    if (cap == 0) return;
    buf[0] = '\0';
    if (!p || pc < 0) return;
    if (upv >= 0) {
      snprintf(buf, cap, " (upvalue '%s')", upvalname(p, upv));
      return;
    }
    if (reg >= 0) {
      const char* name = nullptr;
      const char* kind = get_obj_name(p, pc, reg, &name);
      if (kind && name) snprintf(buf, cap, " (%s '%s')", kind, name);
    }
  }
  inline void raise_raw(const char* msg) { err = true; err_val = make_str(msg); }
  inline void raise_val(Val v) { err = true; err_val = v; }
  void raise(const char* msg) {
    char buf[512];
    int wn = format_where(1, buf, sizeof(buf));
    if (wn == 0) { err = true; err_val = make_str(msg); return; }
    size_t ml = strlen(msg);
    size_t avail = sizeof(buf) - 1 - (size_t)wn;
    if (ml > avail) ml = avail;
    memcpy(buf + wn, msg, ml);
    buf[wn + ml] = '\0';
    err = true; err_val = make_str(buf, (size_t)wn + ml);
  }
  void raise_fmt(const char* fmt, ...) {
    char buf[512];
    int wn = format_where(1, buf, sizeof(buf));
    va_list ap; va_start(ap, fmt);
    int n = vsnprintf(buf + wn, sizeof(buf) - (size_t)wn, fmt, ap);
    va_end(ap);
    if (n < 0) n = 0;
    size_t tot = (size_t)wn + (size_t)n;
    if (tot >= sizeof(buf)) tot = sizeof(buf) - 1;
    err = true; err_val = make_str(buf, tot);
  }
  void raise_type_err(const char* op_desc, Val bad_val, int reg = -1, int upv = -1) {
    Proto* p = nullptr; int pc = -1;
    char wbuf[128]; wbuf[0] = '\0';
    char vbuf[160]; vbuf[0] = '\0';
    if (get_err_frame(1, p, pc) && p) {
      int line = p->get_line(pc);
      if (line > 0) snprintf(wbuf, sizeof(wbuf), "%s:%d: ", p->short_src, line);
      format_varinfo(p, pc, reg, upv, vbuf, sizeof(vbuf));
    }
    char buf[512];
    int n = 0;
    if (strcmp(op_desc, "call") == 0 && vbuf[0] == ' ' && vbuf[1] == '(') {
      size_t vl = strlen(vbuf);
      if (vl > 3 && vbuf[vl - 1] == ')') vbuf[vl - 1] = '\0';
      n = snprintf(buf, sizeof(buf), "%s%s is not callable (a %s value)", wbuf, vbuf + 2, obj_type_name(bad_val));
    } else {
      n = snprintf(buf, sizeof(buf), "%sattempt to %s a %s value%s", wbuf, op_desc, obj_type_name(bad_val), vbuf);
    }
    if (n < 0) n = 0;
    if ((size_t)n >= sizeof(buf)) n = (int)sizeof(buf) - 1;
    err = true; err_val = make_str(buf, (size_t)n);
  }
  const char* type_name(Val v) const {
    if (v == V_NIL) return "nil";
    if (is_bool(v)) return "boolean";
    if (is_num(v)) return "number";
    if (is_str(v)) return "string";
    if (is_tab(v)) return "table";
    if (is_clos(v) || is_cfn(v)) return "function";
    if (is_box(v)) {
      uint8_t k = as_box(v)->kind;
      if (k == GC_THREAD) return "thread";
      if (k == BOX_BOUND || k == BOX_COWRAP || k == BOX_GMATCH) return "function";
      if (k == BOX_HOST) {
        lua_rawgeti(L, REG, as_box(v)->host_ref);
        int lt = lua_type(L, -1); pop(L, 1);
        return lt == TFUN ? "function" : (lt == TTAB ? "table" : (lt == TTHR ? "thread" : "userdata"));
      }
    }
    return "userdata";
  }
  const char* obj_type_name(Val v) {
    if (is_tab(v) || is_box(v) || is_obj(v)) {
      Val nv = get_mm(v, S_mm_name);
      if (is_str(nv)) return as_str(nv)->data;
    }
    return type_name(v);
  }
  inline Tab* get_mt(Val v) {
    if (is_tab(v)) {
      Tab* t = as_tab(v);
      if (__builtin_expect(t->host_ref != 0, 0)) {
        int top0 = lua_gettop(L);
        lua_rawgeti(L, REG, t->host_ref);
        if (!lua_getmetatable(L, -1)) { lua_settop(L, top0); return nullptr; }
        Val mtv = from_host(L, -1);
        lua_settop(L, top0);
        return is_tab(mtv) ? as_tab(mtv) : nullptr;
      }
      return t->mt;
    }
    if (is_str(v)) return string_mt;
    return nullptr;
  }
  inline Val get_mm(Val v, Str* name) {
    if (is_tab(v)) {
      Tab* t = as_tab(v);
      if (__builtin_expect(t->host_ref != 0, 0)) {
        int top0 = lua_gettop(L);
        lua_rawgeti(L, REG, t->host_ref);
        if (!lua_getmetatable(L, -1)) { lua_settop(L, top0); return V_NIL; }
        push_host_key(L, name);
        if (lua_rawget(L, -2) == TNIL) { lua_settop(L, top0); return V_NIL; }
        Val mm = from_host(L, -1);
        lua_settop(L, top0);
        return mm;
      }
      if (!t->mt) return V_NIL;
      return tab_get_str(t->mt, make_ptr(TAG_STR, name));
    }
    if (is_str(v) && string_mt) return tab_get_str(string_mt, make_ptr(TAG_STR, name));
    if (is_box(v)) {
      Box* b = as_box(v);
      int mt_ref = LUA_NOREF;
      if (b->kind == BOX_VEC3) mt_ref = rf.r_mt_v3;
      else if (b->kind == BOX_VEC4) mt_ref = rf.r_mt_v4;
      else if (b->kind == BOX_QUAT) mt_ref = rf.r_mt_q;
      if (mt_ref != LUA_NOREF) {
        int top0 = lua_gettop(L);
        lua_rawgeti(L, REG, mt_ref);
        push_host_key(L, name);
        if (lua_rawget(L, -2) == TNIL) { lua_settop(L, top0); return V_NIL; }
        Val mm = from_host(L, -1);
        lua_settop(L, top0);
        return mm;
      }
      if (b->kind == BOX_HOST || b->kind == BOX_TYPE || b->kind == BOX_METHOD || b->kind == BOX_FIELD) {
        int href = (b->kind == BOX_HOST) ? b->host_ref : b->def.host_ref;
        if (href > 0) {
          int top0 = lua_gettop(L);
          lua_rawgeti(L, REG, href);
          if (!lua_getmetatable(L, -1)) { lua_settop(L, top0); return V_NIL; }
          push_host_key(L, name);
          if (lua_rawget(L, -2) == TNIL) { lua_settop(L, top0); return V_NIL; }
          Val mm = from_host(L, -1);
          lua_settop(L, top0);
          return mm;
        }
      }
    }
    if (is_obj(v)) {
      int top0 = lua_gettop(L);
      lua_rawgeti(L, REG, as_objbox(v)->host_ref);
      if (!lua_getmetatable(L, -1)) { lua_settop(L, top0); return V_NIL; }
      push_host_key(L, name);
      if (lua_rawget(L, -2) == TNIL) { lua_settop(L, top0); return V_NIL; }
      Val mm = from_host(L, -1);
      lua_settop(L, top0);
      return mm;
    }
    return V_NIL;
  }
  inline Val get_bin_mm(Val a, Val b, Str* name) {
    Val mm = get_mm(a, name);
    if (mm != V_NIL) return mm;
    return get_mm(b, name);
  }
  // Standard Lua 5.4 string-to-number conversion (decimal, hex int, hex float, sci, ws, overflow->float)
  static inline bool is_lua_ws(unsigned char c) {
    return c == ' ' || c == '\f' || c == '\n' || c == '\r' || c == '\t' || c == '\v';
  }
  bool str_to_num(const char* s, size_t len, Val& out) {
    const char* p = s; const char* end_all = s + len;
    while (p < end_all && is_lua_ws((unsigned char)*p)) p++;
    if (p >= end_all) return false;
    // Trim trailing whitespace (reject embedded NUL)
    const char* q = end_all;
    while (q > p && is_lua_ws((unsigned char)q[-1])) q--;
    size_t n = (size_t)(q - p);
    for (size_t i = 0; i < n; i++) if (p[i] == '\0') return false;
    bool neg = false;
    const char* d = p;
    if (*d == '-') { neg = true; d++; } else if (*d == '+') { d++; }
    if (d >= q) return false;
    // Hexadecimal integer or float
    if (q - d >= 2 && d[0] == '0' && (d[1] == 'x' || d[1] == 'X')) {
      const char* h = d + 2;
      bool is_hex_flt = false;
      for (const char* t = h; t < q; t++) if (*t == '.' || *t == 'p' || *t == 'P') { is_hex_flt = true; break; }
      if (!is_hex_flt) {
        if (h >= q) return false;
        uint64_t u = 0;
        for (const char* t = h; t < q; t++) {
          unsigned char c = (unsigned char)*t;
          uint64_t dig;
          if (c >= '0' && c <= '9') dig = c - '0';
          else if (c >= 'a' && c <= 'f') dig = 10 + (c - 'a');
          else if (c >= 'A' && c <= 'F') dig = 10 + (c - 'A');
          else return false;
          u = (u << 4) | dig;
        }
        int64_t iv = neg ? (int64_t)(0ULL - u) : (int64_t)u;
        out = make_int(iv);
        return true;
      }
      // Hex float via strtod (copy to stack buffer to guarantee NUL termination)
      char buf[128];
      if (n >= sizeof(buf)) return false;
      memcpy(buf, p, n); buf[n] = '\0';
      char* ep = nullptr;
      double dv = strtod(buf, &ep);
      if (ep != buf + n) return false;
      out = make_flt(dv);
      return true;
    }
    // Decimal integer check
    bool all_digits = true;
    for (const char* t = d; t < q; t++) if (*t < '0' || *t > '9') { all_digits = false; break; }
    if (all_digits) {
      uint64_t u = 0; bool ovf = false;
      uint64_t lim = neg ? ((uint64_t)LLONG_MAX + 1ULL) : (uint64_t)LLONG_MAX;
      for (const char* t = d; t < q; t++) {
        uint64_t dig = (uint64_t)(*t - '0');
        if (u > (lim - dig) / 10ULL) { ovf = true; break; }
        u = u * 10ULL + dig;
      }
      if (!ovf) {
        int64_t iv = neg ? (int64_t)(0ULL - u) : (int64_t)u;
        out = make_int(iv);
        return true;
      }
    }
    // Decimal float (reject nan/inf text which Lua does NOT accept in string->number!)
    if ((d[0] >= '0' && d[0] <= '9') || d[0] == '.') {
      char buf[128];
      if (n >= sizeof(buf)) return false;
      memcpy(buf, p, n); buf[n] = '\0';
      char* ep = nullptr;
      double dv = strtod(buf, &ep);
      if (ep != buf + n) return false;
      out = make_flt(dv);
      return true;
    }
    return false;
  }
  inline bool val_to_num(Val v, Val& out) {
    if (is_num(v)) { out = v; return true; }
    if (is_str(v)) { Str* s = as_str(v); return str_to_num(s->data, s->len, out); }
    return false;
  }
  inline bool flt_to_int(double d, int64_t& out) const {
    if (d != d || d < -9223372036854775808.0 || d >= 9223372036854775808.0) return false;
    int64_t i = (int64_t)d;
    if ((double)i != d) return false;
    out = i; return true;
  }
  inline bool val_to_int_nostr(Val v, int64_t& out) const {
    if (is_int(v)) { out = as_int(v); return true; }
    if (is_flt(v)) return flt_to_int(as_flt(v), out);
    return false;
  }
  inline bool val_to_int(Val v, int64_t& out) {
    if (is_int(v)) { out = as_int(v); return true; }
    if (is_flt(v)) return flt_to_int(as_flt(v), out);
    if (is_str(v)) {
      Val nv;
      if (!str_to_num(as_str(v)->data, as_str(v)->len, nv)) return false;
      if (is_int(nv)) { out = as_int(nv); return true; }
      return flt_to_int(as_flt(nv), out);
    }
    return false;
  }
  // Full standard Lua 5.4 arithmetic & bitwise operator (with string coercion + all metamethods + exact errors)
  Val arith_op(uint32_t op_flags, Val a, Val b) {
    bool flip = (op_flags & 0x100) != 0;
    uint32_t op = op_flags & 0xff;
    // Bitwise operators: 29..33, 41..45, 50 (Lua 5.4.3 does NOT coerce strings for bitwise ops!)
    bool is_bit = (op >= 29 && op <= 33) || (op >= 41 && op <= 45) || op == 50;
    if (is_bit) {
      if (op == 50) { // BNOT
        int64_t ia;
        if (val_to_int_nostr(a, ia)) return make_int(~ia);
        Val mm = get_mm(a, S_mm_bnot);
        if (mm != V_NIL) { Val args[2] = {a, a}, res = V_NIL; call_val(mm, args, 2, &res, 1, nullptr); return res; }
        if (is_num(a)) raise("number has no integer representation");
        else {
          Proto* ep = nullptr; int epc = -1; int reg = -1;
          if (get_err_frame(1, ep, epc) && ep && epc >= 0 && (uint32_t)epc < ep->ncode) {
            uint32_t ei = ep->code[epc];
            if ((ei & 0x7f) == 50) reg = (int)((ei >> 16) & 0xff);
          }
          raise_type_err("perform bitwise operation on", a, reg);
        }
        return V_NIL;
      }
      int64_t ia, ib;
      if (val_to_int_nostr(a, ia) && val_to_int_nostr(b, ib)) {
        switch (op) {
          case 29: case 41: return make_int(ia & ib);
          case 30: case 42: return make_int(ia | ib);
          case 31: case 43: return make_int(ia ^ ib);
          case 32: case 44: {
            uint64_t ux = (uint64_t)ia;
            return make_int((ib >= 0) ? (ib < 64 ? (int64_t)(ux << ib) : 0) : (ib > -64 ? (int64_t)(ux >> (-ib)) : 0));
          }
          case 33: case 45: {
            uint64_t ux = (uint64_t)ia;
            return make_int((ib >= 0) ? (ib < 64 ? (int64_t)(ux >> ib) : 0) : (ib > -64 ? (int64_t)(ux << (-ib)) : 0));
          }
        }
      }
      Str* mmn = (op==29||op==41) ? S_mm_band : (op==30||op==42) ? S_mm_bor : (op==31||op==43) ? S_mm_bxor : (op==32||op==44) ? S_mm_shl : S_mm_shr;
      Val oa = flip ? b : a, ob = flip ? a : b;
      Val mm = get_bin_mm(oa, ob, mmn);
      if (mm != V_NIL) { Val args[2] = {oa, ob}, res = V_NIL; call_val(mm, args, 2, &res, 1, nullptr); return res; }
      Val bad = val_to_int_nostr(oa, ia) ? ob : oa;
      if (is_num(bad)) raise("number has no integer representation");
      else {
        int reg = -1; Proto* ep = nullptr; int epc = -1;
        if (get_err_frame(1, ep, epc) && ep && epc >= 0 && (uint32_t)epc < ep->ncode) {
          uint32_t ei = ep->code[epc]; uint32_t eop = ei & 0x7f;
          bool bad_is_oa = !val_to_int_nostr(oa, ia);
          if (eop >= 29 && eop <= 33) {
            if ((bad_is_oa && !flip && eop != 32) || (!bad_is_oa && (flip || eop == 32))) reg = (int)((ei >> 16) & 0xff);
          } else if (eop >= 41 && eop <= 45) {
            reg = bad_is_oa ? (int)((ei >> 16) & 0xff) : (int)((ei >> 24) & 0xff);
          }
        }
        raise_type_err("perform bitwise operation on", bad, reg);
      }
      return V_NIL;
    }
    if (op == 49) { // UNM
      Val na;
      if (val_to_num(a, na)) {
        if (is_int(na)) return make_int((int64_t)(0ULL - (uint64_t)as_int(na)));
        return make_flt(-as_flt(na));
      }
      if (is_box(a)) {
        Box* ba = as_box(a);
        if (ba->kind == BOX_VEC3 && rf.v3_fast_unm) {
          const float* fa = box_floats(ba);
          float r[3] = { -fa[0], -fa[1], -fa[2] };
          return make_vec3(r);
        }
        if (ba->kind == BOX_VEC4 && rf.v4_fast_unm) {
          const float* fa = box_floats(ba);
          float r[4] = { -fa[0], -fa[1], -fa[2], -fa[3] };
          return make_vec4(r);
        }
      }
      Val mm = get_mm(a, S_mm_unm);
      if (mm != V_NIL) { Val args[2] = {a, a}, res = V_NIL; call_val(mm, args, 2, &res, 1, nullptr); return res; }
      if (is_str(a)) { raise_fmt("attempt to unm a 'string' with a 'string'"); return V_NIL; }
      int reg = -1; Proto* ep = nullptr; int epc = -1;
      if (get_err_frame(1, ep, epc) && ep && epc >= 0 && (uint32_t)epc < ep->ncode) {
        uint32_t ei = ep->code[epc];
        if ((ei & 0x7f) == 49) reg = (int)((ei >> 16) & 0xff);
      }
      raise_type_err("perform arithmetic on", a, reg);
      return V_NIL;
    }
    Val na, nb;
    if (val_to_num(a, na) && val_to_num(b, nb)) {
      switch (op) {
        case 21: case 22: case 34: // ADD
          if (is_int(na) && is_int(nb)) return make_int((int64_t)((uint64_t)as_int(na) + (uint64_t)as_int(nb)));
          return make_flt(to_num(na) + to_num(nb));
        case 23: case 35: // SUB
          if (is_int(na) && is_int(nb)) return make_int((int64_t)((uint64_t)as_int(na) - (uint64_t)as_int(nb)));
          return make_flt(to_num(na) - to_num(nb));
        case 24: case 36: // MUL
          if (is_int(na) && is_int(nb)) return make_int((int64_t)((uint64_t)as_int(na) * (uint64_t)as_int(nb)));
          return make_flt(to_num(na) * to_num(nb));
        case 25: case 37: // MOD
          if (is_int(na) && is_int(nb)) {
            int64_t x = as_int(na), y = as_int(nb);
            if (y == 0) { raise("attempt to perform 'n%0'"); return V_NIL; }
            if (y == -1) return make_int(0);
            int64_t r = x % y; if (r != 0 && ((r ^ y) < 0)) r += y;
            return make_int(r);
          } else {
            double x = to_num(na), y = to_num(nb), r = fmod(x, y);
            if ((r > 0 && y < 0) || (r < 0 && y > 0)) r += y;
            return make_flt(r);
          }
        case 26: case 38: // POW
          return make_flt(pow(to_num(na), to_num(nb)));
        case 27: case 39: // DIV
          return make_flt(to_num(na) / to_num(nb));
        case 28: case 40: // IDIV
          if (is_int(na) && is_int(nb)) {
            int64_t x = as_int(na), y = as_int(nb);
            if (y == 0) { raise("attempt to divide by zero"); return V_NIL; }
            if (y == -1) return make_int((int64_t)(0ULL - (uint64_t)x));
            int64_t q = x / y, r = x % y; if (r != 0 && ((r ^ y) < 0)) q--;
            return make_int(q);
          }
          return make_flt(floor(to_num(na) / to_num(nb)));
      }
    }
    Val oa = flip ? b : a, ob = flip ? a : b;
    if (is_box(oa)) {
      Box* ba = as_box(oa);
      if (ba->kind == BOX_VEC3) {
        if ((op == 21 || op == 22 || op == 34) && rf.v3_fast_add && is_box(ob) && as_box(ob)->kind == BOX_VEC3) {
          const float *fa = box_floats(ba), *fb = box_floats(as_box(ob));
          float r[3] = { (float)((double)fa[0] + (double)fb[0]), (float)((double)fa[1] + (double)fb[1]), (float)((double)fa[2] + (double)fb[2]) };
          return make_vec3(r);
        }
        if ((op == 23 || op == 35) && rf.v3_fast_sub && is_box(ob) && as_box(ob)->kind == BOX_VEC3) {
          const float *fa = box_floats(ba), *fb = box_floats(as_box(ob));
          float r[3] = { (float)((double)fa[0] - (double)fb[0]), (float)((double)fa[1] - (double)fb[1]), (float)((double)fa[2] - (double)fb[2]) };
          return make_vec3(r);
        }
        if ((op == 24 || op == 36) && rf.v3_fast_mul) {
          if (is_num(ob)) {
            const float* fa = box_floats(ba); double s = to_num(ob);
            float r[3] = { (float)((double)fa[0] * s), (float)((double)fa[1] * s), (float)((double)fa[2] * s) };
            return make_vec3(r);
          }
          if (is_box(ob) && as_box(ob)->kind == BOX_VEC3) {
            const float *fa = box_floats(ba), *fb = box_floats(as_box(ob));
            float r[3] = { (float)((double)fa[0] * (double)fb[0]), (float)((double)fa[1] * (double)fb[1]), (float)((double)fa[2] * (double)fb[2]) };
            return make_vec3(r);
          }
        }
      } else if (ba->kind == BOX_VEC4) {
        if ((op == 21 || op == 22 || op == 34) && rf.v4_fast_add && is_box(ob) && as_box(ob)->kind == BOX_VEC4) {
          const float *fa = box_floats(ba), *fb = box_floats(as_box(ob));
          float r[4] = { (float)((double)fa[0] + (double)fb[0]), (float)((double)fa[1] + (double)fb[1]), (float)((double)fa[2] + (double)fb[2]), (float)((double)fa[3] + (double)fb[3]) };
          return make_vec4(r);
        }
        if ((op == 23 || op == 35) && rf.v4_fast_sub && is_box(ob) && as_box(ob)->kind == BOX_VEC4) {
          const float *fa = box_floats(ba), *fb = box_floats(as_box(ob));
          float r[4] = { (float)((double)fa[0] - (double)fb[0]), (float)((double)fa[1] - (double)fb[1]), (float)((double)fa[2] - (double)fb[2]), (float)((double)fa[3] - (double)fb[3]) };
          return make_vec4(r);
        }
        if ((op == 24 || op == 36) && rf.v4_fast_mul) {
          if (is_num(ob)) {
            const float* fa = box_floats(ba); double s = to_num(ob);
            float r[4] = { (float)((double)fa[0] * s), (float)((double)fa[1] * s), (float)((double)fa[2] * s), (float)((double)fa[3] * s) };
            return make_vec4(r);
          }
          if (is_box(ob) && as_box(ob)->kind == BOX_VEC4) {
            const float *fa = box_floats(ba), *fb = box_floats(as_box(ob));
            float r[4] = { (float)((double)fa[0] * (double)fb[0]), (float)((double)fa[1] * (double)fb[1]), (float)((double)fa[2] * (double)fb[2]), (float)((double)fa[3] * (double)fb[3]) };
            return make_vec4(r);
          }
        }
      }
    }
    Str* mmn = (op==21||op==22||op==34) ? S_mm_add
             : (op==23||op==35) ? S_mm_sub
             : (op==24||op==36) ? S_mm_mul
             : (op==25||op==37) ? S_mm_mod
             : (op==26||op==38) ? S_mm_pow
             : (op==27||op==39) ? S_mm_div : S_mm_idiv;
    Val mm = get_bin_mm(oa, ob, mmn);
    if (mm != V_NIL) {
      Val args[2] = {oa, ob}, res = V_NIL;
      call_val(mm, args, 2, &res, 1, nullptr);
      return res;
    }
    if (is_str(oa) || is_str(ob)) {
      const char* opnm = (op==21||op==22||op==34) ? "add"
                       : (op==23||op==35) ? "sub"
                       : (op==24||op==36) ? "mul"
                       : (op==25||op==37) ? "mod"
                       : (op==26||op==38) ? "pow"
                       : (op==27||op==39) ? "div" : "idiv";
      raise_fmt("attempt to %s a '%s' with a '%s'", opnm, obj_type_name(oa), obj_type_name(ob));
      return V_NIL;
    }
    Val bad = val_to_num(oa, na) ? ob : oa;
    {
      int reg = -1; Proto* ep = nullptr; int epc = -1;
      if (get_err_frame(1, ep, epc) && ep && epc >= 0 && (uint32_t)epc < ep->ncode) {
        uint32_t ei = ep->code[epc]; uint32_t eop = ei & 0x7f;
        bool bad_is_oa = !val_to_num(oa, na);
        if (eop >= 21 && eop <= 28) {
          if ((bad_is_oa && !flip) || (!bad_is_oa && flip)) reg = (int)((ei >> 16) & 0xff);
        } else if (eop >= 34 && eop <= 40) {
          reg = bad_is_oa ? (int)((ei >> 16) & 0xff) : (int)((ei >> 24) & 0xff);
        }
      }
      raise_type_err("perform arithmetic on", bad, reg);
    }
    return V_NIL;
  }

  // ---- 2-Generation GC (weak tables, ephemerons, __gc finalizers) ----
  inline uint8_t get_weak_mode(Tab* t) {
    if (!t->mt) return 0;
    Val mv = tab_get_str(t->mt, make_ptr(TAG_STR, S_mm_mode));
    if (!is_str(mv)) return 0;
    Str* s = as_str(mv);
    uint8_t m = 0;
    for (uint32_t i = 0; i < s->len; i++) {
      if (s->data[i] == 'k') m |= 1;
      else if (s->data[i] == 'v') m |= 2;
    }
    return m;
  }
  static inline bool is_val_alive_major(Val v) {
    if (is_tab(v)) return as_tab(v)->mark != 0;
    if (is_clos(v)) return as_clos(v)->mark != 0;
    if (is_obj(v)) return as_objbox(v)->mark != 0;
    if (is_box(v)) {
      Box* b = as_box(v);
      if (b->kind == BOX_BIGINT) return true;
      return b->mark != 0;
    }
    return true;
  }
  static inline bool is_val_alive_minor(Val v) {
    if (is_tab(v)) { Tab* t = as_tab(v); return t->gen != 0 || t->mark != 0; }
    if (is_clos(v)) { Clos* c = as_clos(v); return c->gen != 0 || c->mark != 0; }
    if (is_obj(v)) { ObjBox* b = as_objbox(v); return b->gen != 0 || b->mark != 0; }
    if (is_box(v)) {
      Box* b = as_box(v);
      if (b->kind == BOX_BIGINT) return true;
      return b->gen != 0 || b->mark != 0;
    }
    return true;
  }
  static inline void mark_bigint_if_minor(Val v) {
    if (is_str(v)) { Str* s = as_str(v); if (s->gen == 0) s->mark = 1; }
    else if (is_box(v)) { Box* b = as_box(v); if (b->kind == BOX_BIGINT && b->gen == 0) b->mark = 1; }
  }
  static inline void mark_bigint_if_major(Val v) {
    if (is_str(v)) { Str* s = as_str(v); if (s->gen != 3) s->mark = 1; }
    else if (is_box(v)) { Box* b = as_box(v); if (b->kind == BOX_BIGINT) b->mark = 1; }
  }
  void tab_compact_hash(Tab* t) {
    Entry tmp_small[8];
    Entry* src = t->entries;
    uint32_t cap = t->hcap;
    Entry* copy = (cap <= 8) ? tmp_small : (Entry*)alloc_buf(cap * sizeof(Entry));
    memcpy(copy, src, cap * sizeof(Entry));
    for (uint32_t i = 0; i < cap; i++) src[i].key = V_NIL;
    uint32_t m = cap - 1, cnt = 0;
    for (uint32_t i = 0; i < cap; i++) {
      Val k = copy[i].key;
      if (k != V_NIL && k != V_DEADKEY && copy[i].val != V_NIL) {
        uint32_t idx = val_hash(k) & m;
        while (src[idx].key != V_NIL) idx = (idx + 1) & m;
        src[idx] = copy[i]; cnt++;
      }
    }
    t->hcount = cnt;
    if (copy != tmp_small) free_buf(copy, cap * sizeof(Entry));
  }
  void tab_clear_weak_vals(Tab* t, bool minor) {
    auto alive = [&](Val v) { return minor ? is_val_alive_minor(v) : is_val_alive_major(v); };
    uint32_t an = t->asize < t->acap ? t->asize : t->acap;
    for (uint32_t i = 0; i < an; i++) {
      if (t->arr[i] != V_NIL && !alive(t->arr[i])) t->arr[i] = V_NIL;
    }
    while (t->asize > 0 && t->arr[t->asize - 1] == V_NIL) t->asize--;
    if (t->hcount > 0) {
      bool any_dead = false;
      for (uint32_t i = 0; i < t->hcap; i++) {
        Val ek = t->entries[i].key;
        if (ek != V_NIL && ek != V_DEADKEY && (t->entries[i].val == V_NIL || !alive(t->entries[i].val))) {
          t->entries[i].key = V_NIL; t->entries[i].val = V_NIL; any_dead = true;
        }
      }
      if (any_dead) tab_compact_hash(t);
    }
  }
  void tab_clear_weak_keys(Tab* t, bool minor) {
    auto alive = [&](Val v) { return minor ? is_val_alive_minor(v) : is_val_alive_major(v); };
    if (t->hcount == 0) return;
    bool any_dead = false;
    for (uint32_t i = 0; i < t->hcap; i++) {
      Val ek = t->entries[i].key;
      if (ek != V_NIL && ek != V_DEADKEY && (t->entries[i].val == V_NIL || !alive(ek))) {
        t->entries[i].key = V_NIL; t->entries[i].val = V_NIL; any_dead = true;
      }
    }
    if (any_dead) tab_compact_hash(t);
  }
  void tab_clear_dead_tombs(Tab* t, bool minor) {
    auto alive = [&](Val v) { return minor ? is_val_alive_minor(v) : is_val_alive_major(v); };
    if (t->hcount == 0) return;
    for (uint32_t i = 0; i < t->hcap; i++) {
      Val ek = t->entries[i].key;
      if (ek != V_NIL && ek != V_DEADKEY && t->entries[i].val == V_NIL && !alive(ek)) {
        t->entries[i].key = V_DEADKEY;
      }
    }
  }
  void clear_weak_str_caches(bool minor) {
    auto dead = [minor](Str* s) -> bool {
      return s && s->gen != 3 && !s->mark && (!minor || s->gen == 0);
    };
    for (uint32_t i = 0; i <= I2S_MASK; i++) {
      if (i2s[i].used && dead(i2s[i].s)) i2s[i].used = false;
    }
    for (uint32_t i = 0; i < 1024; i++) {
      if (cstr_cache[i].str && dead(cstr_cache[i].str)) { cstr_cache[i].ptr = nullptr; cstr_cache[i].str = nullptr; }
    }
    if (mcache_has_dyn) {
      for (uint32_t i = 0; i <= MC_MASK; i++) {
        if (mcache[i].s && dead(mcache[i].s)) { memset(mcache, 0, sizeof mcache); mcache_n = 0; mcache_has_dyn = false; break; }
      }
    }
    if (fcache_has_dyn) {
      for (uint32_t i = 0; i <= FC_MASK; i++) {
        if (fcache[i].s && dead(fcache[i].s)) { memset(fcache, 0, sizeof fcache); fcache_n = 0; fcache_has_dyn = false; break; }
      }
    }
  }
  void run_finalizers() {
    if (tobefnz.empty() || in_gc) return;
    in_gc = true;
    while (!tobefnz.empty()) {
      Tab* t = tobefnz.front();
      tobefnz.erase(tobefnz.begin());
      if (!t->mt) continue;
      Val mm = tab_get_str(t->mt, make_ptr(TAG_STR, S_mm_gc));
      if (mm == V_NIL) continue;
      bool prev_err = err; Val prev_ev = err_val;
      err = false; err_val = V_NIL;
      Val tv = make_ptr(TAG_TAB, t);
      call_val(mm, &tv, 1, nullptr, 0, nullptr);
      // Lua 5.4: errors in __gc do not abort execution
      err = prev_err; err_val = prev_ev;
    }
    in_gc = false;
  }
  void run_close_finalizers() {
    while (!finalizables.empty()) {
      Tab* ft = finalizables.back();
      finalizables.pop_back();
      if (ft->flags & 1) { ft->flags &= ~1; tobefnz.push_back(ft); }
    }
    if (!tobefnz.empty()) {
      bool prev_in_gc = in_gc;
      in_gc = false;
      run_finalizers();
      in_gc = prev_in_gc;
    }
  }
  inline void free_gc_obj(GCHdr* o) {
    switch (o->kind) {
      case GC_TAB: {
        Tab* t = (Tab*)o;
        if (__builtin_expect(t->ver != 0, 0)) { t->ver = 2; pinned_tab_keys.erase(t); }
        if (__builtin_expect(t->host_ref != 0, 0)) {
          if (t->host_ptr) {
            uint32_t h = htab_fast_idx(t->host_ptr);
            if (htab_fast[h].p == t->host_ptr) htab_fast[h].p = nullptr;
            host_tab_to_vm.erase(t->host_ptr);
          }
          if (!closing) { luaL_unref(L, REG, t->host_ref); freed_host_ref = true; }
          t->host_ref = 0; t->host_ptr = nullptr; t->mt = nullptr;
        }
        if (t->arr && t->arr != t->small_arr) free_buf(t->arr, t->acap * sizeof(Val));
        if (t->entries != t->small) free_buf(t->entries, t->hcap * sizeof(Entry));
        if (t->age != 255) { *(void**)t = fl_tab; fl_tab = t; }
        break;
      }
      case GC_STR: {
        Str* s = (Str*)o;
        if (s->gen == 3) break;
        if (str_tab && str_cap) {
          uint32_t m = str_cap - 1, idx = s->hash & m;
          Str* tomb = str_tomb();
          for (;;) {
            Str* cur = str_tab[idx];
            if (cur == s) { str_tab[idx] = tomb; str_cnt--; str_tombs++; break; }
            if (cur == nullptr) break;
            idx = (idx + 1) & m;
          }
        }
        free_buf(s, str_alloc_bytes(s->len));
        break;
      }
      case GC_UPVAL: *(void**)o = fl_upv; fl_upv = o; break;
      case GC_CLOS: {
        Clos* c = (Clos*)o;
        if (c->nup <= 8 && c->age != 255) { *(void**)c = fl_clos[c->nup]; fl_clos[c->nup] = c; }
        break;
      }
      case BOX_MAT4: *(void**)o = fl_box80; fl_box80 = o; break;
      case BOX_VEC3:
      case BOX_VEC4:
      case BOX_QUAT: {
        Box* b = (Box*)o;
        if (b->extra) {
          auto it = box_to_host_vec_ptr.find(b);
          if (it != box_to_host_vec_ptr.end()) {
            host_vec_to_box.erase(it->second);
            box_to_host_vec_ptr.erase(it);
          }
          if (!closing) { luaL_unref(L, REG, b->pv.host_ref); freed_host_ref = true; }
          b->extra = 0;
        }
        *(void**)o = fl_box32; fl_box32 = o;
        break;
      }
      case BOX_HOST: {
        Box* b = (Box*)o;
        auto it = box_to_host_fn_ptr.find(b);
        if (it != box_to_host_fn_ptr.end()) {
          host_fn_to_vm.erase(it->second);
          box_to_host_fn_ptr.erase(it);
        }
        if (!closing) { luaL_unref(L, REG, b->host_ref); freed_host_ref = true; }
        *(void**)o = fl_box32; fl_box32 = o;
        break;
      }
      case GC_OBJ: {
        ObjBox* ob = (ObjBox*)o;
        obj_cache_remove(ob->o, ob);
        if (!closing) { luaL_unref(L, REG, ob->host_ref); freed_host_ref = true; freed_obj_ref = true; freed_obj_count++; }
        *(void**)ob = fl_box32; fl_box32 = ob;
        break;
      }
      case BOX_GMATCH: delete (GMatchState*)o; break;
      case GC_THREAD: {
        Thread* th = (Thread*)o;
        for (size_t i = live_threads.size(); i-- > 0;) {   // newest first: the young list is freed in that order
          if (live_threads[i] == th) { live_threads[i] = live_threads.back(); live_threads.pop_back(); break; }
        }
        recycle_thread_stack(th);
        if (fl_thread.size() < 256) fl_thread.push_back(th);
        else delete th;
        break;
      }
      default: *(void**)o = fl_box32; fl_box32 = o; break;
    }
  }
  void scan_thread_contents_minor(Thread* th) {
    mark_val_minor(th->entry_fn);
    mark_val_minor(th->err_obj);
    Val* sp = (th == cur_thread) ? top : th->top;
    if (th->stack) for (Val* p = th->stack; p < sp; p++) mark_val_minor(*p);
    uint32_t vt = (th == cur_thread) ? varg_top : th->varg_top;
    if (th->vargs) for (uint32_t i = 0; i < vt; i++) mark_val_minor(th->vargs[i]);
    Upval* ou = (th == cur_thread) ? open_upvs : th->open_upvs;
    for (Upval* u = ou; u; u = u->next_open) mark_upv_minor(u);
    for (Frame& fr : th->frames) {
      if (fr.cl && fr.cl->gen == 0 && !fr.cl->mark) mark_clos_minor(fr.cl);
      mark_val_minor(fr.xpcall_msgh);
    }
  }
  void mark_thread_minor(Thread* th) {
    if (!th || th->gen != 0 || th->mark) return;
    th->mark = 1;
    scan_thread_contents_minor(th);
  }
  void mark_thread(Thread* th) {
    if (!th || th->mark) return;
    th->mark = 1;
    mark_val(th->entry_fn);
    mark_val(th->err_obj);
    Val* sp = (th == cur_thread) ? top : th->top;
    if (th->stack) for (Val* p = th->stack; p < sp; p++) mark_val(*p);
    uint32_t vt = (th == cur_thread) ? varg_top : th->varg_top;
    if (th->vargs) for (uint32_t i = 0; i < vt; i++) mark_val(th->vargs[i]);
    Upval* ou = (th == cur_thread) ? open_upvs : th->open_upvs;
    for (Upval* u = ou; u; u = u->next_open) mark_upv(u);
    for (Frame& fr : th->frames) {
      if (fr.cl) mark_clos(fr.cl);
      mark_val(fr.xpcall_msgh);
    }
  }
  void mark_val_minor(Val v) {
    if (is_tab(v)) { Tab* t = as_tab(v); if (t->gen == 0 && !t->mark) mark_tab_minor(t); }
    else if (is_str(v)) { Str* s = as_str(v); if (s->gen == 0) s->mark = 1; }
    else if (is_clos(v)) { Clos* c = as_clos(v); if (c->gen == 0 && !c->mark) mark_clos_minor(c); }
    else if (is_obj(v)) { ObjBox* b = as_objbox(v); if (b->gen == 0) b->mark = 1; }
    else if (is_box(v)) {
      Box* b = as_box(v);
      if (b->kind == GC_THREAD) mark_thread_minor((Thread*)b);
      else if (b->kind == BOX_COWRAP) { if (b->gen == 0) b->mark = 1; mark_thread_minor(b->co); }
      else if (b->kind == BOX_GMATCH) {
        GMatchState* gm = (GMatchState*)b;
        if (gm->gen == 0) gm->mark = 1;
        if (gm->s && gm->s->gen == 0) gm->s->mark = 1;
        if (gm->pat && gm->pat->gen == 0) gm->pat->mark = 1;
      }
      else if (b->gen == 0) b->mark = 1;
    }
  }
  void clear_weak_jit_and_ics(bool minor) {
    auto is_dead = [minor](GCHdr* c) -> bool {
      return minor ? (c->gen == 0 && !c->mark) : !c->mark;
    };
    if (minor) {
      size_t w = 0;
      for (size_t i = 0; i < young_fb_ics.size(); i++) {
        IC* ic = young_fb_ics[i];
        bool still_young = false;
        if (is_clos(ic->fb_fn)) {
          Clos* c = as_clos(ic->fb_fn);
          if (is_dead(c)) ic->fb_fn = 0;
          else if (c->gen == 0) still_young = true;
        }
        if (is_clos(ic->fb_pcall_fn)) {
          Clos* c = as_clos(ic->fb_pcall_fn);
          if (is_dead(c)) ic->fb_pcall_fn = 0;
          else if (c->gen == 0) still_young = true;
        }
        if (still_young) young_fb_ics[w++] = ic;
      }
      young_fb_ics.resize(w);

      size_t dw = 0;
      for (size_t i = 0; i < young_dep_protos.size(); i++) {
        Proto* pr = young_dep_protos[i];
        if (pr->jit_deps.empty()) continue;
        bool dead_dep = false, still_young = false;
        for (GCHdr* dep : pr->jit_deps) {
          if (is_dead(dep)) { dead_dep = true; dep->age = 255; if (dep->kind == GC_TAB) ((Tab*)dep)->ver = 2; }
          else if (dep->gen == 0) still_young = true;
        }
        if (dead_dep) {
          pr->jit_fn = nullptr;
          pr->tier = 0;
          pr->calls = 0;
          pr->jit_deps.clear();
        } else if (still_young) {
          young_dep_protos[dw++] = pr;
        }
      }
      young_dep_protos.resize(dw);
      return;
    }
    auto clear_ic_arr = [&](IC* arr, uint32_t n) {
      for (uint32_t i = 0; i < n; i++) {
        if (is_clos(arr[i].fb_fn) && is_dead(as_clos(arr[i].fb_fn))) arr[i].fb_fn = 0;
        if (is_clos(arr[i].fb_pcall_fn) && is_dead(as_clos(arr[i].fb_pcall_fn))) arr[i].fb_pcall_fn = 0;
      }
    };
    for (Proto* pr : protos) {
      if (pr->ic && pr->ncode) clear_ic_arr(pr->ic, pr->ncode);
      if (!pr->jit_deps.empty()) {
        bool dead_dep = false;
        for (GCHdr* dep : pr->jit_deps) {
          if (is_dead(dep)) { dead_dep = true; dep->age = 255; if (dep->kind == GC_TAB) ((Tab*)dep)->ver = 2; }
        }
        if (dead_dep) {
          pr->jit_fn = nullptr;
          pr->tier = 0;
          pr->calls = 0;
          pr->jit_deps.clear();
        }
      }
    }
    for (const InlineICArr& ia : inline_ics) clear_ic_arr(ia.ptr, ia.n);
    young_fb_ics.clear();
    young_dep_protos.clear();
  }
  void mark_call_segs(bool minor) {
    for (void* rbp = jit_rbp; rbp; rbp = *(void**)((char*)rbp - 88)) {
      Clos* jcl = *(Clos**)((char*)rbp - 264);
      if (jcl) {
        if (minor) { if (jcl->gen == 0 && !jcl->mark) mark_clos_minor(jcl); }
        else mark_clos(jcl);
      }
    }
    for (CallSeg* s = cur_seg; s; s = s->prev) {
      if (s->kind != SEG_EXEC) continue;
      if (minor) {
        if (s->cur_cl && s->cur_cl->gen == 0 && !s->cur_cl->mark) mark_clos_minor(s->cur_cl);
        mark_val_minor(s->cur_msgh);
        int fp = *s->fp_ptr;
        for (int i = 0; i < fp; i++) {
          Frame& fr = (i < SMALL_FRAMES) ? s->small_frames[i] : (*s->heap_frames)[i - SMALL_FRAMES];
          if (fr.cl && fr.cl->gen == 0 && !fr.cl->mark) mark_clos_minor(fr.cl);
          mark_val_minor(fr.xpcall_msgh);
        }
      } else {
        if (s->cur_cl) mark_clos(s->cur_cl);
        mark_val(s->cur_msgh);
        int fp = *s->fp_ptr;
        for (int i = 0; i < fp; i++) {
          Frame& fr = (i < SMALL_FRAMES) ? s->small_frames[i] : (*s->heap_frames)[i - SMALL_FRAMES];
          if (fr.cl) mark_clos(fr.cl);
          mark_val(fr.xpcall_msgh);
        }
      }
    }
  }
  // Bounded recursion while marking: deep structures go to an explicit list, drained when the outermost call returns
  int mark_depth = 0;
  std::vector<GCHdr*> gray_minor, gray_major;
  struct MarkGuard { VM* v; bool minor; MarkGuard(VM* v_, bool m) : v(v_), minor(m) { v->mark_depth++; } ~MarkGuard() { if (--v->mark_depth == 0) v->drain_gray(minor); } };
  void drain_gray(bool minor) {
    auto& g = minor ? gray_minor : gray_major;
    if (g.empty()) return;
    mark_depth++;
    while (!g.empty()) {
      GCHdr* o = g.back(); g.pop_back();
      if (o->mark) continue;
      if (o->kind == GC_TAB) { if (minor) mark_tab_minor((Tab*)o); else mark_tab((Tab*)o); }
      else { if (minor) mark_clos_minor((Clos*)o); else mark_clos((Clos*)o); }
    }
    mark_depth--;
  }
  void mark_tab_minor(Tab* t) {
    if (mark_depth >= 100) { gray_minor.push_back(t); return; }
    MarkGuard _mg(this, true);
    t->mark = 1;
    if (__builtin_expect(t->host_ref != 0, 0)) return;
    if (t->mt && t->mt->gen == 0 && !t->mt->mark) mark_tab_minor(t->mt);
    uint8_t wm = get_weak_mode(t);
    if (wm != 0) {
      if (wm == 2) {
        gc_weak_v.push_back(t);
        uint32_t an = t->asize < t->acap ? t->asize : t->acap;
        for (uint32_t i = 0; i < an; i++) mark_bigint_if_minor(t->arr[i]);
        if (t->hcount > 0) for (uint32_t i = 0; i < t->hcap; i++) {
          if (t->entries[i].key != V_NIL && t->entries[i].key != V_DEADKEY && t->entries[i].val != V_NIL) {
            mark_val_minor(t->entries[i].key);
            mark_bigint_if_minor(t->entries[i].val);
          }
        }
      } else if (wm == 1) {
        gc_ephemerons.push_back(t);
        if (t->hcount > 0) for (uint32_t i = 0; i < t->hcap; i++) {
          if (t->entries[i].key != V_NIL && t->entries[i].key != V_DEADKEY && t->entries[i].val != V_NIL) mark_bigint_if_minor(t->entries[i].key);
        }
      } else {
        gc_weak_kv.push_back(t);
        uint32_t an = t->asize < t->acap ? t->asize : t->acap;
        for (uint32_t i = 0; i < an; i++) mark_bigint_if_minor(t->arr[i]);
        if (t->hcount > 0) for (uint32_t i = 0; i < t->hcap; i++) {
          if (t->entries[i].key != V_NIL && t->entries[i].key != V_DEADKEY && t->entries[i].val != V_NIL) {
            mark_bigint_if_minor(t->entries[i].key);
            mark_bigint_if_minor(t->entries[i].val);
          }
        }
      }
      return;
    }
    uint32_t an = t->asize < t->acap ? t->asize : t->acap;
    for (uint32_t i = 0; i < an; i++) mark_val_minor(t->arr[i]);
    if (t->hcount > 0) {
      bool has_tomb = false;
      for (uint32_t i = 0; i < t->hcap; i++) {
        Val ek = t->entries[i].key;
        if (ek != V_NIL && ek != V_DEADKEY) {
          if (t->entries[i].val != V_NIL) {
            mark_val_minor(ek);
            mark_val_minor(t->entries[i].val);
          } else has_tomb = true;
        }
      }
      if (has_tomb) gc_tomb_tabs.push_back(t);
    }
  }
  void mark_upv_minor(Upval* u) {
    if (!u || u->gen != 0 || u->mark) return;
    u->mark = 1;
    mark_val_minor(*u->loc);
  }
  void mark_clos_minor(Clos* c) {
    if (mark_depth >= 100) { gray_minor.push_back(c); return; }
    MarkGuard _mg(this, true);
    c->mark = 1;
    for (uint32_t i = 0; i < c->nup; i++) mark_upv_minor(c->upvs[i]);
  }
  // Real Lua clears the unused part of every stack during a collection. Without this, a later and deeper frame
  // exposes old slots that still point at freed objects, and the next collection follows them.
  void scrub_stack(Thread* th, bool minor) {
    if (!th || th->status == TH_DEAD) return;
    Val* p = (th == cur_thread) ? top : th->top;
    Val* end = th->stack + th->stack_cap;
    // Suspended coroutine, or no script running: nothing above top is in use, so clear all of it, once.
    if (th->status == TH_SUSPENDED || (th == main_thread && th == cur_thread && depth == 0)) {
      if (th->status == TH_SUSPENDED && !th->stk_dirty) return;
      for (int z = 0; p < end && z < 2048; p++) { if (*p == 0) z++; else { *p = 0; z = 0; } }
      th->stk_dirty = false;
      return;
    }
    int zeros = 0;                       // untouched memory is zero; a frame leaves at most 255 slots unwritten
    for (; p < end && zeros < 2048; p++) {
      Val v = *p;
      if (v == 0) { zeros++; continue; }
      zeros = 0;
      if (!is_gc_val(v)) continue;
      GCHdr* o = (GCHdr*)as_ptr(v);
      if (o->gen >= 3) continue;
      if (!o->mark && (!minor || o->gen == 0)) *p = V_NIL;
    }
  }
  void scrub_stacks(bool minor) {
    scrub_stack(main_thread, minor);
    if (cur_thread != main_thread) scrub_stack(cur_thread, minor);
    for (Thread* th : live_threads) if (th != main_thread && th != cur_thread && (th->mark || (minor && th->gen != 0))) scrub_stack(th, minor);
  }
  void gc_minor() {
    if (in_gc || gc_stopped) return;
    in_gc = true;
    gc_weak_v.clear(); gc_ephemerons.clear(); gc_weak_kv.clear(); gc_tomb_tabs.clear();
    if (G->gen == 0 && !G->mark) mark_tab_minor(G);
    if (string_tab->gen == 0 && !string_tab->mark) mark_tab_minor(string_tab);
    if (string_mt->gen == 0 && !string_mt->mark) mark_tab_minor(string_mt);
    if (sdk_tab && sdk_tab->gen == 0 && !sdk_tab->mark) mark_tab_minor(sdk_tab);
    if (host_sentinel_mt && host_sentinel_mt->gen == 0 && !host_sentinel_mt->mark) mark_tab_minor(host_sentinel_mt);
    for (Clos* c : rooted_closures) if (c->gen == 0 && !c->mark) mark_clos_minor(c);
    for (auto& kv : host_pinned_clos) if (kv.first->gen == 0 && !kv.first->mark) mark_clos_minor(kv.first);
    for (auto& kv : host_pinned_boxes) mark_val_minor(make_ptr(TAG_BOX, kv.first));
    for (auto& kv : host_pinned_threads) mark_thread_minor(kv.first);
    for (Str* s : pinned_strs) if (s->gen == 0) s->mark = 1;
    for (Tab* ft : tobefnz) if (ft->gen == 0 && !ft->mark) mark_tab_minor(ft);
    for (auto& e : rf_method_pool) if (e.void_learned) mark_val_minor(e.void_val);
    for (auto& kv : widx_cache) if (kv.second.is_fn) mark_val_minor(kv.second.fn);
    if (main_thread) {
      if (main_thread->gen == 0) mark_thread_minor(main_thread);
      else scan_thread_contents_minor(main_thread);
    }
    if (cur_thread && cur_thread != main_thread) {
      if (cur_thread->gen == 0) mark_thread_minor(cur_thread);
      else scan_thread_contents_minor(cur_thread);
    }
    for (Thread* th : live_threads) {
      if (th == main_thread || th == cur_thread || th->status == TH_DEAD) continue;
      if (th->gen != 0) scan_thread_contents_minor(th);
      else if (th->status == TH_NORMAL) mark_thread_minor(th);
    }
    mark_call_segs(true);
    for (Val v : yield_buf) mark_val_minor(v);
    for (Val* p = stack; p < top; p++) mark_val_minor(*p);
    for (uint32_t i = 0; i < varg_top; i++) mark_val_minor(vargs[i]);
    for (Upval* u = open_upvs; u; u = u->next_open) mark_upv_minor(u);
    std::vector<GCHdr*> prev_dirty;
    prev_dirty.swap(dirty_old);
    auto val_is_young = [](Val v) -> bool {
      return is_gc_val(v) && ((GCHdr*)as_ptr(v))->gen == 0;
    };
    size_t keep_dirty = 0;
    for (size_t di = 0; di < prev_dirty.size(); di++) {
      GCHdr* o = prev_dirty[di];
      o->gen = 1;
      bool saw_young = false;
      if (o->kind == GC_TAB) {
        Tab* t = (Tab*)o;
        if (t->mt && t->mt->gen == 0) { saw_young = true; if (!t->mt->mark) mark_tab_minor(t->mt); }
        uint8_t wm = get_weak_mode(t);
        if (wm != 0) {
          saw_young = true;
          if (wm == 2) {
            gc_weak_v.push_back(t);
            uint32_t an = t->asize < t->acap ? t->asize : t->acap;
            for (uint32_t i = 0; i < an; i++) mark_bigint_if_minor(t->arr[i]);
            if (t->hcount > 0) for (uint32_t i = 0; i < t->hcap; i++) {
              Val ek = t->entries[i].key;
              if (ek != V_NIL && ek != V_DEADKEY && t->entries[i].val != V_NIL) {
                mark_val_minor(ek);
                mark_bigint_if_minor(t->entries[i].val);
              }
            }
          } else if (wm == 1) {
            gc_ephemerons.push_back(t);
            if (t->hcount > 0) for (uint32_t i = 0; i < t->hcap; i++) {
              Val ek = t->entries[i].key;
              if (ek != V_NIL && ek != V_DEADKEY && t->entries[i].val != V_NIL) mark_bigint_if_minor(ek);
            }
          } else {
            gc_weak_kv.push_back(t);
            uint32_t an = t->asize < t->acap ? t->asize : t->acap;
            for (uint32_t i = 0; i < an; i++) mark_bigint_if_minor(t->arr[i]);
            if (t->hcount > 0) for (uint32_t i = 0; i < t->hcap; i++) {
              Val ek = t->entries[i].key;
              if (ek != V_NIL && ek != V_DEADKEY && t->entries[i].val != V_NIL) {
                mark_bigint_if_minor(ek);
                mark_bigint_if_minor(t->entries[i].val);
              }
            }
          }
          prev_dirty[keep_dirty++] = o;
          continue;
        }
        uint32_t an = t->asize < t->acap ? t->asize : t->acap;
        for (uint32_t i = 0; i < an; i++) {
          Val v = t->arr[i];
          if (val_is_young(v)) { saw_young = true; mark_val_minor(v); }
        }
        if (t->hcount > 0) {
          bool has_tomb = false;
          for (uint32_t i = 0; i < t->hcap; i++) {
            Val ek = t->entries[i].key;
            if (ek != V_NIL && ek != V_DEADKEY) {
              Val ev = t->entries[i].val;
              if (ev != V_NIL) {
                if (val_is_young(ek)) { saw_young = true; mark_val_minor(ek); }
                if (val_is_young(ev)) { saw_young = true; mark_val_minor(ev); }
              } else { has_tomb = true; if (val_is_young(ek)) saw_young = true; }
            }
          }
          if (has_tomb) gc_tomb_tabs.push_back(t);
        }
      } else if (o->kind == GC_UPVAL) {
        Val v = *((Upval*)o)->loc;
        if (val_is_young(v)) { saw_young = true; mark_val_minor(v); }
      } else if (o->kind == GC_CLOS) {
        Clos* c = (Clos*)o;
        for (uint32_t i = 0; i < c->nup; i++) {
          if (c->upvs[i] && c->upvs[i]->gen == 0) { saw_young = true; mark_upv_minor(c->upvs[i]); }
        }
      }
      if (saw_young) prev_dirty[keep_dirty++] = o;
    }
    prev_dirty.resize(keep_dirty);
    // Ephemeron convergence for minor GC
    auto converge_ephem_minor = [&]() {
      bool ch = true;
      while (ch) {
        ch = false;
        for (Tab* t : gc_ephemerons) {
          uint32_t an = t->asize < t->acap ? t->asize : t->acap;
          for (uint32_t i = 0; i < an; i++) {
            if (t->arr[i] != V_NIL && !is_val_alive_minor(t->arr[i])) { mark_val_minor(t->arr[i]); ch = true; }
          }
          if (t->hcount > 0) {
            for (uint32_t i = 0; i < t->hcap; i++) {
              Val k = t->entries[i].key, v = t->entries[i].val;
              if (k != V_NIL && k != V_DEADKEY && v != V_NIL && is_val_alive_minor(k) && !is_val_alive_minor(v)) {
                mark_val_minor(v); ch = true;
              }
            }
          }
        }
      }
    };
    if (!gc_ephemerons.empty()) converge_ephem_minor();
    for (Tab* t : gc_weak_v) tab_clear_weak_vals(t, true);
    for (Tab* t : gc_weak_kv) tab_clear_weak_vals(t, true);
    // Resurrect unreachable young finalizable tables (LIFO order)
    if (!finalizables.empty()) {
      bool any_res = false;
      for (int idx = (int)finalizables.size() - 1; idx >= 0; idx--) {
        Tab* ft = finalizables[idx];
        if (!(ft->flags & 1) || ft->host_ref != 0) { finalizables.erase(finalizables.begin() + idx); continue; }
        if (ft->gen == 0 && !ft->mark) {
          ft->flags = (ft->flags & ~1) | 2;
          finalizables.erase(finalizables.begin() + idx);
          tobefnz.push_back(ft);
          mark_tab_minor(ft);
          any_res = true;
        }
      }
      if (any_res && !gc_ephemerons.empty()) converge_ephem_minor();
    }
    for (Tab* t : gc_ephemerons) tab_clear_weak_keys(t, true);
    for (Tab* t : gc_weak_kv) tab_clear_weak_keys(t, true);
    for (Tab* t : gc_tomb_tabs) tab_clear_dead_tombs(t, true);
    clear_weak_str_caches(true);
    clear_weak_jit_and_ics(true);
    scrub_stacks(true);

    GCHdr* o = young_head;
    young_head = nullptr;
    uint32_t surv = 0;
    while (o) {
      GCHdr* nx = o->next;
      if (o->mark) {
        o->mark = 0;
        if (o->age >= 1 && o->kind != GC_OBJ) {
          o->gen = 1;
          o->next = old_head; old_head = o;
          old_count++;
          if (o->kind == GC_TAB || o->kind == GC_UPVAL || o->kind == GC_CLOS) prev_dirty.push_back(o);
        } else {
          if (o->age < 1) o->age = 1;
          o->next = young_head; young_head = o;
          surv++;
        }
      } else {
        free_gc_obj(o);
      }
      o = nx;
    }
    if (surv > 0) {
      for (GCHdr* d : prev_dirty) {
        if (d->gen == 2) continue;
        bool hy = false;
        if (d->kind == GC_TAB) {
          Tab* t = (Tab*)d;
          if (t->mt && t->mt->gen == 0) hy = true;
          uint32_t an = t->asize < t->acap ? t->asize : t->acap;
          for (uint32_t i = 0; !hy && i < an; i++) if (val_is_young(t->arr[i])) hy = true;
          if (!hy && t->hcount > 0) {
            for (uint32_t i = 0; !hy && i < t->hcap; i++) {
              if (t->entries[i].key != V_NIL && t->entries[i].key != V_DEADKEY && (val_is_young(t->entries[i].key) || val_is_young(t->entries[i].val))) hy = true;
            }
          }
        } else if (d->kind == GC_UPVAL) {
          hy = val_is_young(*((Upval*)d)->loc);
        } else if (d->kind == GC_CLOS) {
          Clos* c = (Clos*)d;
          for (uint32_t i = 0; !hy && i < c->nup; i++) if (c->upvs[i] && c->upvs[i]->gen == 0) hy = true;
        }
        if (hy) { d->gen = 2; dirty_old.push_back(d); }
      }
    }
    young_allocs = surv;
    young_threshold = std::max<uint32_t>(4096, surv * 2);
    uint32_t n_freed_objs = freed_obj_count;
    freed_obj_ref = false; freed_obj_count = 0;
    in_gc = false;
    if (!tobefnz.empty()) run_finalizers();
    if (n_freed_objs > 0 && !closing && !state_destroying) {
      cum_freed_objs += n_freed_objs;
      uint32_t cur_f = RFBridge::g_frame;
      if (cum_freed_objs >= 64 && (last_host_gc_frame == 0 || cur_f - last_host_gc_frame >= 15)) {
        cum_freed_objs = 0;
        last_host_gc_frame = cur_f;
        rf.relieve(L);
      } else {
        rf.relieve(L);
      }
    }
    if (old_count >= old_threshold) gc_major();
  }
  void mark_val(Val v) {
    if (is_tab(v)) mark_tab(as_tab(v));
    else if (is_str(v)) { Str* s = as_str(v); if (s->gen != 3) s->mark = 1; }
    else if (is_clos(v)) mark_clos(as_clos(v));
    else if (is_obj(v)) as_objbox(v)->mark = 1;
    else if (is_box(v)) {
      Box* b = as_box(v);
      if (b->kind == GC_THREAD) mark_thread((Thread*)b);
      else if (b->kind == BOX_COWRAP) { b->mark = 1; mark_thread(b->co); }
      else if (b->kind == BOX_GMATCH) {
        GMatchState* gm = (GMatchState*)b;
        gm->mark = 1;
        if (gm->s && gm->s->gen != 3) gm->s->mark = 1;
        if (gm->pat && gm->pat->gen != 3) gm->pat->mark = 1;
      }
      else b->mark = 1;
    }
  }
  void mark_tab(Tab* t) {
    if (!t || t->mark) return;
    if (mark_depth >= 100) { gray_major.push_back(t); return; }
    MarkGuard _mg(this, false);
    t->mark = 1;
    if (__builtin_expect(t->host_ref != 0, 0)) return;
    if (t->mt) mark_tab(t->mt);
    uint8_t wm = get_weak_mode(t);
    if (wm != 0) {
      if (wm == 2) {
        gc_weak_v.push_back(t);
        uint32_t an = t->asize < t->acap ? t->asize : t->acap;
        for (uint32_t i = 0; i < an; i++) mark_bigint_if_major(t->arr[i]);
        if (t->hcount > 0) for (uint32_t i = 0; i < t->hcap; i++) {
          if (t->entries[i].key != V_NIL && t->entries[i].key != V_DEADKEY && t->entries[i].val != V_NIL) {
            mark_val(t->entries[i].key);
            mark_bigint_if_major(t->entries[i].val);
          }
        }
      } else if (wm == 1) {
        gc_ephemerons.push_back(t);
        if (t->hcount > 0) for (uint32_t i = 0; i < t->hcap; i++) {
          if (t->entries[i].key != V_NIL && t->entries[i].key != V_DEADKEY && t->entries[i].val != V_NIL) mark_bigint_if_major(t->entries[i].key);
        }
      } else {
        gc_weak_kv.push_back(t);
        uint32_t an = t->asize < t->acap ? t->asize : t->acap;
        for (uint32_t i = 0; i < an; i++) mark_bigint_if_major(t->arr[i]);
        if (t->hcount > 0) for (uint32_t i = 0; i < t->hcap; i++) {
          if (t->entries[i].key != V_NIL && t->entries[i].key != V_DEADKEY && t->entries[i].val != V_NIL) {
            mark_bigint_if_major(t->entries[i].key);
            mark_bigint_if_major(t->entries[i].val);
          }
        }
      }
      return;
    }
    uint32_t an = t->asize < t->acap ? t->asize : t->acap;
    for (uint32_t i = 0; i < an; i++) mark_val(t->arr[i]);
    if (t->hcount > 0) {
      bool has_tomb = false;
      for (uint32_t i = 0; i < t->hcap; i++) {
        Val ek = t->entries[i].key;
        if (ek != V_NIL && ek != V_DEADKEY) {
          if (t->entries[i].val != V_NIL) {
            mark_val(ek);
            mark_val(t->entries[i].val);
          } else has_tomb = true;
        }
      }
      if (has_tomb) gc_tomb_tabs.push_back(t);
    }
  }
  void mark_upv(Upval* u) {
    if (!u || u->mark) return;
    u->mark = 1;
    mark_val(*u->loc);
  }
  void mark_clos(Clos* c) {
    if (!c || c->mark) return;
    if (mark_depth >= 100) { gray_major.push_back(c); return; }
    MarkGuard _mg(this, false);
    c->mark = 1;
    for (uint32_t i = 0; i < c->nup; i++) mark_upv(c->upvs[i]);
  }
  void gc_major() {
    if (in_gc) return;
    in_gc = true;
    freed_host_ref = false; freed_obj_ref = false;
    dirty_old.clear();
    gc_weak_v.clear(); gc_ephemerons.clear(); gc_weak_kv.clear(); gc_tomb_tabs.clear();
    mark_tab(G);
    mark_tab(string_tab);
    mark_tab(string_mt);
    mark_tab(sdk_tab);
    if (host_sentinel_mt) mark_tab(host_sentinel_mt);
    for (Clos* c : rooted_closures) mark_clos(c);
    for (auto& kv : host_pinned_clos) mark_clos(kv.first);
    for (auto& kv : host_pinned_boxes) mark_val(make_ptr(TAG_BOX, kv.first));
    for (auto& kv : host_pinned_threads) mark_thread(kv.first);
    for (Str* s : pinned_strs) if (s->gen != 3) s->mark = 1;
    for (Tab* ft : tobefnz) mark_tab(ft);
    for (uint32_t i = 0; i < sud_cap; i++) if (sud_cache[i].v) sud_cache[i].v->mark = 1;
    for (auto& e : rf_method_pool) if (e.void_learned) mark_val(e.void_val);
    for (auto& kv : widx_cache) if (kv.second.is_fn) mark_val(kv.second.fn);
    if (main_thread) mark_thread(main_thread);
    if (cur_thread && cur_thread != main_thread) mark_thread(cur_thread);
    for (Thread* th : live_threads) {
      if (th->status == TH_NORMAL || th->status == TH_RUNNING) mark_thread(th);
    }
    mark_call_segs(false);
    for (Val v : yield_buf) mark_val(v);
    for (Val* p = stack; p < top; p++) mark_val(*p);
    for (uint32_t i = 0; i < varg_top; i++) mark_val(vargs[i]);
    for (Upval* u = open_upvs; u; u = u->next_open) mark_upv(u);
    auto converge_ephem = [&]() {
      bool ch = true;
      while (ch) {
        ch = false;
        for (Tab* t : gc_ephemerons) {
          uint32_t an = t->asize < t->acap ? t->asize : t->acap;
          for (uint32_t i = 0; i < an; i++) {
            if (t->arr[i] != V_NIL && !is_val_alive_major(t->arr[i])) { mark_val(t->arr[i]); ch = true; }
          }
          if (t->hcount > 0) {
            for (uint32_t i = 0; i < t->hcap; i++) {
              Val k = t->entries[i].key, v = t->entries[i].val;
              if (k != V_NIL && k != V_DEADKEY && v != V_NIL && is_val_alive_major(k) && !is_val_alive_major(v)) {
                mark_val(v); ch = true;
              }
            }
          }
        }
      }
    };
    if (!gc_ephemerons.empty()) converge_ephem();
    // Clear weak values BEFORE finalizer resurrection (Lua 5.4 spec)
    for (Tab* t : gc_weak_v) tab_clear_weak_vals(t, false);
    for (Tab* t : gc_weak_kv) tab_clear_weak_vals(t, false);
    // Resurrect unreachable finalizables in reverse registration order (LIFO)
    if (!finalizables.empty()) {
      bool any_res = false;
      for (int idx = (int)finalizables.size() - 1; idx >= 0; idx--) {
        Tab* ft = finalizables[idx];
        if (!(ft->flags & 1) || ft->host_ref != 0) { finalizables.erase(finalizables.begin() + idx); continue; }
        if (!ft->mark) {
          ft->flags = (ft->flags & ~1) | 2;
          finalizables.erase(finalizables.begin() + idx);
          tobefnz.push_back(ft);
          mark_tab(ft);
          any_res = true;
        }
      }
      if (any_res && !gc_ephemerons.empty()) converge_ephem();
    }
    // Clear weak keys AFTER finalizer resurrection (Lua 5.4 spec)
    for (Tab* t : gc_ephemerons) tab_clear_weak_keys(t, false);
    for (Tab* t : gc_weak_kv) tab_clear_weak_keys(t, false);
    for (Tab* t : gc_tomb_tabs) tab_clear_dead_tombs(t, false);
    clear_weak_str_caches(false);
    clear_weak_jit_and_ics(false);
    scrub_stacks(false);
    GCHdr** pp = &old_head;
    uint32_t kept = 0;
    while (GCHdr* o = *pp) {
      if (o->mark) { o->mark = 0; o->gen = 1; pp = &o->next; kept++; }
      else { *pp = o->next; free_gc_obj(o); }
    }
    GCHdr* y = young_head; young_head = nullptr; young_allocs = 0;
    while (y) {
      GCHdr* nx = y->next;
      if (y->mark) { y->mark = 0; y->gen = 1; y->next = old_head; old_head = y; kept++; }
      else free_gc_obj(y);
      y = nx;
    }
    old_count = kept;
    old_threshold = std::max<uint32_t>(65536, kept * 4);
    bool do_host_gc = freed_obj_ref;
    freed_host_ref = false; freed_obj_ref = false; freed_obj_count = 0;
    in_gc = false;
    if (!tobefnz.empty()) run_finalizers();
    if (do_host_gc && !closing && !state_destroying) rf.relieve(L);
  }

  // ---- Upvalues & To-Be-Closed (<close>) ----
  inline Upval* find_or_create_upv(Val* loc) {
    Upval** pp = &open_upvs;
    while (*pp && (*pp)->loc > loc) pp = &(*pp)->next_open;
    if (*pp && (*pp)->loc == loc) return *pp;
    Upval* u = alloc_upv(loc);
    u->next_open = *pp;
    *pp = u;
    return u;
  }
  inline void close_upvs_only(Val* level) {
    while (open_upvs && open_upvs->loc >= level) {
      Upval* u = open_upvs;
      open_upvs = u->next_open;
      u->closed = *u->loc;
      u->loc = &u->closed;
      u->next_open = nullptr;
      wb_val(u, u->closed);
    }
  }
  void new_tbc(Val* slot) {
    Val v = *slot;
    if (v == V_NIL || v == V_FALSE) return;
    Val mm = get_mm(v, S_mm_close);
    if (mm == V_NIL) {
      Proto* ep = nullptr; int epc = -1;
      if (get_err_frame(1, ep, epc) && ep && epc >= 0 && (uint32_t)epc < ep->ncode) {
        uint32_t ei = ep->code[epc];
        if ((ei & 0x7f) == 55) {
          Str* vn = ep->get_local_name((int)((ei >> 7) & 0xff) + 1, epc);
          if (vn) { raise_fmt("variable '%s' got a non-closable value", vn->data); return; }
        }
      }
      raise("variable '<close>' got a non-closable value");
      return;
    }
    tbc.push_back(slot);
    tbc_top = (int)tbc.size();
  }
  void close_tbc(Val* level, bool is_err) {
    while (tbc_top > 0 && tbc[tbc_top - 1] >= level) {
      Val* slot = tbc.back();
      tbc.pop_back();
      tbc_top = (int)tbc.size();
      close_upvs_only(slot);
      Val v = *slot;
      if (v == V_NIL || v == V_FALSE) continue;
      Val mm = get_mm(v, S_mm_close);
      Val prev_ev = is_err ? err_val : V_NIL;
      err = false; err_val = V_NIL;
      if (mm == V_NIL) {
        raise("metamethod 'close' is not callable");
        is_err = true;
        continue;
      }
      Val args[2] = {v, prev_ev};
      call_val(mm, args, 2, nullptr, 0, nullptr);
      if (err) {
        is_err = true;
      } else if (is_err) {
        err = true; err_val = prev_ev;
      }
    }
  }
  inline void close_upvs(Val* level, bool is_err = false) {
    if (__builtin_expect(tbc_top > 0 && tbc[tbc_top - 1] >= level, 0)) close_tbc(level, is_err);
    close_upvs_only(level);
  }

  // ---- Comparisons & tostring ----
  static inline bool int_eq_flt(int64_t i, double f) {
    if (f != f) return false;
    if (f < -9223372036854775808.0 || f >= 9223372036854775808.0) return false;
    int64_t fi = (int64_t)f;
    return (double)fi == f && fi == i;
  }
  bool val_eq(Val a, Val b) {
    if (a == b) return !is_flt(a) || as_flt(a) == as_flt(a);
    if (is_num(a) && is_num(b)) {
      if (is_flt(a) && is_flt(b)) return as_flt(a) == as_flt(b);
      if (is_int(a) && is_int(b)) return as_int(a) == as_int(b);
      if (is_int(a)) return int_eq_flt(as_int(a), as_flt(b));
      return int_eq_flt(as_int(b), as_flt(a));
    }
    if (is_box(a) && is_box(b)) {
      Box *ba = as_box(a), *bb = as_box(b);
      if (ba->kind == BOX_LUD && bb->kind == BOX_LUD) return ba->def.ptr == bb->def.ptr;
      if (ba->kind == BOX_VEC3 && bb->kind == BOX_VEC3 && rf.v3_fast_eq) {
        const float *fa = box_floats(ba), *fb = box_floats(bb);
        return fa[0] == fb[0] && fa[1] == fb[1] && fa[2] == fb[2];
      }
      if (ba->kind == BOX_VEC4 && bb->kind == BOX_VEC4 && rf.v4_fast_eq) {
        const float *fa = box_floats(ba), *fb = box_floats(bb);
        return fa[0] == fb[0] && fa[1] == fb[1] && fa[2] == fb[2] && fa[3] == fb[3];
      }
      if (ba->kind == BOX_HOST && bb->kind == BOX_HOST) {
        int top0 = lua_gettop(L);
        lua_rawgeti(L, REG, ba->host_ref);
        lua_rawgeti(L, REG, bb->host_ref);
        bool eq = lua_rawequal(L, -2, -1) != 0;
        lua_settop(L, top0);
        if (eq) return true;
      }
    }
    auto is_ud_eq_val = [](Val v) -> bool {
      if (is_obj(v)) return true;
      if (is_box(v)) {
        uint8_t k = as_box(v)->kind;
        return k == BOX_VEC3 || k == BOX_VEC4 || k == BOX_QUAT || k == BOX_MAT4 ||
               k == BOX_TYPE || k == BOX_METHOD || k == BOX_FIELD || k == BOX_HOST;
      }
      return false;
    };
    if ((is_tab(a) && is_tab(b)) || (is_ud_eq_val(a) && is_ud_eq_val(b))) {
      Val mm = get_mm(a, S_mm_eq);
      if (mm == V_NIL) mm = get_mm(b, S_mm_eq);
      if (mm != V_NIL) {
        Val args[2] = {a, b}, res = V_NIL;
        call_val(mm, args, 2, &res, 1, nullptr);
        return is_truthy(res);
      }
    }
    return false;
  }
  bool val_lt(Val a, Val b) {
    if (is_int48(a) && is_int48(b)) return as_int48(a) < as_int48(b);
    if (is_flt(a) && is_flt(b)) return as_flt(a) < as_flt(b);
    if (is_num(a) && is_num(b)) {
      if (is_int(a) && is_int(b)) return as_int(a) < as_int(b);
      if (is_int(a)) {
        double f = as_flt(b); int64_t i = as_int(a);
        if (f != f) return false;
        if (f >= 9223372036854775808.0) return true;
        if (f < -9223372036854775808.0) return false;
        double fl = floor(f);
        return (i < (int64_t)fl) || (i == (int64_t)fl && fl < f);
      } else {
        double f = as_flt(a); int64_t i = as_int(b);
        if (f != f) return false;
        if (f < -9223372036854775808.0) return true;
        if (f >= 9223372036854775808.0) return false;
        double cl = ceil(f);
        return (int64_t)cl < i || (f < cl && (int64_t)cl <= i);
      }
    }
    if (is_str(a) && is_str(b)) {
      Str *sa = as_str(a), *sb = as_str(b);
      int c = memcmp(sa->data, sb->data, std::min(sa->len, sb->len));
      return c < 0 || (c == 0 && sa->len < sb->len);
    }
    Val mm = get_bin_mm(a, b, S_mm_lt);
    if (mm != V_NIL) {
      Val args[2] = {a, b}, res = V_NIL;
      call_val(mm, args, 2, &res, 1, nullptr);
      return is_truthy(res);
    }
    const char *ta = obj_type_name(a), *tb = obj_type_name(b);
    if (strcmp(ta, tb) == 0) raise_fmt("attempt to compare two %s values", ta);
    else raise_fmt("attempt to compare %s with %s", ta, tb);
    return false;
  }
  bool val_le(Val a, Val b) {
    if (is_int48(a) && is_int48(b)) return as_int48(a) <= as_int48(b);
    if (is_flt(a) && is_flt(b)) return as_flt(a) <= as_flt(b);
    if (is_num(a) && is_num(b)) {
      if (is_int(a) && is_int(b)) return as_int(a) <= as_int(b);
      return !val_lt(b, a) && (!is_flt(a) || as_flt(a) == as_flt(a)) && (!is_flt(b) || as_flt(b) == as_flt(b));
    }
    if (is_str(a) && is_str(b)) {
      Str *sa = as_str(a), *sb = as_str(b);
      int c = memcmp(sa->data, sb->data, std::min(sa->len, sb->len));
      return c < 0 || (c == 0 && sa->len <= sb->len);
    }
    Val mm = get_bin_mm(a, b, S_mm_le);
    if (mm != V_NIL) {
      Val args[2] = {a, b}, res = V_NIL;
      call_val(mm, args, 2, &res, 1, nullptr);
      return is_truthy(res);
    }
    const char *ta = obj_type_name(a), *tb = obj_type_name(b);
    if (strcmp(ta, tb) == 0) raise_fmt("attempt to compare two %s values", ta);
    else raise_fmt("attempt to compare %s with %s", ta, tb);
    return false;
  }
  bool val_cmp_imm(uint32_t op, Val va, int64_t sb, bool is_flt_imm) {
    Val vb = is_flt_imm ? make_flt((double)sb) : make_int(sb);
    if (op == 61) return val_eq(va, vb);
    if (op == 62) return val_lt(va, vb);
    if (op == 63) return val_le(va, vb);
    if (op == 64) return val_lt(vb, va);
    return val_le(vb, va);
  }
  Val val_len(Val vb) {
    if (is_str(vb)) return make_int(as_str(vb)->len);
    Val mm = get_mm(vb, S_mm_len);
    if (mm != V_NIL) {
      Val args[2] = {vb, vb}, res = V_NIL;
      call_val(mm, args, 2, &res, 1, nullptr);
      return res;
    }
    if (is_tab(vb)) return make_int(tab_len(as_tab(vb)));
    if (is_box(vb) && as_box(vb)->kind == BOX_HOST) {
      int top0 = lua_gettop(L);
      lua_rawgeti(L, REG, as_box(vb)->host_ref);
      lua_len(L, -1);
      Val r = from_host(L, -1);
      lua_settop(L, top0);
      return r;
    }
    int reg = -1; Proto* ep = nullptr; int epc = -1;
    if (get_err_frame(1, ep, epc) && ep && epc >= 0 && (uint32_t)epc < ep->ncode) {
      uint32_t ei = ep->code[epc];
      if ((ei & 0x7f) == 52) reg = (int)((ei >> 16) & 0xff);
    }
    raise_type_err("get length of", vb, reg);
    return V_NIL;
  }
  void val_concat(Val* regs, uint32_t a, uint32_t n) {
    if (n == 0) { regs[a] = make_ptr(TAG_STR, S_empty); return; }
    // Fast path: all strings or numbers (no metamethods needed!)
    bool all_sn = true;
    for (uint32_t i = 0; i < n; i++) {
      Val v = regs[a + i];
      if (!is_str(v) && !is_num(v)) { all_sn = false; break; }
    }
    if (__builtin_expect(all_sn, 1)) {
      char buf[512]; size_t tot = 0; Str* ss[32];
      if (n <= 32) {
        for (uint32_t i = 0; i < n; i++) { ss[i] = val_tostring(regs[a + i]); tot += ss[i]->len; }
        char* p2 = tot < sizeof(buf) ? buf : (char*)malloc(tot);
        size_t off = 0;
        for (uint32_t i = 0; i < n; i++) { memcpy(p2 + off, ss[i]->data, ss[i]->len); off += ss[i]->len; }
        regs[a] = make_str(p2, tot);
        if (p2 != buf) free(p2);
      } else {
        std::string out;
        for (uint32_t i = 0; i < n; i++) { Str* s = val_tostring(regs[a + i]); out.append(s->data, s->len); }
        regs[a] = make_str(out.data(), out.size());
      }
      return;
    }
    // Standard right-to-left Lua 5.4 concat with __concat metamethod
    uint32_t top_i = n;
    while (top_i > 1) {
      Val rhs = regs[a + top_i - 1], lhs = regs[a + top_i - 2];
      if ((is_str(lhs) || is_num(lhs)) && (is_str(rhs) || is_num(rhs))) {
        Str *sl = val_tostring(lhs), *sr = val_tostring(rhs);
        size_t tot = sl->len + sr->len;
        char buf[512]; char* p2 = tot < sizeof(buf) ? buf : (char*)malloc(tot);
        memcpy(p2, sl->data, sl->len); memcpy(p2 + sl->len, sr->data, sr->len);
        regs[a + top_i - 2] = make_str(p2, tot);
        if (p2 != buf) free(p2);
        top_i--;
      } else {
        Val mm = get_bin_mm(lhs, rhs, S_mm_concat);
        if (mm == V_NIL) {
          bool bad_rhs = (is_str(lhs) || is_num(lhs));
          Val bad = bad_rhs ? rhs : lhs;
          int bad_reg = (int)(bad_rhs ? (a + top_i - 1) : (a + top_i - 2));
          raise_type_err("concatenate", bad, bad_reg);
          return;
        }
        Val args[2] = {lhs, rhs}, res = V_NIL;
        call_val(mm, args, 2, &res, 1, nullptr);
        if (err) return;
        regs[a + top_i - 2] = res;
        top_i--;
      }
    }
  }
  inline Str* int_to_str(int64_t x) {
    uint32_t h = (uint32_t)((uint64_t)x * 11400714819323198485ULL >> 52) & I2S_MASK;
    if (i2s[h].used && i2s[h].k == x) return i2s[h].s;
    char buf[32];
    auto r = std::to_chars(buf, buf + 32, x);
    Str* s = intern(buf, r.ptr - buf);
    i2s[h] = {x, s, true};
    return s;
  }
  Str* val_tostring(Val v) {
    if (is_str(v)) return as_str(v);
    if (is_int(v)) return int_to_str(as_int(v));
    if (is_flt(v)) {
      char buf[48];
      double d = as_flt(v);
      int n = snprintf(buf, sizeof(buf), "%.14g", d);
      if (strspn(buf, "-0123456789") == (size_t)n) { buf[n++] = '.'; buf[n++] = '0'; buf[n] = '\0'; }
      return intern(buf, n);
    }
    if (v == V_NIL) return S_nil;
    if (v == V_TRUE) return S_true;
    if (v == V_FALSE) return S_false;
    if (is_tab(v)) {
      Tab* t = as_tab(v);
      if (t->mt) {
        Val mm = get_mm(v, S_mm_tostring);
        if (mm != V_NIL) {
          Val res = V_NIL; call_val(mm, &v, 1, &res, 1, nullptr);
          if (err) return S_empty;
          if (is_str(res)) return as_str(res);
          if (is_num(res)) return val_tostring(res);
          raise("'__tostring' must return a string"); return S_empty;
        }
        Val nm = get_mm(v, S_mm_name);
        if (is_str(nm)) {
          char buf[128]; int n = snprintf(buf, sizeof(buf), "%s: %p", as_str(nm)->data, (void*)t);
          return intern(buf, n);
        }
      }
      char buf[48]; int n = snprintf(buf, sizeof(buf), "table: %p", (void*)t); return intern(buf, n);
    }
    if (is_clos(v)) { char buf[48]; int n = snprintf(buf, sizeof(buf), "function: %p", (void*)as_clos(v)); return intern(buf, n); }
    if (is_cfn(v)) { char buf[48]; int n = snprintf(buf, sizeof(buf), "function: 0x%x", (unsigned)as_cfn(v)); return intern(buf, n); }
    if (is_box(v) && as_box(v)->kind == GC_THREAD) { char buf[48]; int n = snprintf(buf, sizeof(buf), "thread: %p", (void*)as_box(v)); return intern(buf, n); }
    if (is_box(v) && as_box(v)->kind == BOX_LUD) { char buf[48]; int n = snprintf(buf, sizeof(buf), "userdata: %p", as_box(v)->def.ptr); return intern(buf, n); }
    if (is_obj(v) || is_box(v)) {
      Val mm = get_mm(v, S_mm_tostring);
      if (mm != V_NIL) {
        Val res = V_NIL; call_val(mm, &v, 1, &res, 1, nullptr);
        if (err) return S_empty;
        if (is_str(res)) return as_str(res);
        if (is_num(res)) return val_tostring(res);
        raise("'__tostring' must return a string"); return S_empty;
      }
      if (is_box(v) && as_box(v)->kind == BOX_HOST) {
        if (!RFBridge::host_room(L)) { raise("C stack overflow"); return S_empty; }
        int top0 = lua_gettop(L);
        lua_rawgeti(L, REG, rf.r_tostring);
        lua_rawgeti(L, REG, as_box(v)->host_ref);
        if (rf.pcall(L, 1, 1) == 0 && lua_type(L, -1) == TSTR) {
          size_t len; const char* s = lua_tolstring(L, -1, &len);
          Str* r = intern(s, len);
          lua_settop(L, top0);
          return r;
        }
        lua_settop(L, top0);
      }
      if (is_obj(v)) { char buf[48]; int n = snprintf(buf, sizeof(buf), "userdata: %p", (void*)as_obj(v)); return intern(buf, n); }
    }
    char buf[48]; int n = snprintf(buf, sizeof(buf), "userdata: %p", as_ptr(v)); return intern(buf, n);
  }

  // ---- Host Lua bridge ----
  struct ClosPin { VM* vm; Clos* cl; const void* pure_host_ptr; };
  struct BoxPin { VM* vm; Box* b; };
  struct ThreadPin { VM* vm; Thread* th; const void* host_ptr; };
  static int vm_trampoline(LS* L);
  static int vm_cfn_trampoline(LS* L);
  static int vm_box_call_trampoline(LS* L);
  static int clos_pin_gc(LS* L);
  static int box_pin_gc(LS* L);
  static int thread_pin_gc(LS* L);

  __attribute__((noinline)) void promote_tab_to_host(LS* L, Tab* t) {
    if (t == G) { FL_NOGC(L, lua_getglobal(L, "_G")); return; }
    if (t->host_ref != 0) { lua_rawgeti(L, REG, t->host_ref); return; }
    lua_checkstack(L, 12);
    if (t->ver == 1) tab_bump_ver_any(t);
    t->ver = 2;
    t->flags &= ~1; // host Lua GC will handle __gc on the real host table
    uint32_t narr = t->asize < t->acap ? t->asize : t->acap;
    std::vector<std::pair<Val, Val>> kvs;
    kvs.reserve(narr + t->hcount);
    for (uint32_t i = 0; i < narr; i++) {
      if (t->arr[i] != V_NIL) kvs.push_back({make_int((int64_t)i + 1), t->arr[i]});
    }
    if (t->hcount > 0) {
      for (uint32_t i = 0; i < t->hcap; i++) {
        Val ek = t->entries[i].key;
        if (ek != V_NIL && ek != V_DEADKEY && t->entries[i].val != V_NIL) {
          kvs.push_back({ek, t->entries[i].val});
        }
      }
    }
    Tab* orig_mt = t->mt;
    if (t->arr && t->arr != t->small_arr) free_buf(t->arr, t->acap * sizeof(Val));
    if (t->entries != t->small) free_buf(t->entries, t->hcap * sizeof(Entry));
    t->arr = t->small_arr; t->acap = 0; t->asize = 0;
    t->entries = t->small; t->hcap = 1; t->hcount = 0; t->small[0] = {V_NIL, V_NIL};
    t->mt = host_sentinel_mt;
    t->pinned_mask = 0;

    FL_NOGC(L, lua_createtable(L, (int)narr, (int)(kvs.size() > narr ? kvs.size() - narr : 0)));
    const void* ptr = lua_topointer(L, -1);
    lua_pushvalue(L, -1);
    FL_NOGC(L, t->host_ref = luaL_ref(L, REG));
    t->host_ptr = ptr;
    host_tab_to_vm[ptr] = t;

    for (auto& kv : kvs) {
      push_to_host(L, kv.first);
      push_to_host(L, kv.second);
      FL_NOGC(L, lua_rawset(L, -3));
    }
    if (orig_mt) {
      push_to_host(L, make_ptr(TAG_TAB, orig_mt));
      lua_setmetatable(L, -2);
    }
  }

  void push_to_host(LS* L, Val v, int depth_lim = 0) {
    (void)depth_lim;
    if (v == V_NIL) { lua_pushnil(L); return; }
    if (v == V_FALSE) { lua_pushboolean(L, 0); return; }
    if (v == V_TRUE) { lua_pushboolean(L, 1); return; }
    if (is_flt(v)) { lua_pushnumber(L, as_flt(v)); return; }
    if (is_int(v)) { lua_pushinteger(L, as_int(v)); return; }
    if (is_str(v)) { push_host_key(L, as_str(v)); return; }
    if (is_obj(v)) { lua_rawgeti(L, REG, as_objbox(v)->host_ref); return; }
    if (is_clos(v)) {
      Clos* c = as_clos(v);
      lua_rawgeti(L, REG, clos_proxy_cache_ref);
      lua_rawgetp(L, -1, c);
      if (lua_type(L, -1) != TNIL) { lua_rotate(L, -2, 1); pop(L, 1); return; }
      pop(L, 1);
      ClosPin* pin = nullptr;
      FL_NOGC(L, pin = (ClosPin*)lua_newuserdatauv(L, sizeof(ClosPin), 0));
      pin->vm = this; pin->cl = c; pin->pure_host_ptr = nullptr;
      lua_rawgeti(L, REG, clos_pin_mt_ref);
      lua_setmetatable(L, -2);
      host_pinned_clos[c]++;
      FL_NOGC(L, lua_pushcclosure(L, vm_trampoline, 1); lua_pushvalue(L, -1); lua_rawsetp(L, -3, c));
      lua_rotate(L, -2, 1); pop(L, 1);
      return;
    }
    if (is_cfn(v)) {
      NativeId nid = (NativeId)as_cfn(v);
      lua_rawgeti(L, REG, cfn_proxy_cache_ref);
      lua_rawgeti(L, -1, (I)nid);
      if (lua_type(L, -1) != TNIL) { lua_rotate(L, -2, 1); pop(L, 1); return; }
      pop(L, 1);
      lua_pushlightuserdata(L, this);
      lua_pushinteger(L, (I)nid);
      FL_NOGC(L, lua_pushcclosure(L, vm_cfn_trampoline, 2); lua_pushvalue(L, -1); lua_rawseti(L, -3, (I)nid));
      lua_rotate(L, -2, 1); pop(L, 1);
      return;
    }
    if (is_box(v)) {
      Box* b = as_box(v);
      switch (b->kind) {
        case BOX_HOST: lua_rawgeti(L, REG, b->host_ref); return;
        case BOX_LUD: lua_pushlightuserdata(L, b->def.ptr); return;
        case BOX_VEC3:
        case BOX_VEC4:
        case BOX_QUAT: {
          if (b->extra) { lua_rawgeti(L, REG, b->pv.host_ref); return; }
          Table* mt = (b->kind == BOX_VEC3) ? rf.t_v3 : (b->kind == BOX_VEC4 ? rf.t_v4 : rf.t_q);
          int cnt = (b->kind == BOX_VEC3) ? 3 : 4;
          if (!mt) { lua_pushnil(L); return; }
          rf.push_floats(L, mt, b->v, cnt);
          float* d = (float*)RFBridge::ud_ptr(L, -1);
          const void* uptr = lua_topointer(L, -1);
          int href = LUA_NOREF;
          lua_pushvalue(L, -1);
          FL_NOGC(L, href = luaL_ref(L, REG));
          b->pv.vp = d;
          b->pv.host_ref = href;
          b->extra = 1;
          host_vec_to_box[uptr] = b;
          box_to_host_vec_ptr[b] = uptr;
          return;
        }
        case BOX_MAT4: lua_pushnil(L); return;
        case BOX_TYPE:
        case BOX_METHOD:
        case BOX_FIELD:
          if (b->def.host_ref > 0) lua_rawgeti(L, REG, b->def.host_ref);
          else lua_pushnil(L);
          return;
        case BOX_COWRAP:
        case BOX_GMATCH:
        case BOX_BOUND: {
          lua_rawgeti(L, REG, box_proxy_cache_ref);
          lua_rawgetp(L, -1, b);
          if (lua_type(L, -1) != TNIL) { lua_rotate(L, -2, 1); pop(L, 1); return; }
          pop(L, 1);
          BoxPin* pin = nullptr;
          FL_NOGC(L, pin = (BoxPin*)lua_newuserdatauv(L, sizeof(BoxPin), 0));
          pin->vm = this; pin->b = b;
          lua_rawgeti(L, REG, box_pin_mt_ref);
          lua_setmetatable(L, -2);
          host_pinned_boxes[b]++;
          FL_NOGC(L, lua_pushcclosure(L, vm_box_call_trampoline, 1); lua_pushvalue(L, -1); lua_rawsetp(L, -3, b));
          lua_rotate(L, -2, 1); pop(L, 1);
          return;
        }
        case GC_THREAD: {
          Thread* th = (Thread*)b;
          lua_rawgeti(L, REG, thread_proxy_cache_ref);
          lua_rawgetp(L, -1, th);
          if (lua_type(L, -1) != TNIL) { lua_rotate(L, -2, 1); pop(L, 1); return; }
          pop(L, 1);
          FL_NOGC(L, lua_newthread(L));
          const void* hptr = lua_topointer(L, -1);
          host_thread_to_vm[hptr] = th;
          lua_pushvalue(L, -1);
          FL_NOGC(L, lua_rawsetp(L, -3, th));
          lua_rawgeti(L, REG, thread_pin_tab_ref);
          lua_pushvalue(L, -2);
          ThreadPin* tpin = nullptr;
          FL_NOGC(L, tpin = (ThreadPin*)lua_newuserdatauv(L, sizeof(ThreadPin), 0));
          tpin->vm = this; tpin->th = th; tpin->host_ptr = hptr;
          lua_rawgeti(L, REG, thread_pin_mt_ref);
          lua_setmetatable(L, -2);
          host_pinned_threads[th]++;
          FL_NOGC(L, lua_rawset(L, -3));
          pop(L, 1); // pop thread_pin_tab
          lua_rotate(L, -2, 1); pop(L, 1); // pop cache, leave hco
          return;
        }
        default: lua_pushnil(L); return;
      }
    }
    if (is_tab(v)) {
      Tab* t = as_tab(v);
      if (t->host_ref != 0) { lua_rawgeti(L, REG, t->host_ref); return; }
      promote_tab_to_host(L, t);
      return;
    }
    lua_pushnil(L);
  }

  Val from_host(LS* L, int idx, int depth_lim = 0) {
    (void)depth_lim;
    if (idx < 0) idx = lua_gettop(L) + idx + 1;
    int t = lua_type(L, idx);
    switch (t) {
      case TNIL: return V_NIL;
      case TBOOL: return lua_toboolean(L, idx) ? V_TRUE : V_FALSE;
      case TNUM:
        if (lua_isinteger(L, idx)) return make_int(lua_tointegerx(L, idx, 0));
        return make_flt(lua_tonumberx(L, idx, 0));
      case TSTR: {
        size_t len; const char* s = lua_tolstring(L, idx, &len);
        return make_str(s, len);
      }
      case TTAB: {
        const void* ptr = lua_topointer(L, idx);
        auto it = host_tab_to_vm.find(ptr);
        if (it != host_tab_to_vm.end()) return make_ptr(TAG_TAB, it->second);
        int ref = LUA_NOREF;
        lua_pushvalue(L, idx);
        FL_NOGC(L, ref = luaL_ref(L, REG));
        Tab* nt = alloc_tab(0, 0);
        nt->asize = 0; nt->acap = 0; nt->hcap = 1; nt->hcount = 0;
        nt->entries = nt->small; nt->small[0] = {V_NIL, V_NIL};
        nt->mt = host_sentinel_mt;
        nt->ver = 2;
        nt->host_ref = ref;
        nt->host_ptr = ptr;
        host_tab_to_vm[ptr] = nt;
        return make_ptr(TAG_TAB, nt);
      }
      case TFUN: {
        CF cf = lua_tocfunction(L, idx);
        if (cf == vm_trampoline) {
          if (lua_getupvalue(L, idx, 1)) {
            ClosPin* pin = (ClosPin*)lua_touserdata(L, -1);
            pop(L, 1);
            if (pin && pin->vm == this && pin->cl) return make_ptr(TAG_CLOS, pin->cl);
          }
        } else if (cf == vm_cfn_trampoline) {
          if (lua_getupvalue(L, idx, 2)) {
            NativeId nid = (NativeId)lua_tointegerx(L, -1, 0);
            pop(L, 1);
            return make_cfn(nid);
          }
        } else if (cf == vm_box_call_trampoline) {
          if (lua_getupvalue(L, idx, 1)) {
            BoxPin* pin = (BoxPin*)lua_touserdata(L, -1);
            pop(L, 1);
            if (pin && pin->vm == this && pin->b) return make_ptr(TAG_BOX, pin->b);
          }
        }
        const void* fptr = lua_topointer(L, idx);
        auto it = host_fn_to_vm.find(fptr);
        if (it != host_fn_to_vm.end()) return make_ptr(TAG_BOX, it->second);
        int ref = LUA_NOREF;
        lua_pushvalue(L, idx);
        FL_NOGC(L, ref = luaL_ref(L, REG));
        Box* b = alloc_box(BOX_HOST);
        b->host_ref = ref;
        host_fn_to_vm[fptr] = b;
        box_to_host_fn_ptr[b] = fptr;
        return make_ptr(TAG_BOX, b);
      }
      case TTHR: {
        const void* ptr = lua_topointer(L, idx);
        auto it = host_thread_to_vm.find(ptr);
        if (it != host_thread_to_vm.end()) return make_ptr(TAG_BOX, it->second);
        int ref = LUA_NOREF;
        lua_pushvalue(L, idx);
        FL_NOGC(L, ref = luaL_ref(L, REG));
        return make_host(ref);
      }
      case TLUD: {
        Box* b = alloc_box(BOX_LUD);
        b->def.ptr = lua_touserdata(L, idx);
        b->def.host_ref = 0;
        return make_ptr(TAG_BOX, b);
      }
      case TUD: {
        const Table* mt = RFBridge::ud_mt(L, idx);
        if (mt) {
          void* p = RFBridge::ud_ptr(L, idx);
          if (p) {
            int mt_idx = rf.find_obj_mt(mt);
            if (mt_idx >= 0) return make_obj_from_stack(p, idx, (int16_t)mt_idx);
            if (mt == rf.mt_v3 || mt == rf.mt_v4 || mt == rf.mt_q) {
              const void* uptr = lua_topointer(L, idx);
              auto vit = host_vec_to_box.find(uptr);
              if (vit != host_vec_to_box.end()) return make_ptr(TAG_BOX, vit->second);
              GCKind bk = (mt == rf.mt_v3) ? BOX_VEC3 : (mt == rf.mt_v4 ? BOX_VEC4 : BOX_QUAT);
              Box* b = alloc_box(bk);
              int href = LUA_NOREF;
              lua_pushvalue(L, idx);
              FL_NOGC(L, href = luaL_ref(L, REG));
              b->pv.vp = (float*)p;
              b->pv.host_ref = href;
              b->extra = 1;
              host_vec_to_box[uptr] = b;
              box_to_host_vec_ptr[b] = uptr;
              return make_ptr(TAG_BOX, b);
            }
            if (mt == rf.mt_type)   return make_def_from_stack(BOX_TYPE, p, idx);
            if (mt == rf.mt_method) return make_def_from_stack(BOX_METHOD, p, idx);
            if (mt == rf.mt_field)  return make_def_from_stack(BOX_FIELD, p, idx);
            // Opportunistically learn new REManagedObject* subtype metatables (RETransform*, SystemArray*, etc.)
            mt_idx = rf.learn_obj_mt(L, idx);
            if (mt_idx >= 0) return make_obj_from_stack(p, idx, (int16_t)mt_idx);
          }
        }
        int href = LUA_NOREF;
        lua_pushvalue(L, idx);
        FL_NOGC(L, href = luaL_ref(L, REG));
        return make_host(href);
      }
      default: {
        int ref = LUA_NOREF;
        lua_pushvalue(L, idx);
        FL_NOGC(L, ref = luaL_ref(L, REG));
        return make_host(ref);
      }
    }
  }

  static int vm_dump_writer(LS*, const void* p, size_t sz, void* ud) {
    auto* v = (std::vector<uint8_t>*)ud;
    const uint8_t* b = (const uint8_t*)p;
    v->insert(v->end(), b, b + sz);
    return 0;
  }

  inline void push_host_key(LS* L, Str* s) {
    if (__builtin_expect(s->gen == 3, 1)) {
      uint32_t idx = s->hash & HK_MASK;
      if (__builtin_expect(host_key_cache[idx].s == s, 1)) {
        lua_rawgeti(L, REG, host_key_cache[idx].ref);
        return;
      }
      int ref = LUA_NOREF;
      FL_NOGC(L, lua_pushlstring(L, s->data, s->len); lua_pushvalue(L, -1); ref = luaL_ref(L, REG));
      if (host_key_cache[idx].s && host_key_cache[idx].ref > 0) luaL_unref(L, REG, host_key_cache[idx].ref);
      host_key_cache[idx] = {s, ref};
      return;
    }
    FL_NOGC(L, lua_pushlstring(L, s->data, s->len));
  }

  // Lift strictly 0-upvalue host Lua functions into VM closures (cached in pure_fn_fast_cache + weak-k pure_fn_cache_ref)
  Clos* try_lift_pure_host_fn(LS* L, int fn_idx) {
    if (fn_idx < 0) fn_idx = lua_gettop(L) + fn_idx + 1;
    const void* fptr = lua_topointer(L, fn_idx);
    auto it = pure_fn_fast_cache.find(fptr);
    if (__builtin_expect(it != pure_fn_fast_cache.end(), 1)) return it->second;
    lua_rawgeti(L, REG, pure_fn_cache_ref);
    lua_pushvalue(L, fn_idx);
    int ct = lua_rawget(L, -2);
    if (ct == TUD) {
      ClosPin* pin = (ClosPin*)lua_touserdata(L, -1);
      pop(L, 2);
      Clos* cl = (pin && pin->vm == this) ? pin->cl : nullptr;
      pure_fn_fast_cache[fptr] = cl;
      return cl;
    }
    if (ct == TBOOL) { pop(L, 2); pure_fn_fast_cache[fptr] = nullptr; return nullptr; }
    pop(L, 1); // pop nil; stack top is pure_fn_cache_ref
    bool is_pure = !lua_iscfunction(L, fn_idx);
    if (is_pure) {
      if (lua_getupvalue(L, fn_idx, 1) != nullptr) { pop(L, 1); is_pure = false; }
    }
    if (!is_pure) {
      lua_pushvalue(L, fn_idx);
      lua_pushboolean(L, 0);
      FL_NOGC(L, lua_rawset(L, -3));
      pop(L, 1);
      pure_fn_fast_cache[fptr] = nullptr;
      return nullptr;
    }
    lua_pushvalue(L, fn_idx);
    std::vector<uint8_t> buf;
    int dr = lua_dump(L, vm_dump_writer, &buf, 0);
    pop(L, 1);
    if (dr == 0) {
      bool prev_err = err; Val prev_ev = err_val;
      err = false; err_val = V_NIL;
      Proto* pr = undump(buf.data(), buf.size());
      bool ok = pr && !err && pr->nup == 0;
      err = prev_err; err_val = prev_ev;
      if (ok) {
        Clos* cl = alloc_clos(pr);
        lua_pushvalue(L, fn_idx);
        ClosPin* pin = nullptr;
        FL_NOGC(L, pin = (ClosPin*)lua_newuserdatauv(L, sizeof(ClosPin), 0));
        pin->vm = this; pin->cl = cl; pin->pure_host_ptr = fptr;
        lua_rawgeti(L, REG, clos_pin_mt_ref);
        lua_setmetatable(L, -2);
        host_pinned_clos[cl]++;
        FL_NOGC(L, lua_rawset(L, -3));
        pop(L, 1);
        pure_fn_fast_cache[fptr] = cl;
        return cl;
      }
    }
    lua_pushvalue(L, fn_idx);
    lua_pushboolean(L, 0);
    FL_NOGC(L, lua_rawset(L, -3));
    pop(L, 1);
    pure_fn_fast_cache[fptr] = nullptr;
    return nullptr;
  }

  inline int call_lifted_clos(Clos* cl, Val* args, int nargs, Val* dst, int nret) {
    if (__builtin_expect(cl->p->jit_fn != nullptr && cur_thread == main_thread, 1)) {
      return call_jit(cl, args, nargs, dst, nret);
    }
    return call_val(make_ptr(TAG_CLOS, cl), args, nargs, dst, nret, nullptr);
  }

  void push_to_host_copy_rec(LS* L, Val v, int seen_idx, int depth) {
    if (!is_tab(v)) { push_to_host(L, v); return; }
    Tab* t = as_tab(v);
    if (t == G) { FL_NOGC(L, lua_getglobal(L, "_G")); return; }
    if (t->host_ref != 0) { lua_rawgeti(L, REG, t->host_ref); return; }
    if (t->mt && tab_get_str(t->mt, make_ptr(TAG_STR, S_mm_gc)) != V_NIL) {
      promote_tab_to_host(L, t);
      return;
    }
    if (depth > 200 || !lua_checkstack(L, 12)) {
      promote_tab_to_host(L, t);
      return;
    }
    lua_rawgetp(L, seen_idx, t);
    if (lua_type(L, -1) != TNIL) return;
    pop(L, 1);
    uint32_t narr = t->asize < t->acap ? t->asize : t->acap;
    FL_NOGC(L, lua_createtable(L, (int)narr, (int)t->hcount));
    int tbl_idx = lua_gettop(L);
    lua_pushvalue(L, tbl_idx);
    FL_NOGC(L, lua_rawsetp(L, seen_idx, t));
    for (uint32_t i = 0; i < narr; i++) {
      if (t->arr[i] != V_NIL) {
        push_to_host_copy_rec(L, t->arr[i], seen_idx, depth + 1);
        FL_NOGC(L, lua_rawseti(L, tbl_idx, (I)(i + 1)));
      }
    }
    if (t->hcount > 0) {
      for (uint32_t i = 0; i < t->hcap; i++) {
        Val ek = t->entries[i].key;
        if (ek != V_NIL && ek != V_DEADKEY && t->entries[i].val != V_NIL) {
          push_to_host_copy_rec(L, ek, seen_idx, depth + 1);
          push_to_host_copy_rec(L, t->entries[i].val, seen_idx, depth + 1);
          FL_NOGC(L, lua_rawset(L, tbl_idx));
        }
      }
    }
    if (t->mt) {
      push_to_host_copy_rec(L, make_ptr(TAG_TAB, t->mt), seen_idx, depth + 1);
      lua_setmetatable(L, tbl_idx);
    }
  }
  void push_to_host_copy(LS* L, Val v) {
    if (!is_tab(v)) { push_to_host(L, v); return; }
    Tab* t = as_tab(v);
    if (t == G) { FL_NOGC(L, lua_getglobal(L, "_G")); return; }
    if (t->host_ref != 0) { lua_rawgeti(L, REG, t->host_ref); return; }
    if (t->hcount == 0 && !t->mt && t->asize <= 64) {
      uint32_t narr = t->asize < t->acap ? t->asize : t->acap;
      bool flat = true;
      for (uint32_t i = 0; i < narr; i++) if (is_tab(t->arr[i])) { flat = false; break; }
      if (flat) {
        FL_NOGC(L, lua_createtable(L, (int)narr, 0));
        for (uint32_t i = 0; i < narr; i++) {
          if (t->arr[i] != V_NIL) { push_to_host(L, t->arr[i]); FL_NOGC(L, lua_rawseti(L, -2, (I)(i + 1))); }
        }
        return;
      }
    }
    lua_checkstack(L, 12);
    FL_NOGC(L, lua_createtable(L, 0, 16));
    int seen_idx = lua_gettop(L);
    push_to_host_copy_rec(L, v, seen_idx, 0);
    lua_rotate(L, seen_idx, 1);
    pop(L, 1);
  }

  struct FromCopySeen {
    std::pair<const void*, Tab*> small[16];
    int n = 0;
    std::unordered_map<const void*, Tab*>* big = nullptr;
    ~FromCopySeen() { delete big; }
    Tab* find(const void* p) const {
      if (big) { auto it = big->find(p); return it != big->end() ? it->second : nullptr; }
      for (int i = 0; i < n; i++) if (small[i].first == p) return small[i].second;
      return nullptr;
    }
    void put(const void* p, Tab* t) {
      if (big) { (*big)[p] = t; return; }
      if (n < 16) { small[n++] = {p, t}; return; }
      big = new std::unordered_map<const void*, Tab*>();
      big->reserve(64);
      for (int i = 0; i < n; i++) (*big)[small[i].first] = small[i].second;
      (*big)[p] = t;
    }
  };
  Val from_host_copy_rec(LS* L, int idx, FromCopySeen& seen, int depth) {
    if (idx < 0) idx = lua_gettop(L) + idx + 1;
    if (lua_type(L, idx) != TTAB) return from_host(L, idx);
    const void* ptr = lua_topointer(L, idx);
    if (Tab* prev = seen.find(ptr)) return make_ptr(TAG_TAB, prev);
    auto it = host_tab_to_vm.find(ptr);
    if (it != host_tab_to_vm.end()) return make_ptr(TAG_TAB, it->second);
    if (lua_getmetatable(L, idx)) { pop(L, 1); return from_host(L, idx); }
    if (depth > 200 || !lua_checkstack(L, 8)) return from_host(L, idx);
    size_t alen = lua_rawlen(L, idx);
    Tab* nt = alloc_tab((uint32_t)(alen < 65536 ? alen : 65536), 4);
    seen.put(ptr, nt);
    lua_pushnil(L);
    while (lua_next(L, idx) != 0) {
      int val_idx = lua_gettop(L);
      int key_idx = val_idx - 1;
      Val vv = from_host_copy_rec(L, val_idx, seen, depth + 1);
      int kt = lua_type(L, key_idx);
      if (kt == TNUM && lua_isinteger(L, key_idx)) {
        tab_set_int(nt, (int64_t)lua_tointegerx(L, key_idx, 0), vv);
      } else if (kt == TSTR) {
        size_t kl; const char* ks = lua_tolstring(L, key_idx, &kl);
        tab_set_str(nt, make_str(ks, kl), vv);
      } else {
        Val kv = from_host_copy_rec(L, key_idx, seen, depth + 1);
        tab_rawset(nt, kv, vv);
      }
      pop(L, 1);
    }
    return make_ptr(TAG_TAB, nt);
  }
  Val from_host_copy(LS* L, int idx) {
    if (idx < 0) idx = lua_gettop(L) + idx + 1;
    if (lua_type(L, idx) != TTAB) return from_host(L, idx);
    FromCopySeen seen;
    return from_host_copy_rec(L, idx, seen, 0);
  }

  int call_host_field(int host_ref, Str* field, Val* args, int nargs, Val* dst, int nret) {
    int base_top = lua_gettop(L);
    if (__builtin_expect(nargs > 8, 0)) {
      if (!lua_checkstack(L, nargs + 16)) { lua_settop(L, base_top); raise("stack overflow (too many arguments)"); return 0; }
    }
    lua_rawgeti(L, REG, host_ref);
    uint8_t vcf = VC_NONE;
    if (__builtin_expect(is_vc_field_name(field), 0)) {
      auto hit = host_tab_to_vm.find(lua_topointer(L, base_top + 1));
      if (hit != host_tab_to_vm.end()) vcf = vc_flags_for_ns(resolve_host_ns(hit->second), field);
    }
    push_host_key(L, field);
    int ft = lua_rawget(L, -2);
    if (ft == TFUN) {
      if (!lua_iscfunction(L, -1)) {
        if (Clos* cl = try_lift_pure_host_fn(L, lua_gettop(L))) {
          lua_settop(L, base_top);
          return call_lifted_clos(cl, args, nargs, dst, nret);
        }
      }
    } else if (ft == TNIL) {
      pop(L, 1); // pop nil, leave H
      if (lua_getmetatable(L, -1)) {
        lua_rawgeti(L, REG, host_str_index_ref);
        int it = lua_rawget(L, -2);
        if (it == TFUN && !lua_iscfunction(L, -1)) {
          if (Clos* idx_cl = try_lift_pure_host_fn(L, lua_gettop(L))) {
            const void* hptr = lua_topointer(L, base_top + 1);
            auto hit = host_tab_to_vm.find(hptr);
            Val hobj = (hit != host_tab_to_vm.end()) ? make_ptr(TAG_TAB, hit->second) : from_host(L, base_top + 1);
            lua_settop(L, base_top);
            Val ia[2] = { hobj, make_ptr(TAG_STR, field) };
            Val fn_v = V_NIL;
            call_lifted_clos(idx_cl, ia, 2, &fn_v, 1);
            if (err) return 0;
            if (__builtin_expect(is_clos(fn_v), 1)) return call_lifted_clos(as_clos(fn_v), args, nargs, dst, nret);
            return call_val(fn_v, args, nargs, dst, nret, nullptr);
          }
        }
        lua_settop(L, base_top + 1);
        lua_pushvalue(L, base_top + 1);
        push_host_key(L, field);
        if (rf.safe_gettable(L) != 0) {
          Val ev = from_host(L, -1);
          lua_settop(L, base_top);
          raise_val(ev);
          return 0;
        }
      } else {
        lua_pushnil(L);
      }
    }
    if (!RFBridge::host_room(L)) { lua_settop(L, base_top); raise("C stack overflow"); return 0; }
    if (__builtin_expect((vcf & VC_COPY_OUT) != 0, 0)) {
      for (int i = 0; i < nargs; i++) push_to_host_copy(L, args[i]);
    } else {
      for (int i = 0; i < nargs; i++) push_to_host(L, args[i]);
    }
    int want = (nret >= 0) ? nret : -1;
    if (__builtin_expect(rf.pcall(L, nargs, want) != 0, 0)) {
      Val ev = from_host(L, -1);
      lua_settop(L, base_top);
      raise_val(ev);
      return 0;
    }
    if (nret == 0) { pop(L, 1); return 0; }
    bool copy_in = (vcf & VC_COPY_IN) != 0;
    if (nret < 0) {
      int got = lua_gettop(L) - (base_top + 1);
      for (int i = 0; i < got; i++) dst[i] = copy_in ? from_host_copy(L, base_top + 2 + i) : from_host(L, base_top + 2 + i);
      lua_settop(L, base_top);
      return got;
    }
    for (int i = 0; i < nret; i++) dst[i] = copy_in ? from_host_copy(L, base_top + 2 + i) : from_host(L, base_top + 2 + i);
    lua_settop(L, base_top);
    return nret;
  }
  int call_host_ref(int ref, Val* args, int nargs, Val* dst, int nret, uint8_t vcf = VC_NONE) {
    int base_top = lua_gettop(L);
    if (__builtin_expect(nargs > 8, 0)) {
      if (!lua_checkstack(L, nargs + 16)) { lua_settop(L, base_top); raise("stack overflow (too many arguments)"); return 0; }
    }
    lua_rawgeti(L, REG, ref);
    if (lua_type(L, -1) == TFUN && !lua_iscfunction(L, -1)) {
      if (Clos* cl = try_lift_pure_host_fn(L, lua_gettop(L))) {
        lua_settop(L, base_top);
        return call_lifted_clos(cl, args, nargs, dst, nret);
      }
    }
    if (__builtin_expect((vcf & VC_COPY_OUT) != 0, 0)) {
      for (int i = 0; i < nargs; i++) push_to_host_copy(L, args[i]);
    } else {
      for (int i = 0; i < nargs; i++) push_to_host(L, args[i]);
    }
    if (!RFBridge::host_room(L)) { lua_settop(L, base_top); raise("C stack overflow"); return 0; }
    int want = (nret >= 0) ? nret : -1;
    if (__builtin_expect(rf.pcall(L, nargs, want) != 0, 0)) {
      Val ev = from_host(L, -1);
      lua_settop(L, base_top);
      raise_val(ev);
      return 0;
    }
    if (nret == 0) return 0;
    bool copy_in = (vcf & VC_COPY_IN) != 0;
    if (nret < 0) {
      int got = lua_gettop(L) - base_top;
      for (int i = 0; i < got; i++) dst[i] = copy_in ? from_host_copy(L, base_top + 1 + i) : from_host(L, base_top + 1 + i);
      lua_settop(L, base_top);
      return got;
    }
    for (int i = 0; i < nret; i++) dst[i] = copy_in ? from_host_copy(L, base_top + 1 + i) : from_host(L, base_top + 1 + i);
    lua_settop(L, base_top);
    return nret;
  }

  // Resolve a Clos* __index / __newindex / arithmetic metamethod without C recursion (for yieldable coroutines).
  bool resolve_index_clos_mm(Val obj, Val key, Val& out_obj, Clos*& out_mm) {
    for (int loop = 0; loop < 2000; loop++) {
      if (is_tab(obj)) {
        Tab* t = as_tab(obj);
        if (tab_rawget(t, key) != V_NIL) return false;
        if (t->is_env && get_env_raw(key) != V_NIL) return false;
        if (!t->mt && !(t->is_env && rf.host_g && rf.host_g->metatable)) return false;
        Val idx = get_mm(obj, S_mm_index);
        if (idx == V_NIL) return false;
        if (is_clos(idx)) { out_obj = obj; out_mm = as_clos(idx); return true; }
        if (is_cfn(idx) || is_box(idx)) return false;
        obj = idx;
        continue;
      }
      if (is_str(obj) && string_mt) {
        Val idx = tab_get_str(string_mt, make_ptr(TAG_STR, S_mm_index));
        if (is_clos(idx)) { out_obj = obj; out_mm = as_clos(idx); return true; }
        if (is_tab(idx)) { obj = idx; continue; }
      }
      return false;
    }
    return false;
  }
  bool resolve_newindex_clos_mm(Val obj, Val key, Val& out_obj, Clos*& out_mm) {
    for (int loop = 0; loop < 2000; loop++) {
      if (is_tab(obj)) {
        Tab* t = as_tab(obj);
        if (tab_rawget(t, key) != V_NIL) return false;
        if (t->is_env && get_env_raw(key) != V_NIL) return false;
        if (!t->mt && !(t->is_env && rf.host_g && rf.host_g->metatable)) return false;
        Val ni = get_mm(obj, S_mm_newindex);
        if (ni == V_NIL) return false;
        if (is_clos(ni)) { out_obj = obj; out_mm = as_clos(ni); return true; }
        if (is_cfn(ni) || is_box(ni)) return false;
        obj = ni;
        continue;
      }
      return false;
    }
    return false;
  }
  Clos* find_arith_clos_mm(uint32_t op_raw, Val a, Val b, Val& oa, Val& ob) {
    bool flip = (op_raw & 0x100) != 0;
    uint32_t op = op_raw & 0xff;
    oa = flip ? b : a; ob = flip ? a : b;
    if (op == 50) {
      int64_t ia; if (val_to_int_nostr(a, ia)) return nullptr;
      Val mm = get_mm(a, S_mm_bnot);
      oa = a; ob = a;
      return is_clos(mm) ? as_clos(mm) : nullptr;
    }
    if (op == 49) {
      Val na; if (val_to_num(a, na)) return nullptr;
      Val mm = get_mm(a, S_mm_unm);
      oa = a; ob = a;
      return is_clos(mm) ? as_clos(mm) : nullptr;
    }
    if ((op >= 29 && op <= 33) || (op >= 41 && op <= 45)) {
      int64_t ia, ib;
      if (val_to_int_nostr(oa, ia) && val_to_int_nostr(ob, ib)) return nullptr;
      Str* mmn = (op==29||op==41) ? S_mm_band : (op==30||op==42) ? S_mm_bor : (op==31||op==43) ? S_mm_bxor : (op==32||op==44) ? S_mm_shl : S_mm_shr;
      Val mm = get_bin_mm(oa, ob, mmn);
      return is_clos(mm) ? as_clos(mm) : nullptr;
    }
    Val na, nb;
    if (val_to_num(a, na) && val_to_num(b, nb)) return nullptr;
    Str* mmn = (op==21||op==22||op==34) ? S_mm_add : (op==23||op==35) ? S_mm_sub : (op==24||op==36) ? S_mm_mul :
               (op==25||op==37) ? S_mm_mod : (op==26||op==38) ? S_mm_pow : (op==27||op==39) ? S_mm_div : S_mm_idiv;
    Val mm = get_bin_mm(oa, ob, mmn);
    return is_clos(mm) ? as_clos(mm) : nullptr;
  }
  inline bool check_tab_like(Val* args, int nargs, int idx, const char* fn, Val& out) {
    if (nargs <= idx) { raise_fmt("bad argument #%d to '%s' (table expected, got no value)", idx + 1, fn); return false; }
    Val v = args[idx];
    if (is_tab(v) || (is_box(v) && as_box(v)->kind == BOX_HOST)) { out = v; return true; }
    raise_fmt("bad argument #%d to '%s' (table expected, got %s)", idx + 1, fn, type_name(v));
    return false;
  }
  inline int64_t obj_len_i64(Val tv) {
    if (__builtin_expect(is_tab(tv) && !as_tab(tv)->mt, 1)) return (int64_t)tab_len(as_tab(tv));
    Val lv = val_len(tv);
    if (err) return 0;
    int64_t n = 0;
    if (!val_to_int(lv, n)) { raise("object length is not an integer"); return 0; }
    return n;
  }
  inline Val obj_geti(Val tv, int64_t i) {
    if (__builtin_expect(is_tab(tv) && !as_tab(tv)->mt, 1)) return tab_get_int(as_tab(tv), i);
    return get_prop(tv, make_int(i));
  }
  inline void obj_seti(Val tv, int64_t i, Val v) {
    if (__builtin_expect(is_tab(tv) && !as_tab(tv)->mt, 1)) { tab_set_int(as_tab(tv), i, v); return; }
    set_prop(tv, make_int(i), v);
  }

  // ---- Indexing & Newindexing ----
  Val get_env_miss(Str* k, IC* ic = nullptr) {
    Val fast_v;
    if (read_host_g_ic(ic, fast_v)) return fast_v;
    if (rf.host_g && k->len <= LUAI_MAXSHORTLEN && !stdlib_globals.count(k)) {
      cache_host_g_ic(k, ic);
      if (read_host_g_ic(ic, fast_v)) return fast_v;
    }
    int top0 = lua_gettop(L);
    if (rf.r_host_g != LUA_NOREF) {
      lua_rawgeti(L, REG, rf.r_host_g);
      push_host_key(L, k);
      lua_rawget(L, -2);
    } else {
      FL_NOGC(L, lua_getglobal(L, k->data));
    }
    if (lua_type(L, -1) == TNIL) { lua_settop(L, top0); return V_NIL; }
    Val v = from_host(L, -1);
    lua_settop(L, top0);
    if (is_tab(v)) {
      Tab* ht = as_tab(v);
      if (ht->host_ref != 0) {
        if (k == S_json) ht->host_ns = 1;
        else if (k == S_fs) ht->host_ns = 2;
        else if (k == S_imgui) ht->host_ns = 3;
      }
    }
    return v;
  }

  Val get_env_raw(Val key, IC* ic = nullptr) {
    if (is_str(key)) return get_env_miss(as_str(key), ic);
    if (rf.r_host_g == LUA_NOREF) return V_NIL;
    int top0 = lua_gettop(L);
    lua_rawgeti(L, REG, rf.r_host_g);
    push_to_host(L, key);
    lua_rawget(L, -2);
    Val v = (lua_type(L, -1) == TNIL) ? V_NIL : from_host(L, -1);
    lua_settop(L, top0);
    return v;
  }

  void set_env_val(Val key, Val val, IC* ic = nullptr) {
    if (key == V_NIL) { raise("table index is nil"); return; }
    if (is_flt(key) && as_flt(key) != as_flt(key)) { raise("table index is NaN"); return; }
    if (is_str(key)) {
      if (write_host_g_ic(ic, val)) return;
      if (stdlib_globals.count(as_str(key))) {
        tab_set_str(G, key, val);
      }
    }
    if (rf.r_host_g != LUA_NOREF) {
      int top0 = lua_gettop(L);
      lua_rawgeti(L, REG, rf.r_host_g);
      if (is_str(key)) push_host_key(L, as_str(key));
      else push_to_host(L, key);
      push_to_host(L, val);
      FL_NOGC(L, lua_rawset(L, -3));
      lua_settop(L, top0);
      if (is_str(key) && ic) cache_host_g_ic(as_str(key), ic);
    } else if (is_str(key)) {
      tab_set_str(G, key, val);
    } else {
      tab_rawset(G, key, val);
    }
  }

  Val get_prop(Val obj, Val key, IC* ic = nullptr) {
    for (int loop = 0; loop < 2000; loop++) {
      if (is_tab(obj)) {
        Tab* t = as_tab(obj);
        if (__builtin_expect(t->host_ref != 0, 0)) {
          Val v = host_tab_rawget(t, key, loop == 0 ? ic : nullptr);
          if (v != V_NIL) {
            if (is_box(v) && as_box(v)->kind == BOX_HOST) {
              if (__builtin_expect(is_str(key) && is_vc_field_name(as_str(key)), 0)) {
                uint8_t vcf = vc_flags_for_ns(resolve_host_ns(t), as_str(key));
                if (vcf) as_box(v)->extra = vcf;
              }
              if (cur_thread != main_thread) {
                int top0 = lua_gettop(L);
                lua_rawgeti(L, REG, as_box(v)->host_ref);
                if (lua_type(L, -1) == TFUN && !lua_iscfunction(L, -1)) {
                  if (Clos* cl = try_lift_pure_host_fn(L, lua_gettop(L))) {
                    lua_settop(L, top0);
                    return make_ptr(TAG_CLOS, cl);
                  }
                }
                lua_settop(L, top0);
              }
            }
            return v;
          }
          Val idx = get_mm(obj, S_mm_index);
          if (idx == V_NIL) return V_NIL;
          if (is_func_val(idx)) {
            Val args[2] = {obj, key}, res = V_NIL;
            call_val(idx, args, 2, &res, 1, nullptr);
            return res;
          }
          obj = idx;
          continue;
        }
        if (loop == 0 && ic) {
          if (ic->ret_k == 0) ic->ret_k = 0xFC;
          else if (ic->ret_k == 0xFD) ic->ret_k = 0xFE;
        }
        if (is_str(key)) {
          if (loop == 0 && ic && ic->slot < t->hcap && t->entries[ic->slot].key == key) {
            Val v = t->entries[ic->slot].val;
            if (v != V_NIL) return v;
          }
          uint32_t sl = 0;
          Val v = tab_get_str(t, key, &sl);
          if (v != V_NIL) { if (loop == 0 && ic) ic->slot = sl; return v; }
          if (t->is_env) {
            Val ev = get_env_miss(as_str(key), loop == 0 ? ic : nullptr);
            if (ev != V_NIL) return ev;
          }
        } else {
          Val v = tab_rawget(t, key);
          if (v != V_NIL) return v;
          if (t->is_env) {
            Val ev = get_env_raw(key, loop == 0 ? ic : nullptr);
            if (ev != V_NIL) return ev;
          }
        }
        Val idx = V_NIL;
        if (t->mt) {
          idx = tab_get_str(t->mt, make_ptr(TAG_STR, S_mm_index));
        } else if (t->is_env && rf.host_g && rf.host_g->metatable && rf.r_host_g != LUA_NOREF) {
          int top0 = lua_gettop(L);
          lua_rawgeti(L, REG, rf.r_host_g);
          if (lua_getmetatable(L, -1)) {
            push_host_key(L, S_mm_index);
            if (lua_rawget(L, -2) != TNIL) idx = from_host(L, -1);
          }
          lua_settop(L, top0);
        }
        if (idx != V_NIL) {
          if (is_func_val(idx)) {
            Val args[2] = {obj, key}, res = V_NIL;
            call_val(idx, args, 2, &res, 1, nullptr);
            return res;
          }
          obj = idx;
          continue;
        }
        return V_NIL;
      }
      if (is_obj(obj)) {
        ObjBox* ob = as_objbox(obj);
        if (is_str(key)) {
          Str* s = as_str(key);
          if (s == S_call) return make_cfn(NF_OBJ_CALL);
          if (s == S_get_field) return make_cfn(NF_OBJ_FIELD);
          if (s == S_get_address) return make_cfn(NF_OBJ_ADDR);
          if (s == S_get_type_definition) return make_cfn(NF_OBJ_TD);
          uint64_t wk = ((uint64_t)(uint8_t)ob->mt_idx << 56) ^ (uintptr_t)s;
          auto wit = widx_cache.find(wk);
          if (wit != widx_cache.end()) {
            if (wit->second.is_fn) return wit->second.fn;
            // Known NOT a wrapper function on this metatable: try fast field read, then method lookup
            REFrameworkTypeDefinitionHandle td = RFBridge::safe_get_td(ob->o);
            if (!td) return host_gettable_val(obj, key); // freed object -> exact host error
            RFFieldEntry* fe = lookup_field(td, s);
            if (fe && fe->fast_ok) {
              alignas(16) uint8_t fbuf[16];
              if (RFBridge::safe_read_field(fe->h, ob->o, fe->kind, fbuf)) {
                rf.n_fast_fields++;
                return rf_val_from_bytes(fe->kind, fbuf, false);
              }
              return host_gettable_val(obj, key);
            }
            if (!fe) {
              RFMethodEntry* me = lookup_method(td, s);
              if (me && me->h) {
                if (Box* mb = sud_get(me->h)) return make_ptr(TAG_BOX, mb);
              } else {
                return V_NIL;
              }
            }
            return host_gettable_val(obj, key);
          }
          // First time seeing (mt_idx, s): probe via host_gettable_val to learn if it is a sol2 wrapper function!
          // (Also handles dead.release vs dead._Int vs dead.nope cleanly without faulting on dead!)
          REFrameworkTypeDefinitionHandle td = RFBridge::safe_get_td(ob->o);
          Val hv = host_gettable_val(obj, key);
          if (err) return V_NIL;
          if (is_box(hv) && as_box(hv)->kind == BOX_HOST) {
            int top0 = lua_gettop(L);
            lua_rawgeti(L, REG, as_box(hv)->host_ref);
            bool is_fn = (lua_type(L, -1) == TFUN);
            lua_settop(L, top0);
            if (is_fn) {
              if (s->gen != 3 && s->age != 255) { s->age = 255; pinned_strs.push_back(s); }
              widx_cache[wk] = {true, hv};
              return hv;
            }
          }
          if (td) {
            if (s->gen != 3 && s->age != 255) { s->age = 255; pinned_strs.push_back(s); }
            widx_cache[wk] = {false, V_NIL};
          }
          return hv;
        }
        return host_gettable_val(obj, key);
      }
      if (is_box(obj)) {
        Box* b = as_box(obj);
        switch (b->kind) {
          case BOX_VEC3:
            if (is_str(key)) {
              Str* s = as_str(key);
              const float* fv = box_floats(b);
              if (s == S_x) { if (loop == 0 && ic) { if (ic->ret_k == 0) ic->ret_k = 0xFD; else if (ic->ret_k != 0xFD) ic->ret_k = 0xFE; } return make_flt(fv[0]); }
              if (s == S_y) { if (loop == 0 && ic) { if (ic->ret_k == 0) ic->ret_k = 0xFD; else if (ic->ret_k != 0xFD) ic->ret_k = 0xFE; } return make_flt(fv[1]); }
              if (s == S_z) { if (loop == 0 && ic) { if (ic->ret_k == 0) ic->ret_k = 0xFD; else if (ic->ret_k != 0xFD) ic->ret_k = 0xFE; } return make_flt(fv[2]); }
              if (s == S_length && rf.v3_len_mode != 0) return make_cfn(NF_VEC_LENGTH);
            }
            return host_gettable_val(obj, key);
          case BOX_VEC4:
            if (is_str(key)) {
              Str* s = as_str(key);
              const float* fv = box_floats(b);
              if (s == S_x) { if (loop == 0 && ic) { if (ic->ret_k == 0) ic->ret_k = 0xFD; else if (ic->ret_k != 0xFD) ic->ret_k = 0xFE; } return make_flt(fv[0]); }
              if (s == S_y) { if (loop == 0 && ic) { if (ic->ret_k == 0) ic->ret_k = 0xFD; else if (ic->ret_k != 0xFD) ic->ret_k = 0xFE; } return make_flt(fv[1]); }
              if (s == S_z) { if (loop == 0 && ic) { if (ic->ret_k == 0) ic->ret_k = 0xFD; else if (ic->ret_k != 0xFD) ic->ret_k = 0xFE; } return make_flt(fv[2]); }
              if (s == S_w) { if (loop == 0 && ic) { if (ic->ret_k == 0) ic->ret_k = 0xFD; else if (ic->ret_k != 0xFD) ic->ret_k = 0xFE; } return make_flt(fv[3]); }
              if (s == S_length && rf.v4_len_mode != 0) return make_cfn(NF_VEC_LENGTH);
            }
            return host_gettable_val(obj, key);
          case BOX_QUAT:
            if (is_str(key)) {
              Str* s = as_str(key);
              const float* fv = box_floats(b);
              if (s == S_w) { if (loop == 0 && ic) { if (ic->ret_k == 0) ic->ret_k = 0xFD; else if (ic->ret_k != 0xFD) ic->ret_k = 0xFE; } return make_flt(fv[rf.q_off[0]]); }
              if (s == S_x) { if (loop == 0 && ic) { if (ic->ret_k == 0) ic->ret_k = 0xFD; else if (ic->ret_k != 0xFD) ic->ret_k = 0xFE; } return make_flt(fv[rf.q_off[1]]); }
              if (s == S_y) { if (loop == 0 && ic) { if (ic->ret_k == 0) ic->ret_k = 0xFD; else if (ic->ret_k != 0xFD) ic->ret_k = 0xFE; } return make_flt(fv[rf.q_off[2]]); }
              if (s == S_z) { if (loop == 0 && ic) { if (ic->ret_k == 0) ic->ret_k = 0xFD; else if (ic->ret_k != 0xFD) ic->ret_k = 0xFE; } return make_flt(fv[rf.q_off[3]]); }
            }
            return host_gettable_val(obj, key);
          case BOX_TYPE:
            if (is_str(key)) {
              Str* s = as_str(key);
              if (s == S_get_full_name) return make_cfn(NF_TD_FULL);
              if (s == S_get_method) return make_cfn(NF_TD_METHOD);
              if (s == S_get_field) return make_cfn(NF_TD_FIELD);
            }
            return host_gettable_val(obj, key);
          case BOX_METHOD:
            if (is_str(key)) {
              Str* s = as_str(key);
              if (s == S_call) return make_cfn(NF_MD_CALL);
              if (s == S_get_name) return make_cfn(NF_MD_NAME);
              if (s == S_is_static) return make_cfn(NF_MD_STATIC);
              if (s == S_get_num_params) return make_cfn(NF_MD_NP);
            }
            return host_gettable_val(obj, key);
          case BOX_FIELD:
            if (is_str(key)) {
              Str* s = as_str(key);
              if (s == S_get_name) return make_cfn(NF_FD_NAME);
              if (s == S_get_data) return make_cfn(NF_FD_DATA);
            }
            return host_gettable_val(obj, key);
          case BOX_HOST:
            return host_gettable_val(obj, key);
          default: break;
        }
      }
      if (is_str(obj) && string_mt) {
        Val idx = tab_get_str(string_mt, make_ptr(TAG_STR, S_mm_index));
        if (idx != V_NIL) {
          if (is_clos(idx) || is_cfn(idx)) {
            Val args[2] = {obj, key}, res = V_NIL;
            call_val(idx, args, 2, &res, 1, nullptr);
            return res;
          }
          obj = idx;
          continue;
        }
      }
      int reg = -1, upv = -1;
      if (loop == 0) {
        Proto* ep = nullptr; int epc = -1;
        if (get_err_frame(1, ep, epc) && ep && epc >= 0 && (uint32_t)epc < ep->ncode) {
          uint32_t ei = ep->code[epc]; uint32_t eop = ei & 0x7f;
          if (eop == 12 || eop == 13 || eop == 14 || eop == 20) reg = (int)((ei >> 16) & 0xff);
          else if (eop == 11) upv = (int)((ei >> 16) & 0xff);
        }
      }
      raise_type_err("index", obj, reg, upv);
      return V_NIL;
    }
    raise("'__index' chain too long; possible loop");
    return V_NIL;
  }

  void set_prop(Val obj, Val key, Val val, IC* ic = nullptr) {
    for (int loop = 0; loop < 2000; loop++) {
      if (is_tab(obj)) {
        Tab* t = as_tab(obj);
        if (__builtin_expect(t->is_env, 0)) {
          if (!t->mt && (!rf.host_g || !rf.host_g->metatable)) {
            set_env_val(key, val, loop == 0 ? ic : nullptr);
            return;
          }
          Val cur = tab_rawget(t, key);
          if (cur == V_NIL) cur = get_env_raw(key, loop == 0 ? ic : nullptr);
          if (cur != V_NIL) {
            set_env_val(key, val, loop == 0 ? ic : nullptr);
            return;
          }
          Val ni = V_NIL;
          if (t->mt) ni = tab_get_str(t->mt, make_ptr(TAG_STR, S_mm_newindex));
          else if (rf.r_host_g != LUA_NOREF) {
            int top0 = lua_gettop(L);
            lua_rawgeti(L, REG, rf.r_host_g);
            if (lua_getmetatable(L, -1)) {
              push_host_key(L, S_mm_newindex);
              if (lua_rawget(L, -2) != TNIL) ni = from_host(L, -1);
            }
            lua_settop(L, top0);
          }
          if (ni == V_NIL) { set_env_val(key, val, loop == 0 ? ic : nullptr); return; }
          if (is_func_val(ni)) {
            Val args[3] = {obj, key, val};
            call_val(ni, args, 3, nullptr, 0, nullptr);
            return;
          }
          obj = ni;
          continue;
        }
        if (__builtin_expect(t->host_ref != 0, 0)) {
          if (key == V_NIL) { raise("table index is nil"); return; }
          if (is_flt(key) && as_flt(key) != as_flt(key)) { raise("table index is NaN"); return; }
          if (host_tab_rawget(t, key, loop == 0 ? ic : nullptr) != V_NIL) { host_tab_rawset(t, key, val, loop == 0 ? ic : nullptr); return; }
          Val ni = get_mm(obj, S_mm_newindex);
          if (ni == V_NIL) { host_tab_rawset(t, key, val, loop == 0 ? ic : nullptr); return; }
          if (is_func_val(ni)) {
            Val args[3] = {obj, key, val};
            call_val(ni, args, 3, nullptr, 0, nullptr);
            return;
          }
          obj = ni;
          continue;
        }
        if (loop == 0 && ic) {
          if (ic->ret_k == 0) ic->ret_k = 0xFC;
          else if (ic->ret_k == 0xFD) ic->ret_k = 0xFE;
        }
        if (is_str(key)) {
          if (!t->mt) {
            if (loop == 0 && ic && ic->slot < t->hcap && t->entries[ic->slot].key == key) {
              if (t->entries[ic->slot].val != val) { t->entries[ic->slot].val = val; tab_bump_ver_str(t, key); }
              wb_val(t, val);
              return;
            }
            uint32_t sl = 0;
            tab_set_str(t, key, val, &sl);
            if (loop == 0 && ic) ic->slot = sl;
            return;
          }
          Val cur = tab_get_str(t, key);
          if (cur != V_NIL) { tab_set_str(t, key, val); return; }
        } else {
          if (!t->mt || tab_rawget(t, key) != V_NIL) { tab_rawset(t, key, val); return; }
        }
        Val ni = tab_get_str(t->mt, make_ptr(TAG_STR, S_mm_newindex));
        if (ni == V_NIL) { tab_rawset(t, key, val); return; }
        if (is_func_val(ni)) {
          Val args[3] = {obj, key, val};
          call_val(ni, args, 3, nullptr, 0, nullptr);
          return;
        }
        obj = ni;
        continue;
      }
      if (is_box(obj)) {
        Box* b = as_box(obj);
        if (b->kind == BOX_VEC3 && rf.v3_writable && is_str(key) && is_num(val)) {
          Str* s = as_str(key); float* fv = box_floats(b);
          if (s == S_x) { fv[0] = (float)to_num(val); return; }
          if (s == S_y) { fv[1] = (float)to_num(val); return; }
          if (s == S_z) { fv[2] = (float)to_num(val); return; }
        } else if (b->kind == BOX_VEC4 && rf.v4_writable && is_str(key) && is_num(val)) {
          Str* s = as_str(key); float* fv = box_floats(b);
          if (s == S_x) { fv[0] = (float)to_num(val); return; }
          if (s == S_y) { fv[1] = (float)to_num(val); return; }
          if (s == S_z) { fv[2] = (float)to_num(val); return; }
          if (s == S_w) { fv[3] = (float)to_num(val); return; }
        } else if (b->kind == BOX_QUAT && rf.q_writable && is_str(key) && is_num(val)) {
          Str* s = as_str(key); float* fv = box_floats(b);
          if (s == S_w) { fv[rf.q_off[0]] = (float)to_num(val); return; }
          if (s == S_x) { fv[rf.q_off[1]] = (float)to_num(val); return; }
          if (s == S_y) { fv[rf.q_off[2]] = (float)to_num(val); return; }
          if (s == S_z) { fv[rf.q_off[3]] = (float)to_num(val); return; }
        }
        if (b->kind == BOX_HOST || b->kind == BOX_VEC3 || b->kind == BOX_VEC4 || b->kind == BOX_QUAT) {
          host_settable_val(obj, key, val);
          return;
        }
      }
      if (is_obj(obj)) {
        host_settable_val(obj, key, val);
        return;
      }
      Val ni = get_mm(obj, S_mm_newindex);
      if (ni != V_NIL) {
        if (is_clos(ni) || is_cfn(ni)) {
          Val args[3] = {obj, key, val};
          call_val(ni, args, 3, nullptr, 0, nullptr);
          return;
        }
        obj = ni;
        continue;
      }
      int reg = -1, upv = -1;
      if (loop == 0) {
        Proto* ep = nullptr; int epc = -1;
        if (get_err_frame(1, ep, epc) && ep && epc >= 0 && (uint32_t)epc < ep->ncode) {
          uint32_t ei = ep->code[epc]; uint32_t eop = ei & 0x7f;
          if (eop == 16 || eop == 17 || eop == 18) reg = (int)((ei >> 7) & 0xff);
          else if (eop == 15) upv = (int)((ei >> 7) & 0xff);
        }
      }
      raise_type_err("index", obj, reg, upv);
      return;
    }
    raise("'__newindex' chain too long; possible loop");
  }

  // ---- Build engine Arg[] from FastLua Val[] ----

  inline bool is_func_val(Val v) const {
    if (is_clos(v) || is_cfn(v)) return true;
    if (is_box(v)) {
      uint8_t k = as_box(v)->kind;
      if (k == BOX_BOUND || k == BOX_COWRAP || k == BOX_GMATCH) return true;
      if (k == BOX_HOST) {
        lua_rawgeti(L, REG, as_box(v)->host_ref);
        int lt = lua_type(L, -1); pop(L, 1);
        return lt == TFUN;
      }
    }
    return false;
  }
  inline bool check_num(Val* args, int nargs, int idx, const char* fn, double& out) {
    if (idx >= nargs) { raise_fmt("bad argument #%d to '%s' (number expected, got no value)", idx + 1, fn); return false; }
    Val nv;
    if (!val_to_num(args[idx], nv)) { raise_fmt("bad argument #%d to '%s' (number expected, got %s)", idx + 1, fn, type_name(args[idx])); return false; }
    out = to_num(nv);
    return true;
  }
  inline bool check_int(Val* args, int nargs, int idx, const char* fn, int64_t& out) {
    if (idx >= nargs) { raise_fmt("bad argument #%d to '%s' (number expected, got no value)", idx + 1, fn); return false; }
    if (val_to_int(args[idx], out)) return true;
    Val tmp;
    if (is_num(args[idx]) || (is_str(args[idx]) && val_to_num(args[idx], tmp)))
      raise_fmt("bad argument #%d to '%s' (number has no integer representation)", idx + 1, fn);
    else
      raise_fmt("bad argument #%d to '%s' (number expected, got %s)", idx + 1, fn, type_name(args[idx]));
    return false;
  }
  inline bool check_str(Val* args, int nargs, int idx, const char* fn, Str*& out) {
    if (idx >= nargs) { raise_fmt("bad argument #%d to '%s' (string expected, got no value)", idx + 1, fn); return false; }
    Val v = args[idx];
    if (is_str(v)) { out = as_str(v); return true; }
    if (is_num(v)) { out = val_tostring(v); return true; }
    raise_fmt("bad argument #%d to '%s' (string expected, got %s)", idx + 1, fn, type_name(v));
    return false;
  }
  inline bool check_tab(Val* args, int nargs, int idx, const char* fn, Tab*& out) {
    if (idx >= nargs) { raise_fmt("bad argument #%d to '%s' (table expected, got no value)", idx + 1, fn); return false; }
    if (!is_tab(args[idx])) { raise_fmt("bad argument #%d to '%s' (table expected, got %s)", idx + 1, fn, type_name(args[idx])); return false; }
    out = as_tab(args[idx]);
    return true;
  }
  inline void init_chunk_upvs(Clos* cl, Proto* pr, Val env_val) {
    if (pr->nup > 0) {
      Upval* env_u = alloc_upv(nullptr);
      env_u->closed = env_val;
      env_u->loc = &env_u->closed;
      cl->upvs[0] = env_u;
      for (uint32_t u = 1; u < pr->nup; u++) {
        Upval* nu = alloc_upv(nullptr);
        nu->closed = V_NIL;
        nu->loc = &nu->closed;
        cl->upvs[u] = nu;
      }
    }
  }
  bool try_read_lua54_file(const char* path, std::vector<uint8_t>& out) {
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    uint8_t hdr[5];
    size_t nr = fread(hdr, 1, 5, f);
    if (nr < 5 || hdr[0] != 0x1b || hdr[1] != 'L' || hdr[2] != 'u' || hdr[3] != 'a' || hdr[4] != 0x54) {
      fclose(f);
      return false;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    if (sz < 5) { fclose(f); return false; }
    fseek(f, 0, SEEK_SET);
    out.resize((size_t)sz);
    size_t got = fread(out.data(), 1, (size_t)sz, f);
    fclose(f);
    out.resize(got);
    return true;
  }

  // ---- Native function dispatch ----
  int call_native(NativeId id, Val* args, int nargs, Val* dst, int nret, IC* ic) {
    auto ret1 = [&](Val v) -> int {
      if (nret == 0) return 0;
      dst[0] = v;
      for (int i = 1; i < nret; i++) dst[i] = V_NIL;
      return nret < 0 ? 1 : nret;
    };
    auto ret0 = [&]() -> int {
      for (int i = 0; i < nret; i++) dst[i] = V_NIL;
      return nret < 0 ? 0 : nret;
    };
    auto ret2 = [&](Val v0, Val v1) -> int {
      if (nret == 0) return 0;
      if (nret < 0) { dst[0] = v0; dst[1] = v1; return 2; }
      if (nret >= 1) dst[0] = v0;
      if (nret >= 2) dst[1] = v1;
      for (int i = 2; i < nret; i++) dst[i] = V_NIL;
      return nret;
    };

    switch (id) {
      case NF_OBJ_CALL: {
        if (nargs >= 2 && is_obj(args[0]) && is_str(args[1])) {
          void* o = as_obj(args[0]); Str* nm = as_str(args[1]);
          REFrameworkTypeDefinitionHandle td = RFBridge::safe_get_td(o);
          if (td) {
            RFMethodEntry* m;
            if (ic && ic->t == td && ic->name == nm) m = (RFMethodEntry*)ic->ptr;
            else {
              m = lookup_method(td, nm);
              if (ic) { ic->t = td; ic->name = nm; ic->ptr = m; }
            }
            if (!m) return ret1(V_NIL);
            Val rv = V_NIL;
            if (rf_try_invoke_method(m, o, args + 2, nargs - 2, rv)) {
              if (err) return 0;
              return ret1(rv);
            }
            return host_invoke_method_fallback(args[0], "call", args, nargs, dst, nret,
              (m->fast_ok && m->ret_kind == RFBridge::RFK_VOID && !m->void_learned && (nargs - 2) == (int)m->nparams) ? m : nullptr);
          }
          return host_invoke_method_fallback(args[0], "call", args, nargs, dst, nret);
        }
        if (nargs >= 1 && is_obj(args[0])) return host_invoke_method_fallback(args[0], "call", args, nargs, dst, nret);
        raise_val(make_str("bad self")); return 0;
      }
      case NF_OBJ_FIELD: {
        if (nargs >= 2 && is_obj(args[0]) && is_str(args[1])) {
          void* o = as_obj(args[0]); Str* nm = as_str(args[1]);
          REFrameworkTypeDefinitionHandle td = RFBridge::safe_get_td(o);
          if (td) {
            RFFieldEntry* f;
            if (ic && ic->t == td && ic->name == nm) f = (RFFieldEntry*)ic->ptr;
            else {
              f = lookup_field(td, nm);
              if (ic) { ic->t = td; ic->name = nm; ic->ptr = f; }
            }
            if (!f) return ret1(V_NIL);
            if (f->fast_ok) {
              alignas(16) uint8_t fbuf[16];
              if (RFBridge::safe_read_field(f->h, o, f->kind, fbuf)) {
                rf.n_fast_fields++;
                return ret1(rf_val_from_bytes(f->kind, fbuf, false));
              }
            }
          }
          return host_invoke_method_fallback(args[0], "get_field", args, nargs, dst, nret);
        }
        if (nargs >= 1 && is_obj(args[0])) return host_invoke_method_fallback(args[0], "get_field", args, nargs, dst, nret);
        raise_val(make_str("bad self")); return 0;
      }
      case NF_OBJ_ADDR: {
        if (nargs < 1 || !is_obj(args[0])) { raise_val(make_str("nil object")); return 0; }
        return ret1(make_int((int64_t)(uintptr_t)as_obj(args[0])));
      }
      case NF_OBJ_TD: {
        if (nargs < 1 || !is_obj(args[0])) { raise_val(make_str("nil object")); return 0; }
        REFrameworkTypeDefinitionHandle td = RFBridge::safe_get_td(as_obj(args[0]));
        if (td) {
          if (Box* b = sud_get(td)) return ret1(make_ptr(TAG_BOX, b));
        }
        return host_invoke_method_fallback(args[0], "get_type_definition", args, nargs, dst, nret);
      }
      case NF_V3_NEW: {
        if (nargs == 3 && is_num(args[0]) && is_num(args[1]) && is_num(args[2]) && rf.t_v3) {
          float v[3] = { (float)to_num(args[0]), (float)to_num(args[1]), (float)to_num(args[2]) };
          return ret1(make_vec3(v));
        }
        if (rf.r_v3_new != LUA_NOREF) return call_host_ref(rf.r_v3_new, args, nargs, dst, nret);
        raise("Vector3f.new unavailable"); return 0;
      }
      case NF_V4_NEW: {
        if (nargs == 4 && is_num(args[0]) && is_num(args[1]) && is_num(args[2]) && is_num(args[3]) && rf.t_v4) {
          float v[4] = { (float)to_num(args[0]), (float)to_num(args[1]), (float)to_num(args[2]), (float)to_num(args[3]) };
          return ret1(make_vec4(v));
        }
        if (rf.r_v4_new != LUA_NOREF) return call_host_ref(rf.r_v4_new, args, nargs, dst, nret);
        raise("Vector4f.new unavailable"); return 0;
      }
      case NF_Q_NEW: {
        if (nargs == 4 && is_num(args[0]) && is_num(args[1]) && is_num(args[2]) && is_num(args[3]) && rf.t_q) {
          float q[4];
          q[rf.q_off[0]] = (float)to_num(args[0]);
          q[rf.q_off[1]] = (float)to_num(args[1]);
          q[rf.q_off[2]] = (float)to_num(args[2]);
          q[rf.q_off[3]] = (float)to_num(args[3]);
          return ret1(make_quat(q));
        }
        if (rf.r_q_new != LUA_NOREF) return call_host_ref(rf.r_q_new, args, nargs, dst, nret);
        raise("Quaternion.new unavailable"); return 0;
      }
      case NF_VEC_LENGTH: {
        if (nargs >= 1 && is_box(args[0])) {
          Box* b = as_box(args[0]);
          const float* fv = box_floats(b);
          if (b->kind == BOX_VEC3) {
            if (rf.v3_len_mode == 1) {
              float x = fv[0], y = fv[1], z = fv[2];
              return ret1(make_flt((double)sqrtf(x * x + y * y + z * z)));
            }
            double x = fv[0], y = fv[1], z = fv[2];
            return ret1(make_flt(sqrt(x * x + y * y + z * z)));
          }
          if (b->kind == BOX_VEC4) {
            if (rf.v4_len_mode == 1) {
              float x = fv[0], y = fv[1], z = fv[2], w = fv[3];
              return ret1(make_flt((double)sqrtf(x * x + y * y + z * z + w * w)));
            }
            double x = fv[0], y = fv[1], z = fv[2], w = fv[3];
            return ret1(make_flt(sqrt(x * x + y * y + z * z + w * w)));
          }
        }
        raise("bad argument #1 to 'length' (vector expected)"); return 0;
      }
      case NF_PCALL: {
        if (nargs < 1) return ret2(V_FALSE, make_str("bad argument to pcall"));
        Val fn = args[0];
        bool prev_err = err; Val prev_ev = err_val;
        err = false; err_val = V_NIL;
        // Write results starting at dst+1 (so dst[0] = true)
        Val tmp[16];
        Val* out = (nret == 0) ? tmp : (dst + 1);
        int want = (nret < 0) ? -1 : (nret > 0 ? nret - 1 : 0);
        // Copy args if dst overlaps args
        Val abuf[16];
        Val* call_args = args + 1;
        if (nargs - 1 > 0 && nargs - 1 <= 16 && dst <= args + nargs && dst + (nret < 0 ? 16 : nret) >= args) {
          memcpy(abuf, args + 1, (nargs - 1) * sizeof(Val));
          call_args = abuf;
        }
        CFrameGuard _cfg(this);
        int got = call_val(fn, call_args, nargs - 1, out, want, nullptr);
        if (err) {
          Val ev = err_val; err = prev_err; err_val = prev_ev;
          return ret2(V_FALSE, ev);
        }
        err = prev_err; err_val = prev_ev;
        if (nret == 0) return 0;
        dst[0] = V_TRUE;
        if (nret < 0) return 1 + got;
        return nret;
      }
      case NF_XPCALL: {
        if (nargs < 2 || !is_func_val(args[1])) {
          raise_fmt("bad argument #2 to 'xpcall' (function expected, got %s)", nargs < 2 ? "no value" : type_name(args[1]));
          return 0;
        }
        Val fn = args[0], msgh = args[1];
        bool prev_err = err; Val prev_ev = err_val;
        err = false; err_val = V_NIL;
        Val tmp[16];
        Val* out = (nret == 0) ? tmp : (dst + 1);
        int want = (nret < 0) ? -1 : (nret > 0 ? nret - 1 : 0);
        CFrameGuard _cfg(this);
        int got = call_val(fn, args + 2, nargs - 2, out, want, nullptr);
        if (err) {
          Val ev = err_val; err = false; err_val = V_NIL;
          Val mv = ev;
          call_val(msgh, &ev, 1, &mv, 1, nullptr);
          if (err) { mv = make_str("error in error handling"); err = false; err_val = V_NIL; }
          err = prev_err; err_val = prev_ev;
          return ret2(V_FALSE, mv);
        }
        err = prev_err; err_val = prev_ev;
        if (nret == 0) return 0;
        dst[0] = V_TRUE;
        return nret < 0 ? 1 + got : nret;
      }
      case NF_ERROR: {
        Val msg = nargs > 0 ? args[0] : V_NIL;
        int64_t level = 1;
        if (nargs >= 2 && args[1] != V_NIL) {
          if (!val_to_int(args[1], level)) {
            raise_fmt("bad argument #2 to 'error' (number expected, got %s)", type_name(args[1]));
            return 0;
          }
        }
        if (level > 0 && is_str(msg)) {
          char wbuf[128];
          int wn = format_where((int)level, wbuf, sizeof(wbuf));
          if (wn > 0) {
            Str* ms = as_str(msg);
            std::string full;
            full.reserve((size_t)wn + ms->len);
            full.append(wbuf, (size_t)wn);
            full.append(ms->data, ms->len);
            raise_val(make_str(full.data(), full.size()));
            return 0;
          }
        }
        raise_val(msg);
        return 0;
      }
      case NF_ASSERT: {
        if (nargs == 0 || is_falsy(args[0])) {
          if (nargs <= 1) { raise("assertion failed!"); return 0; }
          Val msg = args[1];
          if (is_str(msg)) {
            char wbuf[128];
            int wn = format_where(1, wbuf, sizeof(wbuf));
            if (wn > 0) {
              Str* ms = as_str(msg);
              std::string full;
              full.reserve((size_t)wn + ms->len);
              full.append(wbuf, (size_t)wn);
              full.append(ms->data, ms->len);
              raise_val(make_str(full.data(), full.size()));
              return 0;
            }
          }
          raise_val(msg);
          return 0;
        }
        if (nret < 0) { for (int i = 0; i < nargs; i++) dst[i] = args[i]; return nargs; }
        for (int i = 0; i < nret; i++) dst[i] = i < nargs ? args[i] : V_NIL;
        return nret;
      }
      case NF_TYPE: {
        if (nargs < 1) { raise("bad argument #1 to 'type' (value expected)"); return 0; }
        Val v = args[0];
        Str* r;
        if (v == V_NIL) r = S_nil;
        else if (is_bool(v)) r = S_boolean;
        else if (is_num(v)) r = S_number;
        else if (is_str(v)) r = S_string;
        else if (is_tab(v)) r = S_table;
        else if (is_clos(v) || is_cfn(v)) r = S_function;
        else if (is_box(v) && as_box(v)->kind == BOX_HOST) {
          lua_rawgeti(L, REG, as_box(v)->host_ref);
          int lt = lua_type(L, -1); pop(L, 1);
          r = lt == TFUN ? S_function : (lt == TTAB ? S_table : S_userdata);
        } else if (is_box(v) && (as_box(v)->kind == BOX_BOUND || as_box(v)->kind == BOX_COWRAP || as_box(v)->kind == BOX_GMATCH)) r = S_function;
        else if (is_box(v) && as_box(v)->kind == GC_THREAD) r = S_thread;
        else r = S_userdata;
        return ret1(make_ptr(TAG_STR, r));
      }
      case NF_TOSTRING: {
        if (nargs < 1) { raise("bad argument #1 to 'tostring' (value expected)"); return 0; }
        Val v = args[0];
        if (is_int48(v)) return ret1(make_ptr(TAG_STR, int_to_str(as_int48(v))));
        return ret1(make_ptr(TAG_STR, val_tostring(v)));
      }
      case NF_TONUMBER: {
        if (nargs < 1) { raise("bad argument #1 to 'tonumber' (value expected)"); return 0; }
        Val v = args[0];
        if (nargs == 1 || args[1] == V_NIL) {
          if (is_num(v)) return ret1(v);
          if (is_str(v)) {
            Val out;
            if (str_to_num(as_str(v)->data, as_str(v)->len, out)) return ret1(out);
          }
          return ret1(V_NIL);
        }
        int64_t base_i;
        if (!val_to_int(args[1], base_i) || base_i < 2 || base_i > 36) { raise("bad argument #2 to 'tonumber' (base out of range)"); return 0; }
        if (!is_str(v)) { raise_fmt("bad argument #1 to 'tonumber' (string expected, got %s)", type_name(v)); return 0; }
        Str* s = as_str(v);
        const char* p = s->data; const char* q = s->data + s->len;
        while (p < q && is_lua_ws((unsigned char)*p)) p++;
        while (q > p && is_lua_ws((unsigned char)q[-1])) q--;
        if (p >= q) return ret1(V_NIL);
        bool neg = false;
        if (*p == '-') { neg = true; p++; } else if (*p == '+') p++;
        if (p >= q) return ret1(V_NIL);
        uint64_t u = 0;
        for (const char* t = p; t < q; t++) {
          unsigned char c = (unsigned char)*t; int dig = -1;
          if (c >= '0' && c <= '9') dig = c - '0';
          else if (c >= 'a' && c <= 'z') dig = 10 + (c - 'a');
          else if (c >= 'A' && c <= 'Z') dig = 10 + (c - 'A');
          if (dig < 0 || dig >= (int)base_i) return ret1(V_NIL);
          u = u * (uint64_t)base_i + (uint64_t)dig;
        }
        return ret1(make_int(neg ? (int64_t)(0ULL - u) : (int64_t)u));
      }
      case NF_PAIRS: {
        if (nargs < 1) { raise("bad argument to pairs"); return 0; }
        if (is_tab(args[0]) && as_tab(args[0])->mt) {
          Val mm = get_mm(args[0], S_mm_pairs);
          if (mm != V_NIL) return call_val(mm, args, 1, dst, nret, nullptr);
        }
        if (is_box(args[0]) && as_box(args[0])->kind == BOX_HOST) {
          int top0 = lua_gettop(L);
          lua_rawgeti(L, REG, as_box(args[0])->host_ref);
          if (lua_getmetatable(L, -1)) {
            int _pt = TNIL; FL_NOGC(L, _pt = lua_getfield(L, -1, "__pairs")); if (_pt != TNIL) {
              Val mm = from_host(L, -1);
              lua_settop(L, top0);
              return call_val(mm, args, 1, dst, nret, nullptr);
            }
          }
          lua_settop(L, top0);
        }
        Val r[4] = { make_cfn(NF_NEXT), args[0], V_NIL, V_NIL };
        int c = nret < 0 ? 4 : nret;
        for (int i = 0; i < c; i++) dst[i] = i < 4 ? r[i] : V_NIL;
        return c;
      }
      case NF_IPAIRS: {
        if (nargs < 1) { raise("bad argument to ipairs"); return 0; }
        Val r[4] = { make_cfn(NF_IPAIRS_ITER), args[0], make_int(0), V_NIL };
        int c = nret < 0 ? 4 : nret;
        for (int i = 0; i < c; i++) dst[i] = i < 4 ? r[i] : V_NIL;
        return c;
      }
      case NF_IPAIRS_ITER: {
        int64_t i;
        if (!check_int(args, nargs, 1, "ipairs", i)) return 0;
        i++;
        Val v = (is_tab(args[0]) && !as_tab(args[0])->mt) ? tab_get_int(as_tab(args[0]), i) : get_prop(args[0], make_int(i));
        if (err) return 0;
        if (v == V_NIL) return ret1(V_NIL);
        return ret2(make_int(i), v);
      }
      case NF_NEXT: {
        if (nargs < 1 || !is_tab(args[0])) { raise("bad argument to next"); return 0; }
        Tab* t = as_tab(args[0]);
        if (__builtin_expect(t->is_env && rf.r_host_g != LUA_NOREF, 0)) {
          int top0 = lua_gettop(L);
          lua_rawgeti(L, REG, rf.r_host_g);
          push_to_host(L, nargs > 1 ? args[1] : V_NIL);
          if (lua_next(L, -2) == 0) { lua_settop(L, top0); return ret1(V_NIL); }
          Val rk = from_host(L, -2);
          Val rv = V_NIL;
          if (is_str(rk)) rv = tab_get_str(G, rk);
          if (rv == V_NIL) rv = from_host(L, -1);
          lua_settop(L, top0);
          return ret2(rk, rv);
        }
        if (__builtin_expect(t->host_ref != 0, 0)) {
          int top0 = lua_gettop(L);
          lua_rawgeti(L, REG, t->host_ref);
          push_to_host(L, nargs > 1 ? args[1] : V_NIL);
          if (lua_next(L, -2) == 0) { lua_settop(L, top0); return ret1(V_NIL); }
          Val rk = from_host(L, -2);
          Val rv = from_host(L, -1);
          lua_settop(L, top0);
          return ret2(rk, rv);
        }
        Val k = nargs > 1 ? args[1] : V_NIL;
        uint32_t arr_start = 0, hash_start = 0;
        bool in_hash = false;
        if (k != V_NIL) {
          if (is_int(k)) {
            int64_t ki = as_int(k);
            if (ki >= 1 && ki <= (int64_t)t->acap) { arr_start = (uint32_t)ki; }
            else { in_hash = true; }
          } else {
            k = norm_key(k);
            if (is_int(k) && as_int(k) >= 1 && as_int(k) <= (int64_t)t->acap) arr_start = (uint32_t)as_int(k);
            else in_hash = true;
          }
          if (in_hash) {
            uint32_t m = t->hcap - 1, idx = val_hash(k) & m;
            while (t->entries[idx].key != V_NIL && (t->entries[idx].key == V_DEADKEY || !key_eq(t->entries[idx].key, k))) idx = (idx + 1) & m;
            if (t->entries[idx].key == V_NIL) { raise("invalid key to 'next'"); return 0; }
            hash_start = idx + 1;
          }
        }
        if (!in_hash) {
          for (uint32_t i = arr_start; i < t->acap; i++) {
            if (t->arr[i] != V_NIL) return ret2(make_int((int64_t)i + 1), t->arr[i]);
          }
        }
        for (uint32_t i = hash_start; i < t->hcap; i++) {
          if (t->entries[i].key != V_NIL && t->entries[i].key != V_DEADKEY && t->entries[i].val != V_NIL) {
            return ret2(t->entries[i].key, t->entries[i].val);
          }
        }
        return ret1(V_NIL);
      }
      case NF_SELECT: {
        if (nargs < 1) { raise("bad argument #1 to 'select' (number expected, got no value)"); return 0; }
        if (is_str(args[0]) && as_str(args[0])->len >= 1 && as_str(args[0])->data[0] == '#') {
          return ret1(make_int(nargs - 1));
        }
        int64_t i;
        if (!check_int(args, nargs, 0, "select", i)) return 0;
        if (i < 0) i = (nargs - 1) + i + 1;
        if (i < 1) { raise("bad argument #1 to 'select' (index out of range)"); return 0; }
        int start = (int)i;
        int avail = start < nargs ? (nargs - start) : 0;
        if (nret < 0) { for (int k = 0; k < avail; k++) dst[k] = args[start + k]; return avail; }
        for (int k = 0; k < nret; k++) dst[k] = k < avail ? args[start + k] : V_NIL;
        return nret;
      }
      case NF_RAWGET:
        if (nargs >= 2 && is_box(args[0]) && as_box(args[0])->kind == BOX_HOST) {
          int top0 = lua_gettop(L);
          lua_rawgeti(L, REG, as_box(args[0])->host_ref);
          push_to_host(L, args[1]);
          lua_rawget(L, -2);
          Val rv = from_host(L, -1);
          lua_settop(L, top0);
          return ret1(rv);
        }
        if (nargs >= 2 && is_tab(args[0])) {
          Tab* t = as_tab(args[0]);
          Val rv = tab_rawget(t, args[1]);
          if (rv == V_NIL && t->is_env && rf.r_host_g != LUA_NOREF) {
            int top0 = lua_gettop(L);
            lua_rawgeti(L, REG, rf.r_host_g);
            if (is_str(args[1])) push_host_key(L, as_str(args[1]));
            else push_to_host(L, args[1]);
            lua_rawget(L, -2);
            rv = from_host(L, -1);
            lua_settop(L, top0);
          }
          return ret1(rv);
        }
        return ret1(V_NIL);
      case NF_RAWSET:
        if (nargs >= 3 && is_box(args[0]) && as_box(args[0])->kind == BOX_HOST) {
          int top0 = lua_gettop(L);
          lua_rawgeti(L, REG, as_box(args[0])->host_ref);
          push_to_host(L, args[1]);
          push_to_host(L, args[2]);
          FL_NOGC(L, lua_rawset(L, -3));
          lua_settop(L, top0);
          return ret1(args[0]);
        }
        if (nargs >= 3 && is_tab(args[0])) {
          Tab* t = as_tab(args[0]);
          if (t->is_env) set_env_val(args[1], args[2]);
          else tab_rawset(t, args[1], args[2]);
        }
        return ret1(nargs > 0 ? args[0] : V_NIL);
      case NF_RAWEQUAL: {
        if (nargs < 2) return ret1(V_FALSE);
        Val a = args[0], b = args[1];
        bool eq = false;
        if (a == b) eq = !is_flt(a) || as_flt(a) == as_flt(a);
        else if (is_int(a) && is_int(b)) eq = (as_int(a) == as_int(b));
        else if (is_flt(a) && is_flt(b)) eq = (as_flt(a) == as_flt(b));
        else if (is_num(a) && is_num(b)) eq = is_int(a) ? int_eq_flt(as_int(a), as_flt(b)) : int_eq_flt(as_int(b), as_flt(a));
        else if (is_box(a) && is_box(b)) {
          Box *ba = as_box(a), *bb = as_box(b);
          if (ba->kind == BOX_LUD && bb->kind == BOX_LUD) eq = (ba->def.ptr == bb->def.ptr);
          else if (ba->kind == BOX_HOST && bb->kind == BOX_HOST) {
            int top0 = lua_gettop(L);
            lua_rawgeti(L, REG, ba->host_ref);
            lua_rawgeti(L, REG, bb->host_ref);
            eq = lua_rawequal(L, -2, -1) != 0;
            lua_settop(L, top0);
          }
        }
        return ret1(eq ? V_TRUE : V_FALSE);
      }
      case NF_RAWLEN:
        if (nargs < 1) return ret1(make_int(0));
        if (is_tab(args[0])) return ret1(make_int(tab_len(as_tab(args[0]))));
        if (is_str(args[0])) return ret1(make_int(as_str(args[0])->len));
        if (is_box(args[0]) && as_box(args[0])->kind == BOX_HOST) {
          int top0 = lua_gettop(L);
          lua_rawgeti(L, REG, as_box(args[0])->host_ref);
          size_t n = lua_rawlen(L, -1);
          lua_settop(L, top0);
          return ret1(make_int((int64_t)n));
        }
        return ret1(make_int(0));
      case NF_GETMT: {
        if (nargs < 1) { raise("bad argument #1 to 'getmetatable' (value expected)"); return 0; }
        auto get_host_mt_from_top = [&](int top0) -> int {
          if (!lua_getmetatable(L, -1)) { lua_settop(L, top0); return ret1(V_NIL); }
          int _mt = TNIL; FL_NOGC(L, _mt = lua_getfield(L, -1, "__metatable")); if (_mt != TNIL) {
            Val prot = from_host(L, -1);
            lua_settop(L, top0);
            return ret1(prot);
          }
          pop(L, 1);
          Val mtv = from_host(L, -1);
          lua_settop(L, top0);
          return ret1(mtv);
        };
        if (is_tab(args[0]) && as_tab(args[0])->is_env) {
          Tab* gmt = as_tab(args[0])->mt;
          if (gmt) {
            Val prot = tab_get_str(gmt, make_ptr(TAG_STR, S_mm_metatable));
            if (prot != V_NIL) return ret1(prot);
            return ret1(make_ptr(TAG_TAB, gmt));
          }
          if (rf.host_g && rf.host_g->metatable && rf.r_host_g != LUA_NOREF) {
            int top0 = lua_gettop(L);
            lua_rawgeti(L, REG, rf.r_host_g);
            return get_host_mt_from_top(top0);
          }
          return ret1(V_NIL);
        }
        if (is_tab(args[0]) && as_tab(args[0])->host_ref != 0) {
          int top0 = lua_gettop(L);
          lua_rawgeti(L, REG, as_tab(args[0])->host_ref);
          return get_host_mt_from_top(top0);
        }
        if (is_obj(args[0])) {
          int top0 = lua_gettop(L);
          lua_rawgeti(L, REG, as_objbox(args[0])->host_ref);
          return get_host_mt_from_top(top0);
        }
        if (is_box(args[0])) {
          Box* b = as_box(args[0]);
          int mt_ref = LUA_NOREF;
          if (b->kind == BOX_VEC3) mt_ref = rf.r_mt_v3;
          else if (b->kind == BOX_VEC4) mt_ref = rf.r_mt_v4;
          else if (b->kind == BOX_QUAT) mt_ref = rf.r_mt_q;
          if (mt_ref != LUA_NOREF) {
            int top0 = lua_gettop(L);
            lua_rawgeti(L, REG, mt_ref);
            int _mt = TNIL; FL_NOGC(L, _mt = lua_getfield(L, -1, "__metatable")); if (_mt != TNIL) {
              Val prot = from_host(L, -1);
              lua_settop(L, top0);
              return ret1(prot);
            }
            pop(L, 1);
            Val mtv = from_host(L, -1);
            lua_settop(L, top0);
            return ret1(mtv);
          }
          if (b->kind == BOX_HOST || b->kind == BOX_TYPE || b->kind == BOX_METHOD || b->kind == BOX_FIELD) {
            int href = (b->kind == BOX_HOST) ? b->host_ref : b->def.host_ref;
            if (href > 0) {
              int top0 = lua_gettop(L);
              lua_rawgeti(L, REG, href);
              return get_host_mt_from_top(top0);
            }
          }
        }
        Tab* mt = get_mt(args[0]);
        if (!mt) return ret1(V_NIL);
        Val prot = tab_get_str(mt, make_ptr(TAG_STR, S_mm_metatable));
        if (prot != V_NIL) return ret1(prot);
        return ret1(make_ptr(TAG_TAB, mt));
      }
      case NF_SETMT: {
        if (nargs < 1 || !is_tab(args[0])) { raise_fmt("bad argument #1 to 'setmetatable' (table expected, got %s)", nargs < 1 ? "no value" : type_name(args[0])); return 0; }
        if (nargs < 2 || (args[1] != V_NIL && !is_tab(args[1]))) { raise_fmt("bad argument #2 to 'setmetatable' (nil or table expected, got %s)", nargs < 2 ? "no value" : type_name(args[1])); return 0; }
        Tab* t = as_tab(args[0]);
        if (__builtin_expect(t->host_ref != 0, 0)) {
          int top0 = lua_gettop(L);
          lua_rawgeti(L, REG, t->host_ref);
          if (lua_getmetatable(L, -1)) {
            int _mt = TNIL; FL_NOGC(L, _mt = lua_getfield(L, -1, "__metatable")); if (_mt != TNIL) { lua_settop(L, top0); raise("cannot change a protected metatable"); return 0; }
            pop(L, 2);
          }
          if (args[1] == V_NIL) lua_pushnil(L);
          else push_to_host(L, args[1]);
          lua_setmetatable(L, -2);
          lua_settop(L, top0);
          return ret1(args[0]);
        }
        if (t->mt && tab_get_str(t->mt, make_ptr(TAG_STR, S_mm_metatable)) != V_NIL) {
          raise("cannot change a protected metatable"); return 0;
        }
        if (__builtin_expect(t->is_env && rf.r_host_g != LUA_NOREF, 0)) {
          int top0 = lua_gettop(L);
          lua_rawgeti(L, REG, rf.r_host_g);
          if (lua_getmetatable(L, -1)) {
            int _mt = TNIL; FL_NOGC(L, _mt = lua_getfield(L, -1, "__metatable")); if (_mt != TNIL) { lua_settop(L, top0); raise("cannot change a protected metatable"); return 0; }
            pop(L, 2);
          }
          if (args[1] == V_NIL) lua_pushnil(L);
          else push_to_host(L, args[1]);
          lua_setmetatable(L, -2);
          lua_settop(L, top0);
        }
        t->mt = is_tab(args[1]) ? as_tab(args[1]) : nullptr;
        tab_bump_ver_any(t);
        if (t->mt && !(t->flags & 3) && tab_get_str(t->mt, make_ptr(TAG_STR, S_mm_gc)) != V_NIL) {
          t->flags |= 1;
          finalizables.push_back(t);
        }
        wb_obj(t);
        return ret1(args[0]);
      }
      case NF_PRINT: {
        for (int i = 0; i < nargs; i++) {
          if (i) putchar('\t');
          Str* s = val_tostring(args[i]);
          if (err) return 0;
          fwrite(s->data, 1, s->len, stdout);
        }
        putchar('\n');
        return ret0();
      }
      case NF_REQUIRE: {
        if (nargs < 1 || (!is_str(args[0]) && !is_num(args[0]))) {
          raise("bad argument #1 to 'require' (string expected)"); return 0;
        }
        Str* mstr = is_str(args[0]) ? as_str(args[0]) : val_tostring(args[0]);
        if (err) return 0;
        if (!RFBridge::host_room(L)) { raise("C stack overflow"); return 0; }
        std::string modname(mstr->data, mstr->len);
        int top0 = lua_gettop(L);

        // 1. Check host package.loaded[modname] first (shared with normal mods!)
        FL_NOGC(L, lua_getglobal(L, "package"));
        int pkg_idx = (lua_type(L, -1) == TTAB) ? lua_gettop(L) : 0;
        int loaded_idx = 0;
        if (pkg_idx) {
          int lt = TNIL;
          FL_NOGC(L, lt = lua_getfield(L, pkg_idx, "loaded"));
          if (lt == TTAB) {
            loaded_idx = lua_gettop(L);
            push_host_key(L, mstr);
            lua_rawget(L, loaded_idx);
            if (lua_toboolean(L, -1)) {
              if (lua_type(L, -1) == TTAB) {
                auto sit = host_stdlib_tab_to_vm.find(lua_topointer(L, -1));
                if (sit != host_stdlib_tab_to_vm.end()) {
                  Val vm_std = sit->second;
                  lua_settop(L, top0);
                  return ret1(vm_std);
                }
              }
              Val cached = from_host(L, -1);
              lua_settop(L, top0);
              return ret1(cached);
            }
            pop(L, 1);
          } else {
            pop(L, 1);
          }
        }

        // 1b. Respect package.preload[modname] (Lua's searcher #1 runs before Lua file searchers)
        bool has_preload = false;
        if (pkg_idx) {
          int plt = TNIL;
          FL_NOGC(L, plt = lua_getfield(L, pkg_idx, "preload"));
          if (plt == TTAB) {
            push_host_key(L, mstr);
            if (lua_rawget(L, -2) != TNIL) has_preload = true;
            pop(L, 1);
          }
          pop(L, 1);
        }

        // 2. Look for module inside autorun_fast (rf.script_dir/?.lua, rf.script_dir/?/init.lua) -> run in FastLua VM!
        std::string rel = modname;
        for (char& ch : rel) if (ch == '.') ch = '/';
        std::string found_path;
        if (!has_preload && !rf.script_dir.empty()) {
          std::string base = rf.script_dir;
          while (!base.empty() && (base.back() == '/' || base.back() == '\\')) base.pop_back();
          std::string cands[2] = { base + "/" + rel + ".lua", base + "/" + rel + "/init.lua" };
          for (const std::string& cand : cands) {
            FILE* fp = fopen(cand.c_str(), "rb");
            if (fp) { fclose(fp); found_path = cand; break; }
          }
        }
        if (!found_path.empty()) {
          // Compile with host loadfile, undump into FastLua VM, execute with (modname, found_path)
          lua_rawgeti(L, REG, orig_loadfile_ref);
          FL_NOGC(L, lua_pushlstring(L, found_path.data(), found_path.size()));
          if (rf.pcall(L, 1, 2) != 0) {
            Val ev = from_host(L, -1); lua_settop(L, top0); raise_val(ev); return 0;
          }
          if (lua_type(L, -2) != TFUN) {
            Val ev = from_host(L, -1); lua_settop(L, top0); raise_val(ev); return 0;
          }
          pop(L, 1); // pop nil err, leave chunk
          lua_pushvalue(L, -1);
          std::vector<uint8_t> buf;
          int dr = lua_dump(L, vm_dump_writer, &buf, 0);
          pop(L, 1);
          if (dr != 0) { lua_settop(L, top0); raise("require: failed to dump chunk"); return 0; }
          Proto* pr = undump(buf.data(), buf.size());
          if (!pr || err) { lua_settop(L, top0); return 0; }
          Clos* cl = alloc_clos(pr);
          init_chunk_upvs(cl, pr, make_ptr(TAG_TAB, G));
          lua_settop(L, loaded_idx ? loaded_idx : top0);
          Val cargs[2] = { make_ptr(TAG_STR, mstr), make_str(found_path.data(), found_path.size()) };
          Val res = V_NIL;
          call_val(make_ptr(TAG_CLOS, cl), cargs, 2, &res, 1, nullptr);
          if (err) { lua_settop(L, top0); return 0; }
          // Store in host package.loaded[modname] (respecting if the module already wrote package.loaded[modname])
          if (loaded_idx) {
            if (res != V_NIL) {
              push_host_key(L, mstr);
              push_to_host(L, res);
              FL_NOGC(L, lua_rawset(L, loaded_idx));
            } else {
              push_host_key(L, mstr);
              lua_rawget(L, loaded_idx);
              if (lua_type(L, -1) == TNIL) {
                pop(L, 1);
                res = V_TRUE;
                push_host_key(L, mstr);
                lua_pushboolean(L, 1);
                FL_NOGC(L, lua_rawset(L, loaded_idx));
              } else {
                res = from_host(L, -1);
                pop(L, 1);
              }
            }
          } else if (res == V_NIL) {
            res = V_TRUE;
          }
          lua_settop(L, top0);
          return ret2(res, make_str(found_path.data(), found_path.size()));
        }

        // 3. Not inside autorun_fast: delegate to host Lua's require(), temporarily adding autorun paths
        //    so require() works while fast mods load during on_lua_state_created (before REFramework sets package.path).
        std::string orig_path, aug_path;
        bool patched_path = false;
        if (pkg_idx) {
          int pt = TNIL;
          FL_NOGC(L, pt = lua_getfield(L, pkg_idx, "path"));
          if (pt == TSTR) {
            size_t plen = 0; const char* ps = lua_tolstring(L, -1, &plen);
            orig_path.assign(ps, plen);
            aug_path = orig_path;
            auto add_pat = [&](const std::string& pat) {
              if (aug_path.find(pat) == std::string::npos) {
                if (!aug_path.empty() && aug_path.back() != ';') aug_path.push_back(';');
                aug_path += pat;
              }
            };
            // Sibling autorun/ if script_dir has a parent (e.g. <parent>/autorun_fast -> <parent>/autorun)
            if (!rf.script_dir.empty()) {
              std::string base = rf.script_dir;
              while (!base.empty() && (base.back() == '/' || base.back() == '\\')) base.pop_back();
              size_t sl = base.find_last_of("/\\");
              if (sl != std::string::npos) {
                std::string par = base.substr(0, sl);
                add_pat(par + "/autorun/?.lua");
                add_pat(par + "/autorun/?/init.lua");
              }
            }
            add_pat("reframework/autorun/?.lua");
            add_pat("reframework/autorun/?/init.lua");
            if (aug_path != orig_path) {
              FL_NOGC(L, lua_pushlstring(L, aug_path.data(), aug_path.size()); lua_setfield(L, pkg_idx, "path"));
              patched_path = true;
            }
          }
          pop(L, 1);
        }

        auto restore_path = [&]() {
          if (!patched_path || !pkg_idx) return;
          int pt = TNIL;
          FL_NOGC(L, pt = lua_getfield(L, pkg_idx, "path"));
          bool unchanged = false;
          if (pt == TSTR) {
            size_t plen = 0; const char* ps = lua_tolstring(L, -1, &plen);
            unchanged = (plen == aug_path.size() && memcmp(ps, aug_path.data(), plen) == 0);
          }
          pop(L, 1);
          if (unchanged) {
            FL_NOGC(L, lua_pushlstring(L, orig_path.data(), orig_path.size()); lua_setfield(L, pkg_idx, "path"));
          }
        };

        if (rf.r_host_require == LUA_NOREF) {
          restore_path();
          lua_settop(L, top0);
          raise("host require unavailable");
          return 0;
        }
        int call_base = lua_gettop(L);
        lua_rawgeti(L, REG, rf.r_host_require);
        push_host_key(L, mstr);
        int want = (nret >= 0) ? nret : -1;
        if (rf.pcall(L, 1, want) != 0) {
          Val ev = from_host(L, -1);
          restore_path();
          lua_settop(L, top0);
          raise_val(ev);
          return 0;
        }
        int got = lua_gettop(L) - call_base;
        if (nret == 0) { restore_path(); lua_settop(L, top0); return 0; }
        int ret_n = (nret < 0) ? got : nret;
        for (int i = 0; i < ret_n; i++) dst[i] = (i < got) ? from_host(L, call_base + 1 + i) : V_NIL;
        restore_path();
        lua_settop(L, top0);
        return ret_n;
      }
      case NF_COLLECTGARBAGE: {
        const char* opt = (nargs > 0 && is_str(args[0])) ? as_str(args[0])->data : "collect";
        if (strcmp(opt, "collect") == 0) { gc_major(); if (!closing && !state_destroying) rf.collect_host(L); return ret1(make_int(0)); }
        if (strcmp(opt, "stop") == 0) { gc_stopped = true; return ret1(make_int(0)); }
        if (strcmp(opt, "restart") == 0) { gc_stopped = false; return ret1(make_int(0)); }
        if (strcmp(opt, "isrunning") == 0) return ret1(gc_stopped ? V_FALSE : V_TRUE);
        if (strcmp(opt, "count") == 0) return ret1(make_flt((double)(old_count + young_allocs) * 0.125));
        if (strcmp(opt, "step") == 0) { gc_minor(); return ret1(V_TRUE); }
        if (strcmp(opt, "incremental") == 0 || strcmp(opt, "generational") == 0) return ret1(make_str("generational"));
        return ret1(make_int(0));
      }
      case NF_LOADFILE: case NF_LOAD: {
        // Direct native Lua 5.4.3 binary chunk loading (no host 5.5 dependency!)
        if (id == NF_LOADFILE && nargs >= 1 && is_str(args[0])) {
          std::vector<uint8_t> fbuf;
          if (try_read_lua54_file(as_str(args[0])->data, fbuf)) {
            bool allow_bin = true;
            if (nargs >= 2 && is_str(args[1])) {
              Str* ms = as_str(args[1]);
              allow_bin = (memchr(ms->data, 'b', ms->len) != nullptr);
            }
            if (!allow_bin) return ret2(V_NIL, make_str("attempt to load a binary chunk"));
            Proto* pr = undump(fbuf.data(), fbuf.size());
            if (!pr || err) { Val ev = err_val; err = false; err_val = V_NIL; return ret2(V_NIL, ev); }
            Clos* cl = alloc_clos(pr);
            init_chunk_upvs(cl, pr, (nargs >= 3) ? args[2] : make_ptr(TAG_TAB, G));
            return ret1(make_ptr(TAG_CLOS, cl));
          }
        }
        if (id == NF_LOAD && nargs >= 1 && is_str(args[0])) {
          Str* s = as_str(args[0]);
          if (s->len >= 5 && s->data[0] == 0x1b && s->data[1] == 'L' && s->data[2] == 'u' && s->data[3] == 'a' && s->data[4] == 0x54) {
            bool allow_bin = true;
            if (nargs >= 3 && is_str(args[2])) {
              Str* ms = as_str(args[2]);
              allow_bin = (memchr(ms->data, 'b', ms->len) != nullptr);
            }
            if (!allow_bin) return ret2(V_NIL, make_str("attempt to load a binary chunk"));
            Proto* pr = undump((const uint8_t*)s->data, s->len);
            if (!pr || err) { Val ev = err_val; err = false; err_val = V_NIL; return ret2(V_NIL, ev); }
            Clos* cl = alloc_clos(pr);
            init_chunk_upvs(cl, pr, (nargs >= 4) ? args[3] : make_ptr(TAG_TAB, G));
            return ret1(make_ptr(TAG_CLOS, cl));
          }
        }
        int ref = (id == NF_LOADFILE) ? orig_loadfile_ref : orig_load_ref;
        int top0 = lua_gettop(L);
        lua_rawgeti(L, REG, ref);
        int pass_n = (id == NF_LOAD && nargs > 3) ? 3 : ((id == NF_LOADFILE && nargs > 2) ? 2 : nargs);
        for (int i = 0; i < pass_n; i++) push_to_host(L, args[i]);
        if (rf.pcall(L, pass_n, 2)) {
          Val ev = from_host(L, -1); lua_settop(L, top0); raise_val(ev); return 0;
        }
        if (lua_type(L, -2) != TFUN) {
          Val r0 = from_host(L, -2), r1 = from_host(L, -1);
          lua_settop(L, top0);
          return ret2(r0, r1);
        }
        pop(L, 1); // drop nil err
        std::vector<uint8_t> buf;
        auto dw = [](LS*, const void* p, size_t sz, void* ud) -> int {
          auto* v = (std::vector<uint8_t>*)ud;
          const uint8_t* b = (const uint8_t*)p;
          v->insert(v->end(), b, b + sz);
          return 0;
        };
        if (lua_dump(L, dw, &buf, 0) != 0) {
          Val fn = from_host(L, -1); lua_settop(L, top0); return ret1(fn);
        }
        lua_settop(L, top0);
        Proto* pr = undump(buf.data(), buf.size());
        if (!pr || err) { Val ev = err_val; err = false; err_val = V_NIL; return ret2(V_NIL, ev); }
        Clos* cl = alloc_clos(pr);
        Val env_val = make_ptr(TAG_TAB, G);
        if (id == NF_LOAD && nargs >= 4) env_val = args[3];
        else if (id == NF_LOADFILE && nargs >= 3) env_val = args[2];
        init_chunk_upvs(cl, pr, env_val);
        return ret1(make_ptr(TAG_CLOS, cl));
      }
      // ---- coroutine ----
      case NF_CO_CREATE: {
        if (nargs < 1 || !is_func_val(args[0])) {
          raise_fmt("bad argument #1 to 'create' (function expected, got %s)", nargs < 1 ? "no value" : type_name(args[0]));
          return 0;
        }
        Thread* th = alloc_thread(args[0]);
        return ret1(make_ptr(TAG_BOX, (Box*)th));
      }
      case NF_CO_RESUME: {
        if (nargs < 1 || !is_thread(args[0])) {
          raise_fmt("bad argument #1 to 'resume' (thread expected, got %s)", nargs < 1 ? "no value" : type_name(args[0]));
          return 0;
        }
        return resume_coroutine(as_thread(args[0]), args + 1, nargs - 1, dst, nret, false);
      }
      case NF_CO_YIELD: {
        if (cur_thread == main_thread) { raise("attempt to yield from outside a coroutine"); return 0; }
        raise("attempt to yield across a C-call boundary");
        return 0;
      }
      case NF_CO_WRAP: {
        if (nargs < 1 || !is_func_val(args[0])) {
          raise_fmt("bad argument #1 to 'wrap' (function expected, got %s)", nargs < 1 ? "no value" : type_name(args[0]));
          return 0;
        }
        Thread* th = alloc_thread(args[0]);
        Box* w = alloc_box(BOX_COWRAP);
        w->co = th;
        return ret1(make_ptr(TAG_BOX, w));
      }
      case NF_CO_STATUS: {
        if (nargs < 1 || !is_thread(args[0])) {
          raise_fmt("bad argument #1 to 'status' (thread expected, got %s)", nargs < 1 ? "no value" : type_name(args[0]));
          return 0;
        }
        Thread* th = as_thread(args[0]);
        const char* st = (th == cur_thread) ? "running"
                       : (th->status == TH_SUSPENDED ? "suspended"
                       : (th->status == TH_NORMAL ? "normal" : "dead"));
        return ret1(make_str(st));
      }
      case NF_CO_RUNNING: {
        return ret2(make_ptr(TAG_BOX, (Box*)cur_thread), (cur_thread == main_thread) ? V_TRUE : V_FALSE);
      }
      case NF_CO_ISYIELDABLE: {
        Thread* th = (nargs >= 1 && is_thread(args[0])) ? as_thread(args[0]) : cur_thread;
        bool y = (th != main_thread && th->c_depth == 0);
        return ret1(y ? V_TRUE : V_FALSE);
      }
      case NF_CO_CLOSE: {
        if (nargs < 1 || !is_thread(args[0])) {
          raise_fmt("bad argument #1 to 'close' (thread expected, got %s)", nargs < 1 ? "no value" : type_name(args[0]));
          return 0;
        }
        Thread* th = as_thread(args[0]);
        if (th == cur_thread) { raise("cannot close a running coroutine"); return 0; }
        if (th->status == TH_NORMAL) { raise("cannot close a normal coroutine"); return 0; }
        if (th->status == TH_DEAD) {
          if (th->had_err) {
            Val eo = th->err_obj; th->had_err = false; th->err_obj = V_NIL;
            return ret2(V_FALSE, eo);
          }
          return ret1(V_TRUE);
        }
        // Suspended coroutine: close all TBC variables and upvalues!
        Thread* caller = cur_thread;
        save_thread(caller); caller->status = TH_NORMAL;
        load_thread(th); th->status = TH_RUNNING; cur_thread = th;
        bool prev_err = err; Val prev_ev = err_val;
        err = false; err_val = V_NIL;
        close_upvs(th->stack, false);
        bool close_err = err; Val close_ev = err_val;
        err = prev_err; err_val = prev_ev;
        th->frames.clear(); th->top = th->stack; th->varg_top = 0; th->status = TH_DEAD;
        save_thread(th);
        recycle_thread_stack(th);
        load_thread(caller); caller->status = TH_RUNNING; cur_thread = caller;
        if (close_err) return ret2(V_FALSE, close_ev);
        return ret1(V_TRUE);
      }
      // ---- math ----
      case NF_MATH_ABS: {
        if (nargs < 1) { raise("bad argument #1 to 'abs' (number expected, got no value)"); return 0; }
        if (is_int(args[0])) { int64_t x = as_int(args[0]); return ret1(make_int(x < 0 ? (int64_t)(0ULL - (uint64_t)x) : x)); }
        Val v;
        if (!val_to_num(args[0], v)) { raise_fmt("bad argument #1 to 'abs' (number expected, got %s)", type_name(args[0])); return 0; }
        return ret1(make_flt(fabs(to_num(v))));
      }
      case NF_MATH_SQRT: { double x; if (!check_num(args, nargs, 0, "sqrt", x)) return 0; return ret1(make_flt(sqrt(x))); }
      case NF_MATH_SIN:  { double x; if (!check_num(args, nargs, 0, "sin", x)) return 0; return ret1(make_flt(sin(x))); }
      case NF_MATH_COS:  { double x; if (!check_num(args, nargs, 0, "cos", x)) return 0; return ret1(make_flt(cos(x))); }
      case NF_MATH_TAN:  { double x; if (!check_num(args, nargs, 0, "tan", x)) return 0; return ret1(make_flt(tan(x))); }
      case NF_MATH_ASIN: { double x; if (!check_num(args, nargs, 0, "asin", x)) return 0; return ret1(make_flt(asin(x))); }
      case NF_MATH_ACOS: { double x; if (!check_num(args, nargs, 0, "acos", x)) return 0; return ret1(make_flt(acos(x))); }
      case NF_MATH_ATAN: {
        double y; if (!check_num(args, nargs, 0, "atan", y)) return 0;
        if (nargs > 1 && args[1] != V_NIL) { double x; if (!check_num(args, nargs, 1, "atan", x)) return 0; return ret1(make_flt(atan2(y, x))); }
        return ret1(make_flt(atan(y)));
      }
      case NF_MATH_RAD:  { double x; if (!check_num(args, nargs, 0, "rad", x)) return 0; return ret1(make_flt(x * (3.14159265358979323846 / 180.0))); }
      case NF_MATH_DEG:  { double x; if (!check_num(args, nargs, 0, "deg", x)) return 0; return ret1(make_flt(x * (180.0 / 3.14159265358979323846))); }
      case NF_MATH_FLOOR: {
        if (nargs < 1) { raise("bad argument #1 to 'floor' (number expected, got no value)"); return 0; }
        Val v;
        if (!val_to_num(args[0], v)) { raise_fmt("bad argument #1 to 'floor' (number expected, got %s)", type_name(args[0])); return 0; }
        if (is_int(v)) return ret1(v);
        double d = floor(as_flt(v));
        if (d >= -9223372036854775808.0 && d < 9223372036854775808.0) return ret1(make_int((int64_t)d));
        return ret1(make_flt(d));
      }
      case NF_MATH_CEIL: {
        if (nargs < 1) { raise("bad argument #1 to 'ceil' (number expected, got no value)"); return 0; }
        Val v;
        if (!val_to_num(args[0], v)) { raise_fmt("bad argument #1 to 'ceil' (number expected, got %s)", type_name(args[0])); return 0; }
        if (is_int(v)) return ret1(v);
        double d = ceil(as_flt(v));
        if (d >= -9223372036854775808.0 && d < 9223372036854775808.0) return ret1(make_int((int64_t)d));
        return ret1(make_flt(d));
      }
      case NF_MATH_MIN: {
        if (nargs < 1) { raise("bad argument #1 to 'min' (value expected)"); return 0; }
        Val best = args[0];
        for (int i = 1; i < nargs; i++) { if (val_lt(args[i], best)) best = args[i]; if (err) return 0; }
        return ret1(best);
      }
      case NF_MATH_MAX: {
        if (nargs < 1) { raise("bad argument #1 to 'max' (value expected)"); return 0; }
        Val best = args[0];
        for (int i = 1; i < nargs; i++) { if (val_lt(best, args[i])) best = args[i]; if (err) return 0; }
        return ret1(best);
      }
      case NF_MATH_FMOD: {
        if (nargs < 2) { raise_fmt("bad argument #%d to 'fmod' (number expected, got no value)", nargs + 1); return 0; }
        Val n0, n1;
        if (!val_to_num(args[0], n0)) { raise_fmt("bad argument #1 to 'fmod' (number expected, got %s)", type_name(args[0])); return 0; }
        if (!val_to_num(args[1], n1)) { raise_fmt("bad argument #2 to 'fmod' (number expected, got %s)", type_name(args[1])); return 0; }
        if (is_int(n0) && is_int(n1)) {
          int64_t a = as_int(n0), b = as_int(n1);
          if (b == 0) { raise("bad argument #2 to 'fmod' (zero)"); return 0; }
          if (b == -1) return ret1(make_int(0));
          return ret1(make_int(a % b));
        }
        return ret1(make_flt(fmod(to_num(n0), to_num(n1))));
      }
      case NF_MATH_MODF: {
        double x; if (!check_num(args, nargs, 0, "modf", x)) return 0;
        double ip, fp = modf(x, &ip);
        if (ip == ip && ip >= -9223372036854775808.0 && ip < 9223372036854775808.0)
          return ret2(make_int((int64_t)ip), make_flt(fp));
        return ret2(make_flt(ip), make_flt(fp));
      }
      case NF_MATH_EXP: { double x; if (!check_num(args, nargs, 0, "exp", x)) return 0; return ret1(make_flt(exp(x))); }
      case NF_MATH_LOG: {
        double x; if (!check_num(args, nargs, 0, "log", x)) return 0;
        if (nargs > 1 && args[1] != V_NIL) { double b; if (!check_num(args, nargs, 1, "log", b)) return 0; return ret1(make_flt(log(x) / log(b))); }
        return ret1(make_flt(log(x)));
      }
      case NF_MATH_TOINT: {
        if (nargs < 1) { raise("bad argument #1 to 'tointeger' (value expected)"); return 0; }
        int64_t iv;
        if (val_to_int(args[0], iv)) return ret1(make_int(iv));
        return ret1(V_NIL);
      }
      case NF_MATH_TYPE: {
        if (nargs < 1) { raise("bad argument #1 to 'type' (value expected)"); return 0; }
        Val v = args[0];
        if (is_int(v)) return ret1(make_ptr(TAG_STR, S_integer));
        if (is_flt(v)) return ret1(make_ptr(TAG_STR, S_float));
        return ret1(V_NIL);
      }
      case NF_MATH_ULT: {
        int64_t a, b;
        if (!check_int(args, nargs, 0, "ult", a) || !check_int(args, nargs, 1, "ult", b)) return 0;
        return ret1(((uint64_t)a < (uint64_t)b) ? V_TRUE : V_FALSE);
      }
      case NF_MATH_RANDOM:     return call_host_ref(host_math_refs[0], args, nargs, dst, nret);
      case NF_MATH_RANDOMSEED: return call_host_ref(host_math_refs[1], args, nargs, dst, nret);

      // ---- table ----
      case NF_TAB_INSERT: {
        if (nargs < 2 || nargs > 3) { raise("wrong number of arguments to 'insert'"); return 0; }
        Val tv; if (!check_tab_like(args, nargs, 0, "insert", tv)) return 0;
        int64_t e = obj_len_i64(tv); if (err) return 0;
        e++;
        if (nargs == 2) {
          obj_seti(tv, e, args[1]); if (err) return 0;
        } else {
          int64_t pos; if (!check_int(args, nargs, 1, "insert", pos)) return 0;
          if (pos < 1 || pos > e) { raise("bad argument #2 to 'insert' (position out of bounds)"); return 0; }
          for (int64_t i = e; i > pos; i--) { Val tmp = obj_geti(tv, i - 1); if (err) return 0; obj_seti(tv, i, tmp); if (err) return 0; }
          obj_seti(tv, pos, args[2]); if (err) return 0;
        }
        return ret0();
      }
      case NF_TAB_REMOVE: {
        Val tv; if (!check_tab_like(args, nargs, 0, "remove", tv)) return 0;
        int64_t size = obj_len_i64(tv); if (err) return 0;
        int64_t pos = size;
        if (nargs > 1 && args[1] != V_NIL) {
          if (!check_int(args, nargs, 1, "remove", pos)) return 0;
        }
        if (pos != size && (pos < 1 || pos > size + 1)) {
          raise("bad argument #2 to 'remove' (position out of bounds)");
          return 0;
        }
        if (pos < 1 || pos > size) return ret1(V_NIL);
        Val res = obj_geti(tv, pos); if (err) return 0;
        for (int64_t i = pos; i < size; i++) { Val tmp = obj_geti(tv, i + 1); if (err) return 0; obj_seti(tv, i, tmp); if (err) return 0; }
        obj_seti(tv, size, V_NIL); if (err) return 0;
        if (is_tab(tv) && !as_tab(tv)->mt) {
          Tab* t = as_tab(tv);
          while (t->asize > 0 && t->asize <= t->acap && t->arr[t->asize - 1] == V_NIL) t->asize--;
        }
        return ret1(res);
      }
      case NF_TAB_CONCAT: {
        Val tv; if (!check_tab_like(args, nargs, 0, "concat", tv)) return 0;
        Str* sep = S_empty;
        if (nargs > 1 && args[1] != V_NIL) { if (!check_str(args, nargs, 1, "concat", sep)) return 0; }
        int64_t i = 1, j;
        if (nargs > 3 && args[3] != V_NIL) { if (!check_int(args, nargs, 3, "concat", j)) return 0; }
        else { j = obj_len_i64(tv); if (err) return 0; }
        if (nargs > 2 && args[2] != V_NIL) { if (!check_int(args, nargs, 2, "concat", i)) return 0; }
        std::string out;
        for (int64_t k = i; k <= j; k++) {
          if (k > i && sep->len) out.append(sep->data, sep->len);
          Val v = obj_geti(tv, k); if (err) return 0;
          if (!is_str(v) && !is_num(v)) { raise_fmt("invalid value (%s) at index %lld in table for 'concat'", type_name(v), (long long)k); return 0; }
          Str* s = val_tostring(v);
          out.append(s->data, s->len);
        }
        return ret1(make_str(out.data(), out.size()));
      }
      case NF_TAB_SORT: {
        Val tv; if (!check_tab_like(args, nargs, 0, "sort", tv)) return 0;
        int64_t n64 = obj_len_i64(tv); if (err) return 0;
        if (n64 >= INT32_MAX) { raise("array too big"); return 0; }
        uint32_t n = n64 > 0 ? (uint32_t)n64 : 0;
        if (n > 1) {
          Val cmp = nargs > 1 ? args[1] : V_NIL;
          if (cmp != V_NIL && !is_func_val(cmp)) { raise_fmt("bad argument #2 to 'sort' (function expected, got %s)", type_name(cmp)); return 0; }
          // Same algorithm as ltablib.c auxsort: same order for equal keys, and an inconsistent comparator can never leave the array.
          auto less = [&](Val x, Val y) -> bool {
            if (cmp == V_NIL) return val_lt(x, y);
            Val ca[2] = {x, y}, r = V_NIL;
            call_val(cmp, ca, 2, &r, 1, nullptr);
            return !err && is_truthy(r);
          };
          auto get = [&](uint32_t k) { return obj_geti(tv, k); };
          auto swp = [&](uint32_t a, Val va, uint32_t b, Val vb) { obj_seti(tv, a, va); if (!err) obj_seti(tv, b, vb); };
          Val* save_top = top;
          struct Range { uint32_t lo, up; };
          std::vector<Range> todo; todo.push_back({1, n});
          while (!todo.empty() && !err) {
            uint32_t lo = todo.back().lo, up = todo.back().up; todo.pop_back();
            while (lo < up) {
              Val x = get(lo); if (err) break;
              Val y = get(up); if (err) break;
              if (less(y, x)) { swp(lo, y, up, x); if (err) break; }
              if (err || up - lo == 1) break;
              uint32_t pv = (lo + up) / 2;
              x = get(pv); if (err) break;
              y = get(lo); if (err) break;
              if (less(x, y)) { swp(pv, y, lo, x); if (err) break; }
              else { if (err) break; y = get(up); if (err) break; if (less(y, x)) { swp(pv, y, up, x); if (err) break; } }
              if (err || up - lo == 2) break;
              Val P = get(pv); if (err) break;
              Val pup = get(up - 1); if (err) break;
              swp(pv, pup, up - 1, P); if (err) break;
              if (top < stack_lim) *top++ = P; // keep the pivot alive if the comparator edits the table
              uint32_t i2 = lo, j2 = up - 1;
              for (;;) {
                Val vi, vj;
                while (vi = get(++i2), !err && less(vi, P)) { if (i2 == up - 1) { raise("invalid order function for sorting"); break; } }
                if (err) break;
                while (vj = get(--j2), !err && less(P, vj)) { if (j2 < i2) { raise("invalid order function for sorting"); break; } }
                if (err) break;
                if (j2 < i2) break;
                swp(i2, vj, j2, vi);
                if (err) break;
              }
              top = save_top;
              if (err) break;
              Val a1 = get(up - 1); if (err) break;
              Val a2 = get(i2); if (err) break;
              swp(up - 1, a2, i2, a1); if (err) break;
              if (i2 - lo < up - i2) { if (i2 + 1 < up) todo.push_back({i2 + 1, up}); up = i2 - 1; }
              else { if (lo + 1 < i2) todo.push_back({lo, i2 - 1}); lo = i2 + 1; }
            }
          }
          top = save_top;
          if (err) return 0;
        }
        return ret0();
      }
      case NF_TAB_MOVE: {
        Val a1; if (!check_tab_like(args, nargs, 0, "move", a1)) return 0;
        int64_t f, e, tt;
        if (!check_int(args, nargs, 1, "move", f) || !check_int(args, nargs, 2, "move", e) || !check_int(args, nargs, 3, "move", tt)) return 0;
        Val a2 = a1;
        if (nargs > 4 && args[4] != V_NIL) { if (!check_tab_like(args, nargs, 4, "move", a2)) return 0; }
        if (e >= f && !(f > 0 || e < INT64_MAX + f)) { raise("bad argument #3 to 'move' (too many elements to move)"); return 0; }
        if (e >= f && tt > INT64_MAX - (e - f + 1) + 1) { raise("bad argument #4 to 'move' (destination wrap around)"); return 0; }
        if (e >= f) {
          int64_t n = e - f + 1;
          if (tt > f && a1 == a2) { for (int64_t i = n - 1; i >= 0; i--) { Val tmp = obj_geti(a1, f + i); if (err) return 0; obj_seti(a2, tt + i, tmp); if (err) return 0; } }
          else { for (int64_t i = 0; i < n; i++) { Val tmp = obj_geti(a1, f + i); if (err) return 0; obj_seti(a2, tt + i, tmp); if (err) return 0; } }
        }
        return ret1(a2);
      }
      case NF_TAB_PACK: {
        Tab* t = alloc_tab(nargs); if (nargs > 0) tab_exact_arr(t, (uint32_t)nargs);
        for (int i = 0; i < nargs; i++) tab_set_int(t, i + 1, args[i]);
        tab_set_str(t, make_str("n"), make_int(nargs));
        return ret1(make_ptr(TAG_TAB, t));
      }
      case NF_TAB_UNPACK: {
        Val tv; if (!check_tab_like(args, nargs, 0, "unpack", tv)) return 0;
        int64_t i = 1, e;
        if (nargs > 1 && args[1] != V_NIL) { if (!check_int(args, nargs, 1, "unpack", i)) return 0; }
        if (nargs > 2 && args[2] != V_NIL) { if (!check_int(args, nargs, 2, "unpack", e)) return 0; }
        else { e = obj_len_i64(tv); if (err) return 0; }
        if (e >= i && ((uint64_t)e - (uint64_t)i >= 1000000u || top + (e - i + 1) >= stack_lim || (dst >= stack && dst < stack_lim && dst + (e - i + 1) >= stack_lim))) { raise("too many results to unpack"); return 0; }
        int cnt = e >= i ? (int)(e - i + 1) : 0;
        if (__builtin_expect(is_tab(tv) && !as_tab(tv)->mt, 1)) {
          Tab* t = as_tab(tv);
          if (nret < 0) { for (int k = 0; k < cnt; k++) dst[k] = tab_get_int(t, i + k); return cnt; }
          for (int k = 0; k < nret; k++) dst[k] = k < cnt ? tab_get_int(t, i + k) : V_NIL;
          return nret;
        }
        int want = (nret < 0) ? cnt : (cnt < nret ? cnt : nret);
        Val tmp_buf[32];
        Val* tmp = (want <= 32) ? tmp_buf : (Val*)malloc((size_t)want * sizeof(Val));
        for (int k = 0; k < want; k++) {
          tmp[k] = obj_geti(tv, i + k);
          if (err) { if (tmp != tmp_buf) free(tmp); return 0; }
        }
        if (nret < 0) {
          for (int k = 0; k < cnt; k++) dst[k] = tmp[k];
          if (tmp != tmp_buf) free(tmp);
          return cnt;
        }
        for (int k = 0; k < want; k++) dst[k] = tmp[k];
        for (int k = want; k < nret; k++) dst[k] = V_NIL;
        if (tmp != tmp_buf) free(tmp);
        return nret;
      }

      // ---- string ----
      case NF_STR_LOWER: {
        Str* s; if (!check_str(args, nargs, 0, "lower", s)) return 0;
        bool any = false;
        for (uint32_t i = 0; i < s->len; i++) if ((unsigned)(s->data[i] - 'A') < 26) { any = true; break; }
        if (!any) return ret1(make_ptr(TAG_STR, s));
        char buf[512]; char* p = s->len < sizeof(buf) ? buf : (char*)malloc(s->len);
        for (uint32_t i = 0; i < s->len; i++) { char c = s->data[i]; p[i] = ((unsigned)(c - 'A') < 26) ? (c + 32) : c; }
        Val r = make_str(p, s->len);
        if (p != buf) free(p);
        return ret1(r);
      }
      case NF_STR_UPPER: {
        Str* s; if (!check_str(args, nargs, 0, "upper", s)) return 0;
        char buf[512]; char* p = s->len < sizeof(buf) ? buf : (char*)malloc(s->len);
        for (uint32_t i = 0; i < s->len; i++) { char c = s->data[i]; p[i] = ((unsigned)(c - 'a') < 26) ? (c - 32) : c; }
        Val r = make_str(p, s->len);
        if (p != buf) free(p);
        return ret1(r);
      }
      case NF_STR_LEN: { Str* s; if (!check_str(args, nargs, 0, "len", s)) return 0; return ret1(make_int(s->len)); }
      case NF_STR_SUB: {
        Str* s; if (!check_str(args, nargs, 0, "sub", s)) return 0;
        int64_t len = s->len;
        int64_t i; if (!check_int(args, nargs, 1, "sub", i)) return 0;
        int64_t j = len;
        if (nargs > 2 && args[2] != V_NIL) { if (!check_int(args, nargs, 2, "sub", j)) return 0; }
        if (i < 0) i = len + i + 1;
        if (j < 0) j = len + j + 1;
        if (i < 1) i = 1;
        if (j > len) j = len;
        if (i > j) return ret1(make_ptr(TAG_STR, S_empty));
        return ret1(make_str(s->data + i - 1, (size_t)(j - i + 1)));
      }
      case NF_STR_BYTE: {
        Str* s; if (!check_str(args, nargs, 0, "byte", s)) return 0;
        int64_t len = s->len;
        int64_t i = 1;
        if (nargs > 1 && args[1] != V_NIL) { if (!check_int(args, nargs, 1, "byte", i)) return 0; }
        int64_t j = i;
        if (nargs > 2 && args[2] != V_NIL) { if (!check_int(args, nargs, 2, "byte", j)) return 0; }
        if (i < 0) i = len + i + 1; if (j < 0) j = len + j + 1;
        if (i < 1) i = 1; if (j > len) j = len;
        int cnt = j >= i ? (int)(j - i + 1) : 0;
        if (nret < 0) { for (int k = 0; k < cnt; k++) dst[k] = make_int((uint8_t)s->data[i - 1 + k]); return cnt; }
        for (int k = 0; k < nret; k++) dst[k] = k < cnt ? make_int((uint8_t)s->data[i - 1 + k]) : V_NIL;
        return nret;
      }
      case NF_STR_CHAR: {
        char buf[256]; char* p = nargs <= 256 ? buf : (char*)malloc(nargs);
        for (int i = 0; i < nargs; i++) {
          int64_t ch;
          if (!check_int(args, nargs, i, "char", ch)) { if (p != buf) free(p); return 0; }
          if (ch < 0 || ch > 255) { if (p != buf) free(p); raise_fmt("bad argument #%d to 'char' (value out of range)", i + 1); return 0; }
          p[i] = (char)(uint8_t)ch;
        }
        Val r = make_str(p, nargs); if (p != buf) free(p); return ret1(r);
      }
      case NF_STR_REP: {
        Str* s; if (!check_str(args, nargs, 0, "rep", s)) return 0;
        int64_t n; if (!check_int(args, nargs, 1, "rep", n)) return 0;
        Str* sep = S_empty;
        if (nargs > 2 && args[2] != V_NIL) { if (!check_str(args, nargs, 2, "rep", sep)) return 0; }
        if (n <= 0) return ret1(make_ptr(TAG_STR, S_empty));
        std::string out;
        for (int64_t i = 0; i < n; i++) { if (i && sep->len) out.append(sep->data, sep->len); out.append(s->data, s->len); }
        return ret1(make_str(out.data(), out.size()));
      }
      case NF_STR_REVERSE: {
        Str* s; if (!check_str(args, nargs, 0, "reverse", s)) return 0;
        std::string out(s->data, s->len);
        std::reverse(out.begin(), out.end()); return ret1(make_str(out.data(), out.size()));
      }
      // ---- Native Lua 5.4 pattern engine (lstrlib.c MatchState semantics) ----
      case NF_STR_FIND:
      case NF_STR_MATCH:
      case NF_STR_GMATCH:
      case NF_STR_GMATCH_ITER:
      case NF_STR_GSUB: {
        struct LuaPat {
          VM* vm;
          const char* src_init;
          const char* src_end;
          const char* p_end;
          int matchdepth;
          int level;
          struct Cap { const char* init; ptrdiff_t len; } cap[32];
          enum : ptrdiff_t { CAP_UNFINISHED = -1, CAP_POSITION = -2 };
          static bool match_class(int c, int cl) {
            int res;
            switch (tolower(cl)) {
              case 'a': res = isalpha(c); break;
              case 'c': res = iscntrl(c); break;
              case 'd': res = isdigit(c); break;
              case 'g': res = isgraph(c); break;
              case 'l': res = islower(c); break;
              case 'p': res = ispunct(c); break;
              case 's': res = isspace(c); break;
              case 'u': res = isupper(c); break;
              case 'w': res = isalnum(c); break;
              case 'x': res = isxdigit(c); break;
              case 'z': res = (c == 0); break;
              default: return (cl == c);
            }
            return islower(cl) ? (res != 0) : (res == 0);
          }
          const char* classend(const char* p) {
            switch (*p++) {
              case '%':
                if (p == p_end) { vm->raise("malformed pattern (ends with '%')"); return nullptr; }
                return p + 1;
              case '[':
                if (p < p_end && *p == '^') p++;
                do {
                  if (p == p_end) { vm->raise("malformed pattern (missing ']')"); return nullptr; }
                  if (*(p++) == '%' && p < p_end) p++;
                } while (p < p_end && *p != ']');
                if (p == p_end) { vm->raise("malformed pattern (missing ']')"); return nullptr; }
                return p + 1;
              default:
                return p;
            }
          }
          bool matchbracketclass(int c, const char* p, const char* ec) {
            bool sig = true;
            if (*(p + 1) == '^') { sig = false; p++; }
            while (++p < ec) {
              if (*p == '%') {
                p++;
                if (match_class(c, (unsigned char)*p)) return sig;
              } else if ((*(p + 1) == '-') && (p + 2 < ec)) {
                p += 2;
                if ((unsigned char)*(p - 2) <= c && c <= (unsigned char)*p) return sig;
              } else if ((unsigned char)*p == c) return sig;
            }
            return !sig;
          }
          bool singlematch(const char* s, const char* p, const char* ep) {
            if (s >= src_end) return false;
            int c = (unsigned char)*s;
            switch (*p) {
              case '.': return true;
              case '%': return match_class(c, (unsigned char)*(p + 1));
              case '[': return matchbracketclass(c, p, ep - 1);
              default: return ((unsigned char)*p == c);
            }
          }
          const char* matchbalance(const char* s, const char* p) {
            if (p >= p_end - 1) { vm->raise("malformed pattern (missing arguments to '%b')"); return nullptr; }
            if (s >= src_end || *s != *p) return nullptr;
            int b = *p, e = *(p + 1), cont = 1;
            while (++s < src_end) {
              if (*s == e) { if (--cont == 0) return s + 1; }
              else if (*s == b) cont++;
            }
            return nullptr;
          }
          const char* max_expand(const char* s, const char* p, const char* ep) {
            ptrdiff_t i = 0;
            while (singlematch(s + i, p, ep)) i++;
            while (i >= 0) {
              const char* res = match(s + i, ep + 1);
              if (res) return res;
              if (vm->err) return nullptr;
              i--;
            }
            return nullptr;
          }
          const char* min_expand(const char* s, const char* p, const char* ep) {
            for (;;) {
              const char* res = match(s, ep + 1);
              if (res) return res;
              if (vm->err) return nullptr;
              if (singlematch(s, p, ep)) s++;
              else return nullptr;
            }
          }
          const char* start_capture(const char* s, const char* p, ptrdiff_t what) {
            if (level >= 32) { vm->raise("too many captures"); return nullptr; }
            int lv = level;
            cap[lv].init = s;
            cap[lv].len = what;
            level = lv + 1;
            const char* res = match(s, p);
            if (!res) level--;
            return res;
          }
          const char* end_capture(const char* s, const char* p) {
            int l = level - 1;
            for (; l >= 0; l--) {
              if (cap[l].len == CAP_UNFINISHED) {
                cap[l].len = s - cap[l].init;
                const char* res = match(s, p);
                if (!res) cap[l].len = CAP_UNFINISHED;
                return res;
              }
            }
            vm->raise("invalid pattern capture");
            return nullptr;
          }
          const char* match_capture(const char* s, int l) {
            l -= '1';
            if (l < 0 || l >= level || cap[l].len == CAP_UNFINISHED) { vm->raise_fmt("invalid capture index %%%d", l + 1); return nullptr; }
            if (cap[l].len == CAP_POSITION) { vm->raise_fmt("invalid capture index %%%d", l + 1); return nullptr; }
            size_t len = (size_t)cap[l].len;
            if ((size_t)(src_end - s) >= len && memcmp(cap[l].init, s, len) == 0) return s + len;
            return nullptr;
          }
          const char* match(const char* s, const char* p) {
            if (matchdepth-- <= 0) { vm->raise("pattern too complex"); return nullptr; }
            init:
            if (p != p_end) {
              switch (*p) {
                case '(':
                  if (p + 1 < p_end && *(p + 1) == ')') s = start_capture(s, p + 2, CAP_POSITION);
                  else s = start_capture(s, p + 1, CAP_UNFINISHED);
                  break;
                case ')':
                  s = end_capture(s, p + 1);
                  break;
                case '$':
                  if (p + 1 != p_end) goto dflt;
                  s = (s == src_end) ? s : nullptr;
                  break;
                case '%':
                  if (p + 1 < p_end && *(p + 1) == 'b') {
                    s = matchbalance(s, p + 2);
                    if (s) { p += 4; goto init; }
                  } else if (p + 1 < p_end && *(p + 1) == 'f') {
                    p += 2;
                    if (p >= p_end || *p != '[') { vm->raise("missing '[' after '%f' in pattern"); s = nullptr; break; }
                    const char* ep = classend(p);
                    if (!ep) { s = nullptr; break; }
                    unsigned char prev = (s == src_init) ? '\0' : (unsigned char)s[-1];
                    unsigned char cur = (s == src_end) ? '\0' : (unsigned char)*s;
                    if (!matchbracketclass(prev, p, ep - 1) && matchbracketclass(cur, p, ep - 1)) {
                      p = ep; goto init;
                    }
                    s = nullptr;
                  } else if (p + 1 < p_end && isdigit((unsigned char)*(p + 1))) {
                    s = match_capture(s, (unsigned char)*(p + 1));
                    if (s) { p += 2; goto init; }
                  } else goto dflt;
                  break;
                default: dflt: {
                  const char* ep = classend(p);
                  if (!ep) { s = nullptr; break; }
                  if (!singlematch(s, p, ep)) {
                    if (ep < p_end && (*ep == '*' || *ep == '?' || *ep == '-')) { p = ep + 1; goto init; }
                    s = nullptr;
                  } else {
                    if (ep < p_end && *ep == '?') {
                      const char* res = match(s + 1, ep + 1);
                      if (res) s = res;
                      else if (vm->err) s = nullptr;
                      else { p = ep + 1; goto init; }
                    } else if (ep < p_end && *ep == '+') {
                      s = max_expand(s + 1, p, ep);
                    } else if (ep < p_end && *ep == '*') {
                      s = max_expand(s, p, ep);
                    } else if (ep < p_end && *ep == '-') {
                      s = min_expand(s, p, ep);
                    } else {
                      s++; p = ep; goto init;
                    }
                  }
                  break;
                }
              }
            }
            matchdepth++;
            return s;
          }
          Val get_one_cap(int i, const char* s, const char* e) {
            if (i >= level) {
              if (i == 0) return vm->make_str(s, (size_t)(e - s));
              vm->raise_fmt("invalid capture index %%%d", i + 1); return V_NIL;
            }
            ptrdiff_t l = cap[i].len;
            if (l == CAP_UNFINISHED) { vm->raise("unfinished capture"); return V_NIL; }
            if (l == CAP_POSITION) return vm->make_int((int64_t)(cap[i].init - src_init) + 1);
            return vm->make_str(cap[i].init, (size_t)l);
          }
          int push_caps(const char* s, const char* e, Val* out, int max_out) {
            int nlevels = (level == 0 && s) ? 1 : level;
            int cnt = nlevels < max_out ? nlevels : max_out;
            for (int i = 0; i < cnt; i++) {
              out[i] = get_one_cap(i, s, e);
              if (vm->err) return 0;
            }
            return nlevels;
          }
        };

        auto norm_init = [](int64_t init, int64_t len) -> size_t {
          if (init < 0) init = len + init + 1;
          if (init < 1) init = 1;
          if (init > len + 1) return (size_t)(len + 1);
          return (size_t)(init - 1);
        };

        if (id == NF_STR_FIND || id == NF_STR_MATCH) {
          const char* fname = (id == NF_STR_FIND) ? "find" : "match";
          Str* s; if (!check_str(args, nargs, 0, fname, s)) return 0;
          Str* pat; if (!check_str(args, nargs, 1, fname, pat)) return 0;
          int64_t init = 1;
          if (nargs > 2 && args[2] != V_NIL) { if (!check_int(args, nargs, 2, fname, init)) return 0; }
          size_t start_off = norm_init(init, (int64_t)s->len);
          bool plain = (id == NF_STR_FIND) && (nargs > 3 && is_truthy(args[3]));
          if (id == NF_STR_FIND && !plain) {
            plain = true;
            for (uint32_t i = 0; i < pat->len; i++) {
              char c = pat->data[i];
              if (c=='^'||c=='$'||c=='('||c==')'||c=='%'||c=='.'||c=='['||c==']'||c=='*'||c=='+'||c=='-'||c=='?') { plain = false; break; }
            }
          }
          if (plain) {
            if (start_off > s->len) return ret1(V_NIL);
            if (pat->len == 0) return ret2(make_int((int64_t)start_off + 1), make_int((int64_t)start_off));
            const void* found = memmem(s->data + start_off, s->len - start_off, pat->data, pat->len);
            if (!found) return ret1(V_NIL);
            int64_t pos = ((const char*)found - s->data) + 1;
            return ret2(make_int(pos), make_int(pos + pat->len - 1));
          }
          if (start_off > s->len) return ret1(V_NIL);
          LuaPat ms{this, s->data, s->data + s->len, pat->data + pat->len, 200, 0, {}};
          const char* p = pat->data;
          bool anchor = (pat->len > 0 && p[0] == '^');
          if (anchor) p++;
          const char* s1 = s->data + start_off;
          do {
            ms.level = 0; ms.matchdepth = 200;
            const char* res = ms.match(s1, p);
            if (err) return 0;
            if (res) {
              if (id == NF_STR_FIND) {
                int ncap = ms.level;
                Val cbuf[34];
                cbuf[0] = make_int((int64_t)(s1 - s->data) + 1);
                cbuf[1] = make_int((int64_t)(res - s->data));
                for (int i = 0; i < ncap; i++) { cbuf[2 + i] = ms.get_one_cap(i, s1, res); if (err) return 0; }
                int tot = 2 + ncap;
                if (nret < 0) { for (int i = 0; i < tot; i++) dst[i] = cbuf[i]; return tot; }
                for (int i = 0; i < nret; i++) dst[i] = i < tot ? cbuf[i] : V_NIL;
                return nret;
              } else {
                Val cbuf[32];
                int tot = ms.push_caps(s1, res, cbuf, 32);
                if (err) return 0;
                if (nret < 0) { for (int i = 0; i < tot; i++) dst[i] = cbuf[i]; return tot; }
                for (int i = 0; i < nret; i++) dst[i] = i < tot ? cbuf[i] : V_NIL;
                return nret;
              }
            }
          } while (s1++ < ms.src_end && !anchor);
          return ret1(V_NIL);
        }
        if (id == NF_STR_GMATCH) {
          Str* s; if (!check_str(args, nargs, 0, "gmatch", s)) return 0;
          Str* pat; if (!check_str(args, nargs, 1, "gmatch", pat)) return 0;
          int64_t init = 1;
          if (nargs > 2 && args[2] != V_NIL) { if (!check_int(args, nargs, 2, "gmatch", init)) return 0; }
          size_t start_off = norm_init(init, (int64_t)s->len);
          GMatchState* gm = new GMatchState();
          gm->next = young_head; gm->kind = BOX_GMATCH; gm->mark = 0; gm->gen = 0; gm->age = 0;
          gm->s = s; gm->pat = pat; gm->pos = (uint32_t)start_off; gm->lastmatch = -1;
          young_head = gm; young_allocs++;
          return ret1(make_ptr(TAG_BOX, gm));
        }
        if (id == NF_STR_GMATCH_ITER) {
          if (nargs < 1 || !is_box(args[0]) || as_box(args[0])->kind != BOX_GMATCH) return ret1(V_NIL);
          GMatchState* gm = (GMatchState*)as_box(args[0]);
          Str* s = gm->s; Str* pat = gm->pat;
          LuaPat ms{this, s->data, s->data + s->len, pat->data + pat->len, 200, 0, {}};
          const char* p = pat->data;
          bool anchor = (pat->len > 0 && p[0] == '^');
          if (anchor) p++;
          const char* src = s->data + gm->pos;
          for (; src <= ms.src_end; src++) {
            ms.level = 0; ms.matchdepth = 200;
            const char* e = ms.match(src, p);
            if (err) return 0;
            if (e && (e - s->data) != gm->lastmatch) {
              gm->pos = (uint32_t)(e - s->data);
              gm->lastmatch = (int32_t)(e - s->data);
              Val cbuf[32];
              int tot = ms.push_caps(src, e, cbuf, 32);
              if (err) return 0;
              if (nret < 0) { for (int i = 0; i < tot; i++) dst[i] = cbuf[i]; return tot; }
              for (int i = 0; i < nret; i++) dst[i] = i < tot ? cbuf[i] : V_NIL;
              return nret;
            }
            if (anchor) break;
          }
          return ret1(V_NIL);
        }
        // NF_STR_GSUB
        Str* s; if (!check_str(args, nargs, 0, "gsub", s)) return 0;
        Str* pat; if (!check_str(args, nargs, 1, "gsub", pat)) return 0;
        if (nargs < 3) { raise("bad argument #3 to 'gsub' (string/function/table expected, got no value)"); return 0; }
        Val rep = args[2];
        int rep_type = is_str(rep) || is_num(rep) ? 0 : (is_tab(rep) || (is_box(rep) && as_box(rep)->kind == BOX_HOST) ? 1 : (is_func_val(rep) ? 2 : -1));
        if (rep_type < 0) { raise_fmt("bad argument #3 to 'gsub' (string/function/table expected, got %s)", type_name(rep)); return 0; }
        int64_t max_s = (int64_t)s->len + 1;
        if (nargs > 3 && args[3] != V_NIL) { if (!check_int(args, nargs, 3, "gsub", max_s)) return 0; }
        Str* rep_s = (rep_type == 0) ? val_tostring(rep) : nullptr;
        // Fast literal single-char replacement
        if (rep_type == 0 && pat->len == 1 && rep_s->len == 1 && max_s > (int64_t)s->len) {
          char pc_ = pat->data[0];
          if (pc_!='%'&&pc_!='.'&&pc_!='^'&&pc_!='$'&&pc_!='['&&pc_!='('&&pc_!=')'&&pc_!='*'&&pc_!='+'&&pc_!='-'&&pc_!='?'&&rep_s->data[0]!='%') {
            char from = pc_, to = rep_s->data[0];
            if (!memchr(s->data, from, s->len)) return ret2(args[0], make_int(0));
            char buf[512]; char* out = s->len < sizeof(buf) ? buf : (char*)malloc(s->len);
            int cnt = 0;
            for (uint32_t i = 0; i < s->len; i++) {
              if (s->data[i] == from) { out[i] = to; cnt++; } else out[i] = s->data[i];
            }
            Val rv = make_str(out, s->len);
            if (out != buf) free(out);
            return ret2(rv, make_int(cnt));
          }
        }
        LuaPat ms{this, s->data, s->data + s->len, pat->data + pat->len, 200, 0, {}};
        const char* p = pat->data;
        bool anchor = (pat->len > 0 && p[0] == '^');
        if (anchor) p++;
        const char* src = s->data;
        const char* lastmatch = nullptr;
        int64_t n = 0;
        std::string out;
        out.reserve(s->len + 16);
        Val* save_top = top;
        while (n < max_s) {
          ms.level = 0; ms.matchdepth = 200;
          const char* e = ms.match(src, p);
          if (err) { top = save_top; return 0; }
          if (e && e != lastmatch) {
            n++;
            lastmatch = e;
            if (rep_type == 0) {
              for (uint32_t i = 0; i < rep_s->len; i++) {
                if (rep_s->data[i] != '%') out.push_back(rep_s->data[i]);
                else {
                  i++;
                  if (i >= rep_s->len || rep_s->data[i] == '%') out.push_back('%');
                  else if (rep_s->data[i] == '0') out.append(src, (size_t)(e - src));
                  else if (isdigit((unsigned char)rep_s->data[i])) {
                    Val cv = ms.get_one_cap(rep_s->data[i] - '1', src, e);
                    if (err) { top = save_top; return 0; }
                    Str* cs = val_tostring(cv);
                    out.append(cs->data, cs->len);
                  } else {
                    top = save_top; raise_fmt("invalid use of '%%' in replacement string"); return 0;
                  }
                }
              }
            } else if (rep_type == 1) {
              Val key = ms.get_one_cap(0, src, e);
              if (err) { top = save_top; return 0; }
              Val rv = get_prop(rep, key);
              if (err) { top = save_top; return 0; }
              if (rv == V_NIL || rv == V_FALSE) out.append(src, (size_t)(e - src));
              else if (is_str(rv) || is_num(rv)) { Str* rs = val_tostring(rv); out.append(rs->data, rs->len); }
              else { top = save_top; raise_fmt("invalid replacement value (a %s)", type_name(rv)); return 0; }
            } else {
              Val cbuf[32];
              int nc = ms.push_caps(src, e, cbuf, 32);
              if (err) { top = save_top; return 0; }
              Val rv = V_NIL;
              call_val(rep, cbuf, nc, &rv, 1, nullptr);
              if (err) { top = save_top; return 0; }
              if (rv == V_NIL || rv == V_FALSE) out.append(src, (size_t)(e - src));
              else if (is_str(rv) || is_num(rv)) { Str* rs = val_tostring(rv); out.append(rs->data, rs->len); }
              else { top = save_top; raise_fmt("invalid replacement value (a %s)", type_name(rv)); return 0; }
            }
            src = e;
          } else if (src < ms.src_end) {
            out.push_back(*src++);
          } else break;
          if (anchor) break;
        }
        if (src < ms.src_end) out.append(src, (size_t)(ms.src_end - src));
        top = save_top;
        return ret2(make_str(out.data(), out.size()), make_int(n));
      }
      case NF_STR_FORMAT: {
        if (nargs < 1 || !is_str(args[0])) return call_host_ref(host_str_refs[4], args, nargs, dst, nret);
        Str* fmt = as_str(args[0]);
        const char* fs = fmt->data;
        const char* fe = fs + fmt->len;
        // Fast native formatter for common specifiers; fall back to host on %q/%a/%A/%p or unusual formats
        char sbuf[1024];
        size_t slen = 0;
        std::string heap_out;
        bool use_heap = false;
        auto append_bytes = [&](const char* data, size_t n) {
          if (!use_heap) {
            if (slen + n <= sizeof(sbuf)) { memcpy(sbuf + slen, data, n); slen += n; return; }
            heap_out.assign(sbuf, slen);
            use_heap = true;
          }
          heap_out.append(data, n);
        };
        bool fallback = false;
        int ai = 1;
        Val* save_top = top;
        for (const char* p = fs; p < fe; ) {
          if (*p != '%') {
            const char* q = (const char*)memchr(p, '%', (size_t)(fe - p));
            size_t chunk = q ? (size_t)(q - p) : (size_t)(fe - p);
            append_bytes(p, chunk);
            p += chunk;
            continue;
          }
          p++;
          if (p >= fe) { fallback = true; break; }
          if (*p == '%') { append_bytes("%", 1); p++; continue; }
          const char* spec_start = p - 1;
          bool left_align = false;
          int width = -1, prec = -1;
          while (p < fe && (*p == '-' || *p == '+' || *p == ' ' || *p == '#' || *p == '0')) { if (*p == '-') left_align = true; p++; }
          if (p < fe && *p >= '0' && *p <= '9') { width = 0; while (p < fe && *p >= '0' && *p <= '9') { width = width * 10 + (*p - '0'); p++; if (width > 1000) { fallback = true; break; } } }
          if (fallback || p >= fe) { fallback = true; break; }
          if (*p == '.') { p++; prec = 0; while (p < fe && *p >= '0' && *p <= '9') { prec = prec * 10 + (*p - '0'); p++; if (prec > 1000) { fallback = true; break; } } }
          if (fallback || p >= fe) { fallback = true; break; }
          char spec = *p++;
          if (spec == 'q' || spec == 'a' || spec == 'A' || spec == 'p' || (size_t)(p - spec_start) > 24) { fallback = true; break; }
          if (ai >= nargs) { fallback = true; break; }
          Val av = args[ai++];
          if (spec == 's') {
            Str* sv_ = val_tostring(av);
            if (err) { top = save_top; return 0; }
            size_t n = sv_->len;
            if (prec >= 0 && (size_t)prec < n) n = (size_t)prec;
            if (width > (int)n) {
              size_t pad = (size_t)(width - (int)n);
              if (left_align) { append_bytes(sv_->data, n); for (size_t k = 0; k < pad; k++) append_bytes(" ", 1); }
              else { for (size_t k = 0; k < pad; k++) append_bytes(" ", 1); append_bytes(sv_->data, n); }
            } else append_bytes(sv_->data, n);
          } else if (spec == 'c') {
            int64_t ch;
            if (!val_to_int(av, ch)) { fallback = true; break; }
            char c = (char)(unsigned char)ch;
            if (width > 1) {
              size_t pad = (size_t)(width - 1);
              if (left_align) { append_bytes(&c, 1); for (size_t k = 0; k < pad; k++) append_bytes(" ", 1); }
              else { for (size_t k = 0; k < pad; k++) append_bytes(" ", 1); append_bytes(&c, 1); }
            } else append_bytes(&c, 1);
          } else if (spec == 'd' || spec == 'i' || spec == 'u' || spec == 'x' || spec == 'X' || spec == 'o') {
            int64_t iv;
            if (!val_to_int(av, iv)) { fallback = true; break; }
            char cfmt[32];
            size_t fl = (size_t)(p - spec_start - 1);
            memcpy(cfmt, spec_start, fl);
            cfmt[fl] = 'l'; cfmt[fl + 1] = 'l'; cfmt[fl + 2] = spec; cfmt[fl + 3] = '\0';
            char tmp[256];
            int n = (spec == 'd' || spec == 'i') ? snprintf(tmp, sizeof(tmp), cfmt, (long long)iv)
                                                 : snprintf(tmp, sizeof(tmp), cfmt, (unsigned long long)(uint64_t)iv);
            if (n < 0 || n >= (int)sizeof(tmp)) { fallback = true; break; }
            append_bytes(tmp, (size_t)n);
          } else if (spec == 'f' || spec == 'e' || spec == 'E' || spec == 'g' || spec == 'G') {
            Val nv;
            if (!val_to_num(av, nv)) { fallback = true; break; }
            double dv = to_num(nv);
            char cfmt[32];
            size_t fl = (size_t)(p - spec_start);
            memcpy(cfmt, spec_start, fl); cfmt[fl] = '\0';
            char tmp[512];
            int n = snprintf(tmp, sizeof(tmp), cfmt, dv);
            if (n < 0 || n >= (int)sizeof(tmp)) { fallback = true; break; }
            append_bytes(tmp, (size_t)n);
          } else {
            fallback = true; break;
          }
        }
        top = save_top;
        if (!fallback) {
          return ret1(use_heap ? make_str(heap_out.data(), heap_out.size()) : make_str(sbuf, slen));
        }
        // Host fallback (with __tostring applied only for %s/%q tables)
        bool any_conv = false;
        std::vector<Val> fa(args, args + nargs);
        ai = 1;
        for (const char* p = fs; p < fe && ai < nargs; p++) {
          if (*p != '%') continue;
          p++;
          if (p >= fe) break;
          if (*p == '%') continue;
          while (p < fe && (*p == '-' || *p == '+' || *p == ' ' || *p == '#' || *p == '0')) p++;
          while (p < fe && *p >= '0' && *p <= '9') p++;
          if (p < fe && *p == '.') { p++; while (p < fe && *p >= '0' && *p <= '9') p++; }
          if (p >= fe) break;
          char spec = *p;
          if (spec == 's' && is_tab(fa[ai]) && as_tab(fa[ai])->mt) {
            Str* ts = val_tostring(fa[ai]);
            if (err) { top = save_top; return 0; }
            fa[ai] = make_ptr(TAG_STR, ts);
            if (top < stack_lim) *top++ = fa[ai];
            any_conv = true;
          }
          ai++;
        }
        int got = call_host_ref(host_str_refs[4], any_conv ? fa.data() : args, nargs, dst, nret);
        top = save_top;
        return got;
      }
      case NF_STR_PACK:     return call_host_ref(host_str_refs[5], args, nargs, dst, nret);
      case NF_STR_UNPACK:   return call_host_ref(host_str_refs[6], args, nargs, dst, nret);
      case NF_STR_PACKSIZE: return call_host_ref(host_str_refs[7], args, nargs, dst, nret);

      // ---- os ----
      case NF_OS_CLOCK: return ret1(make_flt((double)clock() / (double)CLOCKS_PER_SEC));
      case NF_OS_GETENV: {
        if (nargs < 1 || !is_str(args[0])) return ret1(V_NIL);
        const char* v = getenv(as_str(args[0])->data);
        return ret1(v ? make_str(v) : V_NIL);
      }
      case NF_OS_TIME: {
        if (nargs == 0 || args[0] == V_NIL) return ret1(make_int((int64_t)time(nullptr)));
        if (!is_tab(args[0])) {
          raise_fmt("bad argument #1 to 'time' (table expected, got %s)", type_name(args[0]));
          return 0;
        }
        Tab* t = as_tab(args[0]);
        auto get_field_int = [&](const char* nm, bool has_def, int defv, int delta, int& out) -> bool {
          Val v = tab_get_str(t, make_str(nm));
          if (v == V_NIL) {
            if (!has_def) { raise_fmt("field '%s' missing in date table", nm); return false; }
            out = defv;
            return true;
          }
          int64_t iv;
          if (!val_to_int(v, iv)) {
            if (is_num(v)) raise_fmt("field '%s' is not an integer", nm);
            else raise_fmt("field '%s' is not a valid integer", nm);
            return false;
          }
          if ((delta < 0 && iv < (int64_t)INT_MIN - delta) || (delta > 0 && iv > (int64_t)INT_MAX - delta) || iv + delta < INT_MIN || iv + delta > INT_MAX) {
            raise_fmt("field '%s' is out-of-bound", nm);
            return false;
          }
          out = (int)(iv + delta);
          return true;
        };
        struct tm ts{};
        if (!get_field_int("sec", true, 0, 0, ts.tm_sec)) return 0;
        if (!get_field_int("min", true, 0, 0, ts.tm_min)) return 0;
        if (!get_field_int("hour", true, 12, 0, ts.tm_hour)) return 0;
        if (!get_field_int("day", false, 0, 0, ts.tm_mday)) return 0;
        if (!get_field_int("month", false, 0, -1, ts.tm_mon)) return 0;
        if (!get_field_int("year", false, 0, -1900, ts.tm_year)) return 0;
        Val isdst_v = tab_get_str(t, make_str("isdst"));
        ts.tm_isdst = (isdst_v == V_NIL) ? -1 : (is_truthy(isdst_v) ? 1 : 0);
        ts.tm_wday = -1;
        time_t res = mktime(&ts);
        if (res == (time_t)-1 && ts.tm_wday == -1) {
          raise("time result cannot be represented in this installation");
          return 0;
        }
        tab_set_str(t, make_str("year"), make_int((int64_t)ts.tm_year + 1900));
        tab_set_str(t, make_str("month"), make_int((int64_t)ts.tm_mon + 1));
        tab_set_str(t, make_str("day"), make_int((int64_t)ts.tm_mday));
        tab_set_str(t, make_str("hour"), make_int((int64_t)ts.tm_hour));
        tab_set_str(t, make_str("min"), make_int((int64_t)ts.tm_min));
        tab_set_str(t, make_str("sec"), make_int((int64_t)ts.tm_sec));
        tab_set_str(t, make_str("wday"), make_int((int64_t)ts.tm_wday + 1));
        tab_set_str(t, make_str("yday"), make_int((int64_t)ts.tm_yday + 1));
        tab_set_str(t, make_str("isdst"), ts.tm_isdst < 0 ? V_NIL : (ts.tm_isdst > 0 ? V_TRUE : V_FALSE));
        return ret1(make_int((int64_t)res));
      }
      case NF_OS_DATE: {
        const char* fmt = "%c";
        size_t flen = 2;
        if (nargs >= 1 && args[0] != V_NIL) {
          if (is_str(args[0])) { Str* s = as_str(args[0]); fmt = s->data; flen = s->len; }
          else if (is_num(args[0])) { Str* s = val_tostring(args[0]); fmt = s->data; flen = s->len; }
          else { raise_fmt("bad argument #1 to 'os.date' (string expected, got %s)", type_name(args[0])); return 0; }
        }
        time_t tt;
        if (nargs < 2 || args[1] == V_NIL) {
          tt = time(nullptr);
        } else {
          int64_t ti;
          if (!val_to_int(args[1], ti)) {
            if (is_num(args[1])) raise("bad argument #2 to 'os.date' (number has no integer representation)");
            else raise_fmt("bad argument #2 to 'os.date' (number expected, got %s)", type_name(args[1]));
            return 0;
          }
          tt = (time_t)ti;
        }
        struct tm tmr{};
        struct tm* res_tm = nullptr;
        if (flen > 0 && fmt[0] == '!') {
          fmt++; flen--;
          res_tm = gmtime_r(&tt, &tmr);
        } else {
          res_tm = localtime_r(&tt, &tmr);
        }
        if (!res_tm) { raise("date result cannot be represented in this installation"); return 0; }
        if (flen == 2 && fmt[0] == '*' && fmt[1] == 't') {
          Tab* res = alloc_tab(0, 16);
          tab_set_str(res, make_str("year"), make_int((int64_t)tmr.tm_year + 1900));
          tab_set_str(res, make_str("month"), make_int((int64_t)tmr.tm_mon + 1));
          tab_set_str(res, make_str("day"), make_int((int64_t)tmr.tm_mday));
          tab_set_str(res, make_str("hour"), make_int((int64_t)tmr.tm_hour));
          tab_set_str(res, make_str("min"), make_int((int64_t)tmr.tm_min));
          tab_set_str(res, make_str("sec"), make_int((int64_t)tmr.tm_sec));
          tab_set_str(res, make_str("wday"), make_int((int64_t)tmr.tm_wday + 1));
          tab_set_str(res, make_str("yday"), make_int((int64_t)tmr.tm_yday + 1));
          tab_set_str(res, make_str("isdst"), tmr.tm_isdst < 0 ? V_NIL : (tmr.tm_isdst > 0 ? V_TRUE : V_FALSE));
          return ret1(make_ptr(TAG_TAB, res));
        }
        std::string out;
        out.reserve(flen + 32);
        const char* valid_single = "aAbBcCdDeFgGhHIjmMnprRStTuUVwWxXyYzZ%";
        const char* valid_E = "cCxXyY";
        const char* valid_O = "deHImMSuUVwWy";
        for (size_t i = 0; i < flen; i++) {
          char c = fmt[i];
          if (c != '%') { out.push_back(c); continue; }
          if (i + 1 >= flen) {
            raise("bad argument #1 to 'os.date' (invalid conversion specifier '%')");
            return 0;
          }
          char c1 = fmt[++i];
          if (c1 == '%') { out.push_back('%'); continue; }
          char spec[4] = {'%', c1, '\0', '\0'};
          size_t slen = 1;
          if (c1 == 'E') {
            if (i + 1 >= flen || !strchr(valid_E, fmt[i + 1])) {
              char bad[4] = {'%', 'E', (i + 1 < flen) ? fmt[i + 1] : '\0', '\0'};
              raise_fmt("bad argument #1 to 'os.date' (invalid conversion specifier '%s')", bad);
              return 0;
            }
            spec[2] = fmt[++i]; slen = 2;
          } else if (c1 == 'O') {
            if (i + 1 >= flen || !strchr(valid_O, fmt[i + 1])) {
              char bad[4] = {'%', 'O', (i + 1 < flen) ? fmt[i + 1] : '\0', '\0'};
              raise_fmt("bad argument #1 to 'os.date' (invalid conversion specifier '%s')", bad);
              return 0;
            }
            spec[2] = fmt[++i]; slen = 2;
          } else if (c1 == '\0' || !strchr(valid_single, c1)) {
            raise_fmt("bad argument #1 to 'os.date' (invalid conversion specifier '%%%c')", c1);
            return 0;
          }
          (void)slen;
          char buf[256];
          size_t n = strftime(buf, sizeof(buf), spec, &tmr);
          if (n > 0) out.append(buf, n);
        }
        return ret1(make_str(out.data(), out.size()));
      }
      case NF_OS_DIFFTIME: {
        double t2, t1;
        if (!check_num(args, nargs, 0, "difftime", t2) || !check_num(args, nargs, 1, "difftime", t1)) return 0;
        return ret1(make_flt(t2 - t1));
      }
      case NF_OS_REMOVE: {
        Str* fn; if (!check_str(args, nargs, 0, "remove", fn)) return 0;
        if (::remove(fn->data) == 0) return ret1(V_TRUE);
        int en = errno;
        if (nret == 0) return 0;
        Val r[3] = { V_NIL, make_str(strerror(en)), make_int(en) };
        int c = nret < 0 ? 3 : nret;
        for (int i = 0; i < c; i++) dst[i] = i < 3 ? r[i] : V_NIL;
        return c;
      }
      case NF_OS_RENAME: {
        Str* oldn; if (!check_str(args, nargs, 0, "rename", oldn)) return 0;
        Str* newn; if (!check_str(args, nargs, 1, "rename", newn)) return 0;
        if (::rename(oldn->data, newn->data) == 0) return ret1(V_TRUE);
        int en = errno;
        if (nret == 0) return 0;
        Val r[3] = { V_NIL, make_str(strerror(en)), make_int(en) };
        int c = nret < 0 ? 3 : nret;
        for (int i = 0; i < c; i++) dst[i] = i < 3 ? r[i] : V_NIL;
        return c;
      }
      case NF_DEBUG_TRACEBACK: {
        int argi = 0;
        if (nargs > 0 && is_thread(args[0])) argi = 1;
        std::string out;
        if (argi < nargs && args[argi] != V_NIL) {
          if (!is_str(args[argi]) && !is_num(args[argi])) return ret1(args[argi]);
          Str* ms = val_tostring(args[argi]);
          out.append(ms->data, ms->len);
          out.push_back('\n');
        }
        int64_t lvl = 1;
        if (argi + 1 < nargs && args[argi + 1] != V_NIL) {
          if (!check_int(args, nargs, argi + 1, "traceback", lvl)) return 0;
        }
        out += "stack traceback:";
        if (lvl < 1) lvl = 1;
        for (int lv = (int)lvl; lv < (int)lvl + 32; lv++) {
          Proto* fp = nullptr; int fpc = -1;
          if (!get_err_frame(lv, fp, fpc)) {
            if (lv == (int)lvl) continue;
            break;
          }
          if (fp) {
            int ln = fp->get_line(fpc);
            char lbuf[160];
            snprintf(lbuf, sizeof(lbuf), "\n\t%s:%d: in function", fp->short_src, ln);
            out += lbuf;
          }
        }
        return ret1(make_str(out.data(), out.size()));
      }
      case NF_DEBUG_GETINFO: {
        int argi = 0;
        Thread* th = cur_thread;
        if (nargs > 0 && is_thread(args[0])) { th = as_thread(args[0]); argi = 1; }
        if (argi >= nargs) { raise("bad argument #1 to 'getinfo' (function or level expected)"); return 0; }
        const char* what = "flnSrtu";
        if (argi + 1 < nargs && args[argi + 1] != V_NIL) {
          Str* ws; if (!check_str(args, nargs, argi + 1, "getinfo", ws)) return 0;
          what = ws->data;
        }
        Proto* fp = nullptr; int fpc = -1;
        bool is_c = false;
        Val fn_val = V_NIL;
        if (is_int(args[argi]) || is_num(args[argi])) {
          int64_t lvl; if (!check_int(args, nargs, argi, "getinfo", lvl)) return 0;
          if (lvl < 0) return ret1(V_NIL);
          if (lvl == 0 && th == cur_thread) {
            is_c = true; fn_val = make_cfn(NF_DEBUG_GETINFO);
          } else if (th == cur_thread) {
            int r = get_frame_info((int)lvl, fp, fpc);
            if (r < 0) return ret1(V_NIL);
            if (r == 0) is_c = true;
          } else {
            int nfr = (int)th->frames.size();
            int idx = nfr - 1 - (int)lvl;
            if (idx < 0 || idx >= nfr) return ret1(V_NIL);
            const Frame& fr = th->frames[idx];
            if (fr.cl && fr.cl->p) { fp = fr.cl->p; fpc = (int)fr.pc - 1; fn_val = make_ptr(TAG_CLOS, fr.cl); }
            else is_c = true;
          }
        } else if (is_clos(args[argi])) {
          fp = as_clos(args[argi])->p; fn_val = args[argi];
        } else if (is_func_val(args[argi])) {
          is_c = true; fn_val = args[argi];
        } else {
          raise_fmt("bad argument #%d to 'getinfo' (function or level expected)", argi + 1);
          return 0;
        }
        Tab* info = alloc_tab(0, 12);
        for (const char* w = what; *w; w++) {
          switch (*w) {
            case 'S':
              if (is_c || !fp) {
                tab_set_str(info, make_str("source"), make_str("=[C]"));
                tab_set_str(info, make_str("short_src"), make_str("[C]"));
                tab_set_str(info, make_str("linedefined"), make_int(-1));
                tab_set_str(info, make_str("lastlinedefined"), make_int(-1));
                tab_set_str(info, make_str("what"), make_str("C"));
              } else {
                tab_set_str(info, make_str("source"), fp->source ? make_ptr(TAG_STR, fp->source) : make_str("=?"));
                tab_set_str(info, make_str("short_src"), make_str(fp->short_src));
                tab_set_str(info, make_str("linedefined"), make_int(fp->linedefined));
                tab_set_str(info, make_str("lastlinedefined"), make_int(fp->lastlinedefined));
                tab_set_str(info, make_str("what"), make_str(fp->linedefined == 0 ? "main" : "Lua"));
              }
              break;
            case 'l':
              tab_set_str(info, make_str("currentline"), make_int((!is_c && fp && fpc >= 0) ? fp->get_line(fpc) : -1));
              break;
            case 'u':
              tab_set_str(info, make_str("nups"), make_int((!is_c && fp) ? (int64_t)fp->nup : 0));
              tab_set_str(info, make_str("nparams"), make_int((!is_c && fp) ? (int64_t)fp->numparams : 0));
              tab_set_str(info, make_str("isvararg"), (!is_c && fp) ? (fp->flag ? V_TRUE : V_FALSE) : V_TRUE);
              break;
            case 'n':
              tab_set_str(info, make_str("name"), V_NIL);
              tab_set_str(info, make_str("namewhat"), make_str(""));
              break;
            case 't':
              tab_set_str(info, make_str("istailcall"), V_FALSE);
              break;
            case 'f':
              if (fn_val != V_NIL) tab_set_str(info, make_str("func"), fn_val);
              break;
            default: break;
          }
        }
        return ret1(make_ptr(TAG_TAB, info));
      }

      // ---- Real REFramework Type / Method / Field definitions ----
      case NF_TD_FULL: {
        if (nargs >= 1 && is_box(args[0]) && as_box(args[0])->kind == BOX_TYPE && RFBridge::g_sdk && RFBridge::g_sdk->type_definition) {
          char buf[512] = {}; unsigned int len = 0;
          if (RFBridge::g_sdk->type_definition->get_full_name((REFrameworkTypeDefinitionHandle)as_box(args[0])->def.ptr, buf, sizeof(buf) - 1, &len) == REFRAMEWORK_ERROR_NONE) {
            return ret1(make_str(buf, len));
          }
        }
        return host_invoke_method_fallback(args[0], "get_full_name", args, nargs, dst, nret);
      }
      case NF_TD_METHOD: {
        if (nargs >= 2 && is_box(args[0]) && as_box(args[0])->kind == BOX_TYPE && is_str(args[1])) {
          auto td = (REFrameworkTypeDefinitionHandle)as_box(args[0])->def.ptr;
          RFMethodEntry* m = lookup_method(td, as_str(args[1]));
          if (!m) return ret1(V_NIL);
          if (Box* mb = sud_get(m->h)) return ret1(make_ptr(TAG_BOX, mb));
        }
        return host_invoke_method_fallback(args[0], "get_method", args, nargs, dst, nret);
      }
      case NF_TD_FIELD: {
        if (nargs >= 2 && is_box(args[0]) && as_box(args[0])->kind == BOX_TYPE && is_str(args[1])) {
          auto td = (REFrameworkTypeDefinitionHandle)as_box(args[0])->def.ptr;
          RFFieldEntry* f = lookup_field(td, as_str(args[1]));
          if (!f) return ret1(V_NIL);
          if (Box* fb = sud_get(f->h)) return ret1(make_ptr(TAG_BOX, fb));
        }
        return host_invoke_method_fallback(args[0], "get_field", args, nargs, dst, nret);
      }
      case NF_MD_CALL: {
        if (nargs >= 2 && is_box(args[0]) && as_box(args[0])->kind == BOX_METHOD) {
          auto mh = (REFrameworkMethodHandle)as_box(args[0])->def.ptr;
          RFMethodEntry* e = get_or_build_method_entry(mh);
          void* self = nullptr;
          bool self_ok = false;
          if (is_obj(args[1])) {
            self = as_obj(args[1]);
            self_ok = (RFBridge::safe_get_td(self) != nullptr);
          } else if (args[1] == V_NIL && e && e->is_static) {
            self = nullptr;
            self_ok = true;
          }
          if (e && self_ok) {
            Val rv = V_NIL;
            if (rf_try_invoke_method(e, self, args + 2, nargs - 2, rv)) {
              if (err) return 0;
              return ret1(rv);
            }
            return host_invoke_method_fallback(args[0], "call", args, nargs, dst, nret,
              (e->fast_ok && e->ret_kind == RFBridge::RFK_VOID && !e->void_learned && (nargs - 2) == (int)e->nparams) ? e : nullptr);
          }
        }
        return host_invoke_method_fallback(args[0], "call", args, nargs, dst, nret);
      }
      case NF_MD_NAME: {
        if (nargs >= 1 && is_box(args[0]) && as_box(args[0])->kind == BOX_METHOD && RFBridge::g_sdk && RFBridge::g_sdk->method) {
          const char* s = RFBridge::g_sdk->method->get_name((REFrameworkMethodHandle)as_box(args[0])->def.ptr);
          if (s) return ret1(make_str(s));
        }
        return host_invoke_method_fallback(args[0], "get_name", args, nargs, dst, nret);
      }
      case NF_MD_STATIC: {
        if (nargs >= 1 && is_box(args[0]) && as_box(args[0])->kind == BOX_METHOD && RFBridge::g_sdk && RFBridge::g_sdk->method) {
          return ret1(RFBridge::g_sdk->method->is_static((REFrameworkMethodHandle)as_box(args[0])->def.ptr) ? V_TRUE : V_FALSE);
        }
        return host_invoke_method_fallback(args[0], "is_static", args, nargs, dst, nret);
      }
      case NF_MD_NP: {
        if (nargs >= 1 && is_box(args[0]) && as_box(args[0])->kind == BOX_METHOD && RFBridge::g_sdk && RFBridge::g_sdk->method) {
          return ret1(make_int((int64_t)RFBridge::g_sdk->method->get_num_params((REFrameworkMethodHandle)as_box(args[0])->def.ptr)));
        }
        return host_invoke_method_fallback(args[0], "get_num_params", args, nargs, dst, nret);
      }
      case NF_FD_NAME: {
        if (nargs >= 1 && is_box(args[0]) && as_box(args[0])->kind == BOX_FIELD && RFBridge::g_sdk && RFBridge::g_sdk->field) {
          const char* s = RFBridge::g_sdk->field->get_name((REFrameworkFieldHandle)as_box(args[0])->def.ptr);
          if (s) return ret1(make_str(s));
        }
        return host_invoke_method_fallback(args[0], "get_name", args, nargs, dst, nret);
      }
      case NF_FD_DATA: {
        if (nargs >= 2 && is_box(args[0]) && as_box(args[0])->kind == BOX_FIELD) {
          void* o = is_obj(args[1]) ? as_obj(args[1]) : nullptr; // no object: static or enum field, REFramework itself must answer
          if (o && RFBridge::safe_get_td(o) != nullptr) {
            auto fh = (REFrameworkFieldHandle)as_box(args[0])->def.ptr;
            RFFieldEntry* fe = get_or_build_field_entry(fh);
            if (fe && fe->fast_ok) {
              alignas(16) uint8_t fbuf[16];
              if (RFBridge::safe_read_field(fe->h, o, fe->kind, fbuf)) {
                rf.n_fast_fields++;
                return ret1(rf_val_from_bytes(fe->kind, fbuf, false));
              }
            }
          }
        }
        return host_invoke_method_fallback(args[0], "get_data", args, nargs, dst, nret);
      }
      default: return ret0();
    }
  }

  int resume_coroutine(Thread* co, Val* args, int nargs, Val* dst, int nret, bool is_wrap) {
    if (co == cur_thread || co->status == TH_NORMAL) {
      if (is_wrap) { raise("cannot resume non-suspended coroutine"); return 0; }
      if (nret == 0) return 0;
      dst[0] = V_FALSE;
      if (nret < 0 || nret >= 2) dst[1] = make_str("cannot resume non-suspended coroutine");
      for (int i = 2; i < nret; i++) dst[i] = V_NIL;
      return nret < 0 ? 2 : nret;
    }
    if (co->status == TH_DEAD) {
      if (is_wrap) { raise("cannot resume dead coroutine"); return 0; }
      if (nret == 0) return 0;
      dst[0] = V_FALSE;
      if (nret < 0 || nret >= 2) dst[1] = make_str("cannot resume dead coroutine");
      for (int i = 2; i < nret; i++) dst[i] = V_NIL;
      return nret < 0 ? 2 : nret;
    }
    if (call_depth >= 150) {
      if (is_wrap) { raise("C stack overflow"); return 0; }
      if (nret == 0) return 0;
      dst[0] = V_FALSE;
      if (nret < 0 || nret >= 2) dst[1] = make_str("C stack overflow");
      for (int i = 2; i < nret; i++) dst[i] = V_NIL;
      return nret < 0 ? 2 : nret;
    }
    // Copy args before switching stack (since args lives on caller's stack!)
    Val abuf[16];
    Val* a_copy = (nargs <= 16) ? abuf : (Val*)malloc(nargs * sizeof(Val));
    for (int i = 0; i < nargs; i++) a_copy[i] = args[i];

    Thread* caller = cur_thread;
    save_thread(caller); caller->status = TH_NORMAL;
    load_thread(co); co->status = TH_RUNNING; cur_thread = co;
    bool prev_err = err; Val prev_ev = err_val;
    err = false; err_val = V_NIL;
    yielding = false; yield_buf.clear();

    size_t rb_save = ret_buf_top;
    Val* rbuf = ret_buf + rb_save;
    if (rb_save + 1024 < RET_BUF_CAP) ret_buf_top = rb_save + 1024;
    int got = 0;
    if (!co->started) {
      co->started = true;
      if (is_clos(co->entry_fn)) {
        got = exec_clos(as_clos(co->entry_fn), a_copy, nargs, rbuf, -1, false);
      } else {
        got = call_val(co->entry_fn, a_copy, nargs, rbuf, -1, nullptr);
      }
    } else {
      got = exec_clos(nullptr, a_copy, nargs, rbuf, -1, true);
    }
    if (a_copy != abuf) free(a_copy);

    bool did_yield = yielding; yielding = false;
    bool did_err = err; Val ev = err_val;
    err = prev_err; err_val = prev_ev;
    if (did_yield) {
      co->status = TH_SUSPENDED;
      save_thread(co);
    } else if (did_err) {
      close_upvs(co->stack, true);
      if (err) { ev = err_val; err = prev_err; err_val = prev_ev; }
      co->frames.clear(); co->top = co->stack; co->varg_top = 0;
      co->status = TH_DEAD; co->had_err = true; co->err_obj = ev;
      save_thread(co);
      recycle_thread_stack(co);
    } else {
      if (co->open_upvs) close_upvs(co->stack, false);
      co->frames.clear(); co->top = co->stack; co->varg_top = 0;
      co->status = TH_DEAD;
      save_thread(co);
      recycle_thread_stack(co);
    }
    load_thread(caller); caller->status = TH_RUNNING; cur_thread = caller;

    if (did_err) {
      ret_buf_top = rb_save;
      if (is_wrap) { raise_val(ev); return 0; }
      if (nret == 0) return 0;
      dst[0] = V_FALSE;
      if (nret < 0 || nret >= 2) dst[1] = ev;
      for (int i = 2; i < nret; i++) dst[i] = V_NIL;
      return nret < 0 ? 2 : nret;
    }
    Val* src = did_yield ? yield_buf.data() : rbuf;
    int cnt = did_yield ? (int)yield_buf.size() : got;
    if (is_wrap) {
      if (nret == 0) { if (did_yield) yield_buf.clear(); ret_buf_top = rb_save; return 0; }
      if (nret < 0) { for (int i = 0; i < cnt; i++) dst[i] = src[i]; if (did_yield) yield_buf.clear(); ret_buf_top = rb_save; return cnt; }
      for (int i = 0; i < nret; i++) dst[i] = i < cnt ? src[i] : V_NIL;
      if (did_yield) yield_buf.clear();
      ret_buf_top = rb_save;
      return nret;
    }
    if (nret == 0) { if (did_yield) yield_buf.clear(); ret_buf_top = rb_save; return 0; }
    dst[0] = V_TRUE;
    if (nret < 0) { for (int i = 0; i < cnt; i++) dst[1 + i] = src[i]; if (did_yield) yield_buf.clear(); ret_buf_top = rb_save; return 1 + cnt; }
    for (int i = 1; i < nret; i++) dst[i] = (i - 1) < cnt ? src[i - 1] : V_NIL;
    if (did_yield) yield_buf.clear();
    ret_buf_top = rb_save;
    return nret;
  }

  // ---- Call any callable Val ----
  int call_val(Val fn, Val* args, int nargs, Val* dst, int nret, IC* ic, bool is_mm_call = false) {
    if (call_depth >= 150) { raise("C stack overflow"); return 0; }
    if (is_clos(fn)) {
      Clos* cl = as_clos(fn);
      bool allow_jit = (cur_thread == main_thread && call_depth < 120);
      if (allow_jit) {
        if (cl->p->jit_fn) return call_jit(cl, args, nargs, dst, nret);
        if (use_jit && call_depth <= 32 && ++cl->p->calls == 4) {
          bool go_t2 = (cl->p->tier == 1 && !getenv("NOT2"));
          if (go_t2) cl->p->tier = 2;
          cl->p->jit_fn = compile_jit(cl->p, go_t2, cl);
          if (cl->p->jit_fn) return call_jit(cl, args, nargs, dst, nret);
        }
      }
      call_depth++;
      int r = exec_clos(cl, args, nargs, dst, nret, false);
      call_depth--;
      return r;
    }
    if (is_cfn(fn)) {
      call_depth++;
      if (cur_thread) cur_thread->c_depth++;
      int r = call_native((NativeId)as_cfn(fn), args, nargs, dst, nret, ic);
      if (cur_thread) cur_thread->c_depth--;
      call_depth--;
      return r;
    }
    if (is_box(fn)) {
      Box* b = as_box(fn);
      if (b->kind == BOX_COWRAP) return resume_coroutine(b->co, args, nargs, dst, nret, true);
      if (b->kind == BOX_GMATCH) return call_native(NF_STR_GMATCH_ITER, &fn, 1, dst, nret, nullptr);
      if (b->kind == BOX_HOST) {
        call_depth++; if (cur_thread) cur_thread->c_depth++;
        int r = call_host_ref(b->host_ref, args, nargs, dst, nret, b->extra);
        if (cur_thread) cur_thread->c_depth--; call_depth--;
        return r;
      }
      if (b->kind == BOX_METHOD) {
        if (nargs >= 1) {
          auto mh = (REFrameworkMethodHandle)b->def.ptr;
          RFMethodEntry* e = get_or_build_method_entry(mh);
          void* self = nullptr;
          bool self_ok = false;
          if (is_obj(args[0])) {
            self = as_obj(args[0]);
            self_ok = (RFBridge::safe_get_td(self) != nullptr);
          } else if (args[0] == V_NIL && e && e->is_static) {
            self = nullptr;
            self_ok = true;
          }
          if (e && self_ok) {
            Val rv = V_NIL;
            if (rf_try_invoke_method(e, self, args + 1, nargs - 1, rv)) {
              if (err) return 0;
              if (nret == 0) return 0;
              dst[0] = rv;
              for (int i = 1; i < nret; i++) dst[i] = V_NIL;
              return nret < 0 ? 1 : nret;
            }
            return host_call_ud_fallback(fn, args, nargs, dst, nret,
              (e->fast_ok && e->ret_kind == RFBridge::RFK_VOID && !e->void_learned && (nargs - 1) == (int)e->nparams) ? e : nullptr);
          }
        }
        return host_call_ud_fallback(fn, args, nargs, dst, nret);
      }
    }
    Val mm = get_mm(fn, S_mm_call);
    if (mm != V_NIL) {
      std::vector<Val> buf;
      buf.reserve(nargs + 1);
      buf.push_back(fn);
      for (int i = 0; i < nargs; i++) buf.push_back(args[i]);
      call_depth++;
      int r = call_val(mm, buf.data(), (int)buf.size(), dst, nret, nullptr, true);
      call_depth--;
      return r;
    }
    int reg = -1;
    if (!is_mm_call) {
      Proto* ep = nullptr; int epc = -1;
      if (get_err_frame(1, ep, epc) && ep && epc >= 0 && (uint32_t)epc < ep->ncode) {
        uint32_t ei = ep->code[epc]; uint32_t eop = ei & 0x7f;
        if (eop == 68 || eop == 69 || eop == 76) reg = (int)((ei >> 7) & 0xff);
      }
    }
    raise_type_err("call", fn, reg);
    return 0;
  }

  // ---- Main Bytecode Interpreter (Flat/Heap Frame Stack + Coroutines + Computed Goto + Inline Hot Paths) ----
  int exec_clos(Clos* init_cl, Val* init_args, int init_nargs, Val* init_dst, int init_nret, bool resume_co = false) {
    static constexpr int MAX_FRAMES = 200000;
    Frame small_frames[SMALL_FRAMES];
    std::vector<Frame> heap_frames;
    int fp = 0;
    auto get_frame = [&](int idx) -> Frame& { return idx < SMALL_FRAMES ? small_frames[idx] : heap_frames[idx - SMALL_FRAMES]; };
    auto push_frame = [&](const Frame& fr) {
      if (fp < SMALL_FRAMES) small_frames[fp++] = fr;
      else {
        if ((int)heap_frames.size() <= fp - SMALL_FRAMES) heap_frames.resize(std::max<size_t>(256, heap_frames.size() * 2));
        heap_frames[fp - SMALL_FRAMES] = fr;
        fp++;
      }
    };

    Clos* cl = nullptr; Proto* p = nullptr;
    const uint32_t* code = nullptr; IC* ics = nullptr; const Val* K = nullptr; Upval** U = nullptr;
    Val* base = nullptr; Val* top_save = nullptr; Val* dst = nullptr; Val* cur_top = nullptr;
    int nret = 0, pcall_cr = 0, nvararg = 0;
    bool is_pcall = false, is_xpcall = false;
    Val xpcall_msgh = V_NIL;
    MMCont cur_mm_cont = MMC_NONE;
    uint8_t cur_mm_a = 0, cur_mm_k = 0;
    uint16_t cur_mm_concat_top = 0;
    uint32_t saved_varg_top = 0, varg_off = 0, pc = 0;
    int ret_got = 0;
    bool resuming_tail = false;
    uint32_t concat_a = 0, concat_top = 0;

    CallSeg seg{};
    seg.prev = cur_seg;
    seg.kind = SEG_EXEC;
    seg.small_frames = small_frames;
    seg.heap_frames = &heap_frames;
    seg.fp_ptr = &fp;
    struct SegGuard { CallSeg*& head; CallSeg* prev; ~SegGuard() { head = prev; } } _sg{cur_seg, cur_seg};
    cur_seg = &seg;

    if (resume_co) {
      auto& sf = cur_thread->frames;
      int nf = (int)sf.size();
      if (nf > 0) sf[0].dst = init_dst + (sf[0].is_pcall ? 1 : 0);
      for (int i = 0; i < nf - 1; i++) push_frame(sf[i]);
      Frame& fr = sf.back();
      cl = fr.cl; p = cl->p; code = fr.code; ics = fr.ics; K = fr.K; U = fr.U;
      base = fr.base; top_save = fr.top_save; dst = fr.dst; pc = fr.pc;
      varg_off = fr.varg_off; saved_varg_top = fr.saved_varg_top; nvararg = fr.nvararg;
      nret = fr.nret; pcall_cr = fr.pcall_cr; is_pcall = fr.is_pcall;
      is_xpcall = fr.is_xpcall; xpcall_msgh = fr.xpcall_msgh;
      cur_mm_cont = fr.mm_cont; cur_mm_a = fr.mm_a; cur_mm_k = fr.mm_k; cur_mm_concat_top = fr.mm_concat_top;
      sf.clear();
      top = base + p->maxstack;
      if (cur_thread->yield_is_tail) {
        if (nret < 0) { for (int i = 0; i < init_nargs; i++) dst[i] = init_args[i]; ret_got = init_nargs; }
        else { for (int i = 0; i < nret; i++) dst[i] = i < init_nargs ? init_args[i] : V_NIL; ret_got = nret; }
        resuming_tail = true;
      } else {
        int ya = cur_thread->yield_a, ycr = cur_thread->yield_cr;
        if (ycr < 0) {
          for (int i = 0; i < init_nargs; i++) base[ya + i] = init_args[i];
          cur_top = base + ya + init_nargs;
        } else {
          for (int i = 0; i < ycr; i++) base[ya + i] = i < init_nargs ? init_args[i] : V_NIL;
          cur_top = top;
        }
      }
    } else {
      cl = init_cl; p = cl->p;
      if (top + p->maxstack >= stack_lim) { raise("stack overflow"); return 0; }
      base = top; top_save = top; dst = init_dst;
      nret = init_nret; pcall_cr = 0; is_pcall = false; is_xpcall = false; xpcall_msgh = V_NIL;
      saved_varg_top = varg_top; varg_off = saved_varg_top; nvararg = 0;
      int np = p->numparams;
      int cn = init_nargs < np ? init_nargs : np;
      for (int i = 0; i < cn; i++) base[i] = init_args[i];
      for (int i = cn; i < np; i++) base[i] = V_NIL;
      if (p->flag && init_nargs > np) {
        nvararg = init_nargs - np;
        if (varg_off + (size_t)nvararg >= varg_cap) { nvararg = 0; raise("stack overflow"); return 0; }
        for (int i = 0; i < nvararg; i++) vargs[varg_off + i] = init_args[np + i];
        varg_top = varg_off + nvararg;
      }
      top = base + p->maxstack; cur_top = top;
      code = p->code; ics = p->ic; K = p->k; U = cl->upvs; pc = 0;
    }

    #define OP(x) ((x) & 0x7f)
    #define GA(x) (((x) >> 7) & 0xff)
    #define GK(x) (((x) >> 15) & 1)
    #define GB(x) (((x) >> 16) & 0xff)
    #define GC(x) (((x) >> 24) & 0xff)
    #define GBx(x) ((x) >> 15)
    #define GsBx(x) ((int32_t)((x) >> 15) - 65535)
    #define GsJ(x) ((int32_t)((x) >> 7) - 16777215)
    #define GsC(x) ((int32_t)GC(x) - 127)
    #define GsB(x) ((int32_t)GB(x) - 127)
    #define R(i) base[i]
    #define RK(inst, c) (GK(inst) ? K[c] : base[c])

    Val self_key = V_NIL;
    static const void* const dispatch[87] = {
      &&L_MOVE, &&L_LOADI, &&L_LOADF, &&L_LOADK, &&L_LOADKX, &&L_LOADFALSE, &&L_LFALSESKIP, &&L_LOADTRUE,
      &&L_LOADNIL, &&L_GETUPVAL, &&L_SETUPVAL, &&L_GETTABUP, &&L_GETTABLE, &&L_GETI, &&L_GETFIELD, &&L_SETTABUP,
      &&L_SETTABLE, &&L_SETI, &&L_SETFIELD, &&L_NEWTABLE, &&L_SELF, &&L_ADDI, &&L_ADDK, &&L_SUBK,
      &&L_MULK, &&L_MODK, &&L_POWK, &&L_DIVK, &&L_IDIVK, &&L_BANDK, &&L_BORK, &&L_BXORK,
      &&L_SHLI, &&L_SHRI, &&L_ADD, &&L_SUB, &&L_MUL, &&L_MOD, &&L_POW, &&L_DIV,
      &&L_IDIV, &&L_BAND, &&L_BOR, &&L_BXOR, &&L_SHL, &&L_SHR, &&L_MMBIN, &&L_MMBINI,
      &&L_MMBINK, &&L_UNM, &&L_BNOT, &&L_NOT, &&L_LEN, &&L_CONCAT, &&L_CLOSE, &&L_TBC,
      &&L_JMP, &&L_EQ, &&L_LT, &&L_LE, &&L_EQK, &&L_EQI, &&L_LTI, &&L_LEI,
      &&L_GTI, &&L_GEI, &&L_TEST, &&L_TESTSET, &&L_CALL, &&L_TAILCALL, &&L_RETURN, &&L_RETURN0,
      &&L_RETURN1, &&L_FORLOOP, &&L_FORPREP, &&L_TFORPREP, &&L_TFORCALL, &&L_TFORLOOP, &&L_SETLIST, &&L_CLOSURE,
      &&L_VARARG, &&L_VARARGPREP, &&L_EXTRAARG, &&L_GETVARG, &&L_ERRNNIL, &&L_BAD, &&L_SELFR
    };

    uint32_t inst;
    #define DISPATCH() do { inst = code[pc++]; goto *dispatch[OP(inst)]; } while(0)
    #define CHECK_ERR() do { if (__builtin_expect(err, 0)) goto L_ERR; } while(0)
    #define COND_JMP(cond) do { if ((cond) != (bool)GK(inst)) pc++; else { uint32_t _j = code[pc++]; pc += GsJ(_j); } DISPATCH(); } while(0)
    #define SYNC_TOP() do { seg.cur_cl = cl; seg.cur_p = p; seg.cur_pc = (int32_t)pc - 1; seg.cur_is_pcall = is_pcall; seg.cur_msgh = xpcall_msgh; top = (cur_top > base + p->maxstack) ? cur_top : (base + p->maxstack); } while(0)
    #define SYNC_TOP_MM() do { seg.cur_cl = cl; seg.cur_p = p; seg.cur_pc = (int32_t)pc - 2; seg.cur_is_pcall = is_pcall; seg.cur_msgh = xpcall_msgh; top = (cur_top > base + p->maxstack) ? cur_top : (base + p->maxstack); } while(0)
    #define SYNC_ERR_PC() do { seg.cur_cl = cl; seg.cur_p = p; seg.cur_pc = (int32_t)pc - 1; seg.cur_is_pcall = is_pcall; seg.cur_msgh = xpcall_msgh; } while(0)
    #define PUSH_MM_CLOS(mm_cl_, dst_ptr_, ret_cnt_, args_ptr_, nargs_val_, cont_, ma_, mk_, mct_) do { \
      Clos* _mcl = (mm_cl_); Proto* _mp = _mcl->p; \
      Val* _nb = ((dst_ptr_) == top) ? (top + 1) : top; \
      if (__builtin_expect(fp >= MAX_FRAMES - 1 || _nb + _mp->maxstack + (nargs_val_) >= stack_lim, 0)) { SYNC_ERR_PC(); raise("stack overflow"); goto L_ERR; } \
      push_frame({cl, code, ics, K, U, base, top_save, dst, pc, varg_off, saved_varg_top, nvararg, nret, pcall_cr, is_pcall, is_xpcall, xpcall_msgh, cur_mm_cont, cur_mm_a, cur_mm_k, cur_mm_concat_top}); \
      int _na = (nargs_val_), _np = _mp->numparams; \
      saved_varg_top = varg_top; varg_off = saved_varg_top; nvararg = 0; \
      for (int _i = 0; _i < _na; _i++) _nb[_i] = (args_ptr_)[_i]; \
      if (_mp->flag && _na > _np) { \
        nvararg = _na - _np; \
        if (__builtin_expect(varg_off + (uint32_t)nvararg >= varg_cap, 0)) { SYNC_ERR_PC(); raise("stack overflow"); goto L_ERR; } \
        for (int _i = 0; _i < nvararg; _i++) vargs[varg_off + _i] = _nb[_np + _i]; \
        varg_top = varg_off + nvararg; \
      } \
      for (int _i = _na; _i < _np; _i++) _nb[_i] = V_NIL; \
      cl = _mcl; p = _mp; code = p->code; ics = p->ic; K = p->k; U = cl->upvs; \
      dst = (dst_ptr_); base = _nb; top_save = top; \
      nret = (ret_cnt_); pcall_cr = 0; is_pcall = false; is_xpcall = false; xpcall_msgh = V_NIL; \
      cur_mm_cont = (cont_); cur_mm_a = (uint8_t)(ma_); cur_mm_k = (uint8_t)(mk_); cur_mm_concat_top = (uint16_t)(mct_); \
      pc = 0; top = base + p->maxstack; cur_top = top; \
      DISPATCH(); \
    } while(0)
    #define TRY_MM_INDEX(obj_, key_, dreg_) do { \
      if (cur_thread != main_thread) { \
        Val _mo; Clos* _mm = nullptr; \
        if (resolve_index_clos_mm((obj_), (key_), _mo, _mm)) { \
          Val _ma[2] = {_mo, (key_)}; \
          PUSH_MM_CLOS(_mm, &R(dreg_), 1, _ma, 2, MMC_NONE, 0, 0, 0); \
        } \
      } \
    } while(0)
    #define TRY_MM_NEWINDEX(obj_, key_, val_) do { \
      if (cur_thread != main_thread) { \
        Val _mo; Clos* _mm = nullptr; \
        if (resolve_newindex_clos_mm((obj_), (key_), _mo, _mm)) { \
          Val _ma[3] = {_mo, (key_), (val_)}; \
          PUSH_MM_CLOS(_mm, nullptr, 0, _ma, 3, MMC_NONE, 0, 0, 0); \
        } \
      } \
    } while(0)
    #define TRY_MM_ARITH(mop_, va_, vb_, dreg_) do { \
      if (cur_thread != main_thread) { \
        Val _oa, _ob; Clos* _mm = find_arith_clos_mm((mop_), (va_), (vb_), _oa, _ob); \
        if (_mm) { Val _ma[2] = {_oa, _ob}; PUSH_MM_CLOS(_mm, &R(dreg_), 1, _ma, 2, MMC_NONE, 0, 0, 0); } \
      } \
    } while(0)

    if (resuming_tail) goto L_RET_DONE;
    DISPATCH();

    L_MOVE: R(GA(inst)) = R(GB(inst)); DISPATCH();
    L_LOADI: R(GA(inst)) = make_int(GsBx(inst)); DISPATCH();
    L_LOADF: R(GA(inst)) = make_flt((double)GsBx(inst)); DISPATCH();
    L_LOADK: R(GA(inst)) = K[GBx(inst)]; DISPATCH();
    L_LOADKX: { uint32_t ax = code[pc++] >> 7; R(GA(inst)) = K[ax]; DISPATCH(); }
    L_LOADFALSE: R(GA(inst)) = V_FALSE; DISPATCH();
    L_LFALSESKIP: R(GA(inst)) = V_FALSE; pc++; DISPATCH();
    L_LOADTRUE: R(GA(inst)) = V_TRUE; DISPATCH();
    L_LOADNIL: { uint32_t a = GA(inst), b = GB(inst); for (uint32_t i = 0; i <= b; i++) R(a + i) = V_NIL; DISPATCH(); }
    L_GETUPVAL: R(GA(inst)) = *U[GB(inst)]->loc; DISPATCH();
    L_SETUPVAL: { Upval* u = U[GB(inst)]; Val v = R(GA(inst)); *u->loc = v; wb_val(u, v); DISPATCH(); }
    L_GETTABUP: {
      Val uv = *U[GB(inst)]->loc, key = K[GC(inst)];
      IC& ic = ics[pc - 1];
      if (__builtin_expect(is_tab(uv), 1)) {
        Tab* t = as_tab(uv);
        if (__builtin_expect(ic.slot < t->hcap && t->entries[ic.slot].key == key, 1)) {
          Val v = t->entries[ic.slot].val;
          if (__builtin_expect(v != V_NIL, 1)) { R(GA(inst)) = v; DISPATCH(); }
        }
        if (__builtin_expect(t->is_env, 1)) {
          Val hv;
          if (read_host_g_ic(&ic, hv)) { R(GA(inst)) = hv; DISPATCH(); }
        }
      }
      SYNC_TOP(); TRY_MM_INDEX(uv, key, GA(inst)); R(GA(inst)) = get_prop(uv, key, &ic); CHECK_ERR(); DISPATCH();
    }
    L_GETTABLE: {
      Val tv = R(GB(inst)), kv = R(GC(inst));
      if (__builtin_expect(is_tab(tv), 1)) {
        Tab* t = as_tab(tv);
        if (is_int48(kv)) {
          int64_t idx = as_int48(kv);
          if ((uint64_t)(idx - 1) < (uint64_t)t->acap) {
            Val v = t->arr[idx - 1];
            if (v != V_NIL || !t->mt) { R(GA(inst)) = v; DISPATCH(); }
          }
        }
      }
      SYNC_TOP(); TRY_MM_INDEX(tv, kv, GA(inst)); R(GA(inst)) = get_prop(tv, kv); CHECK_ERR(); DISPATCH();
    }
    L_GETI: {
      Val tv = R(GB(inst)); uint32_t ci = GC(inst);
      if (__builtin_expect(is_tab(tv), 1)) {
        Tab* t = as_tab(tv);
        if ((uint64_t)(ci - 1) < (uint64_t)t->acap) {
          Val v = t->arr[ci - 1];
          if (v != V_NIL || !t->mt) { R(GA(inst)) = v; DISPATCH(); }
        }
      }
      SYNC_TOP(); { Val _ki = make_int(ci); TRY_MM_INDEX(tv, _ki, GA(inst)); R(GA(inst)) = get_prop(tv, _ki); } CHECK_ERR(); DISPATCH();
    }
    L_GETFIELD: {
      Val tv = R(GB(inst)), key = K[GC(inst)];
      IC& ic = ics[pc - 1];
      if (__builtin_expect(is_tab(tv), 1)) {
        if (ic.ret_k == 0) ic.ret_k = 0xFC; else if (ic.ret_k == 0xFD) ic.ret_k = 0xFE;
        Tab* t = as_tab(tv);
        if (__builtin_expect(ic.slot < t->hcap && t->entries[ic.slot].key == key, 1)) {
          Val v = t->entries[ic.slot].val;
          if (__builtin_expect(v != V_NIL, 1)) { R(GA(inst)) = v; DISPATCH(); }
        }
        if (__builtin_expect(t->host_ptr != nullptr && ic.hg_key != nullptr, 0)) {
          Table* h = (Table*)t->host_ptr;
          if (__builtin_expect(!h->metatable && ic.slot < (1u << h->lsizenode), 1)) {
            Node* n = &h->node[ic.slot];
            if (__builtin_expect(keyisshrstr(n) && keystrval(n) == ic.hg_key, 1)) {
              Val hv;
              if (decode_host_tval_fast(&n->i_val, hv)) { R(GA(inst)) = hv; DISPATCH(); }
            }
          }
        }
        if (__builtin_expect(t->host_ref != 0 && cur_thread == main_thread && is_str(key) && pc < p->ncode && OP(code[pc]) == 68 && GA(code[pc]) == GA(inst), 0)) {
          uint32_t ci_ = code[pc++];
          uint32_t a_ = GA(ci_), b_ = GB(ci_), c_ = GC(ci_);
          int ca_ = (b_ == 0) ? (int)(cur_top - (base + a_ + 1)) : (int)(b_ - 1);
          int cr_ = (int)c_ - 1;
          SYNC_ERR_PC();
          top = base + a_ + 1 + ca_;
          int got_ = call_host_field(t->host_ref, as_str(key), &R(a_ + 1), ca_, &R(a_), cr_);
          top = base + p->maxstack;
          CHECK_ERR();
          cur_top = (cr_ < 0) ? (base + a_ + got_) : top;
          DISPATCH();
        }
      } else if (__builtin_expect(is_box(tv), 1)) {
        Box* b = as_box(tv);
        Str* s = as_str(key);
        if (b->kind == BOX_VEC3) {
          const float* fv = box_floats(b);
          if (s == S_x) { if (ic.ret_k == 0) ic.ret_k = 0xFD; else if (ic.ret_k != 0xFD) ic.ret_k = 0xFE; R(GA(inst)) = make_flt(fv[0]); DISPATCH(); }
          if (s == S_y) { if (ic.ret_k == 0) ic.ret_k = 0xFD; else if (ic.ret_k != 0xFD) ic.ret_k = 0xFE; R(GA(inst)) = make_flt(fv[1]); DISPATCH(); }
          if (s == S_z) { if (ic.ret_k == 0) ic.ret_k = 0xFD; else if (ic.ret_k != 0xFD) ic.ret_k = 0xFE; R(GA(inst)) = make_flt(fv[2]); DISPATCH(); }
        } else if (b->kind == BOX_QUAT) {
          const float* fv = box_floats(b);
          if (s == S_w) { if (ic.ret_k == 0) ic.ret_k = 0xFD; else if (ic.ret_k != 0xFD) ic.ret_k = 0xFE; R(GA(inst)) = make_flt(fv[rf.q_off[0]]); DISPATCH(); }
          if (s == S_x) { if (ic.ret_k == 0) ic.ret_k = 0xFD; else if (ic.ret_k != 0xFD) ic.ret_k = 0xFE; R(GA(inst)) = make_flt(fv[rf.q_off[1]]); DISPATCH(); }
          if (s == S_y) { if (ic.ret_k == 0) ic.ret_k = 0xFD; else if (ic.ret_k != 0xFD) ic.ret_k = 0xFE; R(GA(inst)) = make_flt(fv[rf.q_off[2]]); DISPATCH(); }
          if (s == S_z) { if (ic.ret_k == 0) ic.ret_k = 0xFD; else if (ic.ret_k != 0xFD) ic.ret_k = 0xFE; R(GA(inst)) = make_flt(fv[rf.q_off[3]]); DISPATCH(); }
        } else if (b->kind == BOX_HOST && is_str(key) && pc < p->ncode && OP(code[pc]) == 68 && GA(code[pc]) == GA(inst)) {
          uint32_t ci_ = code[pc++];
          uint32_t a_ = GA(ci_), b_ = GB(ci_), c_ = GC(ci_);
          int ca_ = (b_ == 0) ? (int)(cur_top - (base + a_ + 1)) : (int)(b_ - 1);
          int cr_ = (int)c_ - 1;
          SYNC_ERR_PC();
          top = base + a_ + 1 + ca_;
          int got_ = call_host_field(b->host_ref, as_str(key), &R(a_ + 1), ca_, &R(a_), cr_);
          top = base + p->maxstack;
          CHECK_ERR();
          cur_top = (cr_ < 0) ? (base + a_ + got_) : top;
          DISPATCH();
        } else if (b->kind == BOX_VEC4) {
          const float* fv = box_floats(b);
          if (s == S_x) { if (ic.ret_k == 0) ic.ret_k = 0xFD; else if (ic.ret_k != 0xFD) ic.ret_k = 0xFE; R(GA(inst)) = make_flt(fv[0]); DISPATCH(); }
          if (s == S_y) { if (ic.ret_k == 0) ic.ret_k = 0xFD; else if (ic.ret_k != 0xFD) ic.ret_k = 0xFE; R(GA(inst)) = make_flt(fv[1]); DISPATCH(); }
          if (s == S_z) { if (ic.ret_k == 0) ic.ret_k = 0xFD; else if (ic.ret_k != 0xFD) ic.ret_k = 0xFE; R(GA(inst)) = make_flt(fv[2]); DISPATCH(); }
          if (s == S_w) { if (ic.ret_k == 0) ic.ret_k = 0xFD; else if (ic.ret_k != 0xFD) ic.ret_k = 0xFE; R(GA(inst)) = make_flt(fv[3]); DISPATCH(); }
        }
      }
      SYNC_TOP(); TRY_MM_INDEX(tv, key, GA(inst)); R(GA(inst)) = get_prop(tv, key, &ic); CHECK_ERR(); DISPATCH();
    }
    L_SETTABUP: {
      Val uv = *U[GA(inst)]->loc, key = K[GB(inst)], val = RK(inst, GC(inst));
      if (__builtin_expect(is_tab(uv) && as_tab(uv)->is_env, 1)) {
        if (write_host_g_ic(&ics[pc - 1], val)) DISPATCH();
      }
      SYNC_TOP(); TRY_MM_NEWINDEX(uv, key, val); set_prop(uv, key, val, &ics[pc - 1]); CHECK_ERR(); DISPATCH();
    }
    L_SETTABLE: {
      Val tv = R(GA(inst)), kv = R(GB(inst)), val = RK(inst, GC(inst));
      if (__builtin_expect(is_tab(tv) && !as_tab(tv)->mt && !as_tab(tv)->is_env, 1)) {
        if (__builtin_expect(kv == V_NIL || is_flt(kv), 0)) SYNC_ERR_PC();
        tab_rawset(as_tab(tv), kv, val); CHECK_ERR(); DISPATCH();
      }
      SYNC_TOP(); TRY_MM_NEWINDEX(tv, kv, val); set_prop(tv, kv, val); CHECK_ERR(); DISPATCH();
    }
    L_SETI: {
      Val tv = R(GA(inst)), val = RK(inst, GC(inst)); uint32_t bi = GB(inst);
      if (__builtin_expect(is_tab(tv) && !as_tab(tv)->mt && !as_tab(tv)->is_env, 1)) {
        tab_set_int(as_tab(tv), bi, val); DISPATCH();
      }
      SYNC_TOP(); { Val _ki = make_int(bi); TRY_MM_NEWINDEX(tv, _ki, val); set_prop(tv, _ki, val); } CHECK_ERR(); DISPATCH();
    }
    L_SETFIELD: {
      Val tv = R(GA(inst)), key = K[GB(inst)], val = RK(inst, GC(inst));
      IC& ic = ics[pc - 1];
      if (__builtin_expect(is_tab(tv) && !as_tab(tv)->mt && !as_tab(tv)->is_env, 1)) {
        Tab* t = as_tab(tv);
        if (__builtin_expect(ic.slot < t->hcap && t->entries[ic.slot].key == key, 1)) {
          if (t->entries[ic.slot].val != val) { t->entries[ic.slot].val = val; tab_bump_ver_str(t, key); }
          wb_val(t, val); DISPATCH();
        }
        uint32_t sl = 0; tab_set_str(t, key, val, &sl); ic.slot = sl; DISPATCH();
      }
      SYNC_TOP(); TRY_MM_NEWINDEX(tv, key, val); set_prop(tv, key, val, &ic); CHECK_ERR(); DISPATCH();
    }
    L_NEWTABLE: {
      // Lua 5.4.3 iABC NEWTABLE (+ EXTRAARG=82)
      uint32_t vb = GB(inst), vc = GC(inst);
      uint32_t ex = code[pc++]; // always EXTRAARG (82)
      if (GK(inst)) vc += (ex >> 7) * 256u;
      uint32_t hcap = vb ? (1u << (vb - 1)) : 0;
      Tab* nt_ = alloc_tab(vc, hcap); if (vc > 8) tab_exact_arr(nt_, vc);
      R(GA(inst)) = make_ptr(TAG_TAB, nt_);
      DISPATCH();
    }
    L_SELFR: self_key = R(GC(inst)); goto self_do;
    L_SELF: self_key = K[GC(inst)];
    self_do: {
      uint32_t a = GA(inst);
      Val obj = R(GB(inst)), key = self_key;
      R(a + 1) = obj;
      IC& ic = ics[pc - 1];
      if (__builtin_expect(is_obj(obj), 1)) {
        Str* s = as_str(key);
        if (s == S_call) { R(a) = make_cfn(NF_OBJ_CALL); DISPATCH(); }
        if (s == S_get_field) { R(a) = make_cfn(NF_OBJ_FIELD); DISPATCH(); }
        if (s == S_get_address) { R(a) = make_cfn(NF_OBJ_ADDR); DISPATCH(); }
        if (s == S_get_type_definition) { R(a) = make_cfn(NF_OBJ_TD); DISPATCH(); }
        SYNC_TOP(); R(a) = get_prop(obj, key, &ic); CHECK_ERR(); DISPATCH();
      }
      SYNC_TOP(); TRY_MM_INDEX(obj, key, a); R(a) = get_prop(obj, key, &ic); CHECK_ERR(); DISPATCH();
    }
    L_ADDI: {
      Val vb = R(GB(inst)); int32_t sc = GsC(inst);
      uint32_t mm_i = code[pc++];
      if (is_int48(vb)) R(GA(inst)) = make_int(as_int48(vb) + sc);
      else if (is_flt(vb)) R(GA(inst)) = make_flt(as_flt(vb) + (double)sc);
      else {
        SYNC_TOP_MM();
        bool is_sub = (GC(mm_i) == 7);
        uint32_t mop = (is_sub ? 23u : 21u) | (GK(mm_i) ? 0x100u : 0u);
        int32_t mimm = is_sub ? GsB(mm_i) : sc;
        Val _mi = make_int(mimm);
        TRY_MM_ARITH(mop, vb, _mi, GA(inst));
        R(GA(inst)) = arith_op(mop, vb, _mi);
        CHECK_ERR();
      }
      DISPATCH();
    }
    L_ADDK: {
      Val vb = R(GB(inst)), kc = K[GC(inst)]; uint32_t mm_i = code[pc++];
      if (is_int48(vb) && is_int48(kc)) R(GA(inst)) = make_int(as_int48(vb) + as_int48(kc));
      else if (is_flt(vb) && is_flt(kc)) R(GA(inst)) = make_flt(as_flt(vb) + as_flt(kc));
      else { SYNC_TOP_MM(); uint32_t _mop = 22 | (GK(mm_i) ? 0x100 : 0); TRY_MM_ARITH(_mop, vb, kc, GA(inst)); R(GA(inst)) = arith_op(_mop, vb, kc); CHECK_ERR(); }
      DISPATCH();
    }
    L_SUBK: {
      Val vb = R(GB(inst)), kc = K[GC(inst)]; uint32_t mm_i = code[pc++];
      if (is_int48(vb) && is_int48(kc)) R(GA(inst)) = make_int(as_int48(vb) - as_int48(kc));
      else if (is_flt(vb) && is_flt(kc)) R(GA(inst)) = make_flt(as_flt(vb) - as_flt(kc));
      else { SYNC_TOP_MM(); uint32_t _mop = 23 | (GK(mm_i) ? 0x100 : 0); TRY_MM_ARITH(_mop, vb, kc, GA(inst)); R(GA(inst)) = arith_op(_mop, vb, kc); CHECK_ERR(); }
      DISPATCH();
    }
    L_MULK: {
      Val vb = R(GB(inst)), kc = K[GC(inst)]; uint32_t mm_i = code[pc++];
      if (is_int48(vb) && is_int48(kc)) R(GA(inst)) = make_int(as_int48(vb) * as_int48(kc));
      else if (is_flt(vb) && is_flt(kc)) R(GA(inst)) = make_flt(as_flt(vb) * as_flt(kc));
      else { SYNC_TOP_MM(); uint32_t _mop = 24 | (GK(mm_i) ? 0x100 : 0); TRY_MM_ARITH(_mop, vb, kc, GA(inst)); R(GA(inst)) = arith_op(_mop, vb, kc); CHECK_ERR(); }
      DISPATCH();
    }
    L_MODK: {
      uint32_t mm_i = code[pc++]; uint32_t _mop = 25 | (GK(mm_i) ? 0x100 : 0);
      SYNC_TOP_MM(); TRY_MM_ARITH(_mop, R(GB(inst)), K[GC(inst)], GA(inst)); R(GA(inst)) = arith_op(_mop, R(GB(inst)), K[GC(inst)]); CHECK_ERR(); DISPATCH();
    }
    L_POWK: {
      Val vb = R(GB(inst)), kc = K[GC(inst)]; uint32_t mm_i = code[pc++]; uint32_t _mop = 26 | (GK(mm_i) ? 0x100 : 0);
      if (is_flt(vb) && is_flt(kc) && as_flt(kc) == 2.0) { double d = as_flt(vb); R(GA(inst)) = make_flt(d * d); }
      else { SYNC_TOP_MM(); TRY_MM_ARITH(_mop, vb, kc, GA(inst)); R(GA(inst)) = arith_op(_mop, vb, kc); CHECK_ERR(); }
      DISPATCH();
    }
    L_DIVK: {
      Val vb = R(GB(inst)), kc = K[GC(inst)]; uint32_t mm_i = code[pc++]; uint32_t _mop = 27 | (GK(mm_i) ? 0x100 : 0);
      if (is_flt(vb) && is_flt(kc)) R(GA(inst)) = make_flt(as_flt(vb) / as_flt(kc));
      else { SYNC_TOP_MM(); TRY_MM_ARITH(_mop, vb, kc, GA(inst)); R(GA(inst)) = arith_op(_mop, vb, kc); CHECK_ERR(); }
      DISPATCH();
    }
    L_IDIVK: {
      uint32_t mm_i = code[pc++]; uint32_t _mop = 28 | (GK(mm_i) ? 0x100 : 0);
      SYNC_TOP_MM(); TRY_MM_ARITH(_mop, R(GB(inst)), K[GC(inst)], GA(inst)); R(GA(inst)) = arith_op(_mop, R(GB(inst)), K[GC(inst)]); CHECK_ERR(); DISPATCH();
    }
    L_BANDK: { uint32_t mm_i = code[pc++]; uint32_t _mop = 29 | (GK(mm_i) ? 0x100 : 0); SYNC_TOP_MM(); TRY_MM_ARITH(_mop, R(GB(inst)), K[GC(inst)], GA(inst)); R(GA(inst)) = arith_op(_mop, R(GB(inst)), K[GC(inst)]); CHECK_ERR(); DISPATCH(); }
    L_BORK:  { uint32_t mm_i = code[pc++]; uint32_t _mop = 30 | (GK(mm_i) ? 0x100 : 0); SYNC_TOP_MM(); TRY_MM_ARITH(_mop, R(GB(inst)), K[GC(inst)], GA(inst)); R(GA(inst)) = arith_op(_mop, R(GB(inst)), K[GC(inst)]); CHECK_ERR(); DISPATCH(); }
    L_BXORK: { uint32_t mm_i = code[pc++]; uint32_t _mop = 31 | (GK(mm_i) ? 0x100 : 0); SYNC_TOP_MM(); TRY_MM_ARITH(_mop, R(GB(inst)), K[GC(inst)], GA(inst)); R(GA(inst)) = arith_op(_mop, R(GB(inst)), K[GC(inst)]); CHECK_ERR(); DISPATCH(); }
    L_SHLI:  { pc++; Val _ci = make_int(GsC(inst)); SYNC_TOP_MM(); TRY_MM_ARITH(32, _ci, R(GB(inst)), GA(inst)); R(GA(inst)) = arith_op(32, _ci, R(GB(inst))); CHECK_ERR(); DISPATCH(); }
    L_SHRI:  {
      uint32_t mm_i = code[pc++];
      SYNC_TOP_MM();
      if (GC(mm_i) == 16 || GC(mm_i) == 19) { uint32_t _mop = 44 | (GK(mm_i) ? 0x100 : 0); Val _ci = make_int(-GsC(inst)); TRY_MM_ARITH(_mop, R(GB(inst)), _ci, GA(inst)); R(GA(inst)) = arith_op(_mop, R(GB(inst)), _ci); }
      else { uint32_t _mop = 33 | (GK(mm_i) ? 0x100 : 0); Val _ci = make_int(GsC(inst)); TRY_MM_ARITH(_mop, R(GB(inst)), _ci, GA(inst)); R(GA(inst)) = arith_op(_mop, R(GB(inst)), _ci); }
      CHECK_ERR(); DISPATCH();
    }
    L_ADD: {
      Val vb = R(GB(inst)), vc = R(GC(inst)); pc++;
      if (is_flt(vb) && is_flt(vc)) R(GA(inst)) = make_flt(as_flt(vb) + as_flt(vc));
      else if (is_int48(vb) && is_int48(vc)) R(GA(inst)) = make_int(as_int48(vb) + as_int48(vc));
      else { SYNC_TOP_MM(); TRY_MM_ARITH(34, vb, vc, GA(inst)); R(GA(inst)) = arith_op(34, vb, vc); CHECK_ERR(); }
      DISPATCH();
    }
    L_SUB: {
      Val vb = R(GB(inst)), vc = R(GC(inst)); pc++;
      if (is_flt(vb) && is_flt(vc)) R(GA(inst)) = make_flt(as_flt(vb) - as_flt(vc));
      else if (is_int48(vb) && is_int48(vc)) R(GA(inst)) = make_int(as_int48(vb) - as_int48(vc));
      else { SYNC_TOP_MM(); TRY_MM_ARITH(35, vb, vc, GA(inst)); R(GA(inst)) = arith_op(35, vb, vc); CHECK_ERR(); }
      DISPATCH();
    }
    L_MUL: {
      Val vb = R(GB(inst)), vc = R(GC(inst)); pc++;
      if (is_flt(vb) && is_flt(vc)) R(GA(inst)) = make_flt(as_flt(vb) * as_flt(vc));
      else if (is_int48(vb) && is_int48(vc)) R(GA(inst)) = make_int(as_int48(vb) * as_int48(vc));
      else { SYNC_TOP_MM(); TRY_MM_ARITH(36, vb, vc, GA(inst)); R(GA(inst)) = arith_op(36, vb, vc); CHECK_ERR(); }
      DISPATCH();
    }
    L_MOD:  { pc++; SYNC_TOP_MM(); TRY_MM_ARITH(37, R(GB(inst)), R(GC(inst)), GA(inst)); R(GA(inst)) = arith_op(37, R(GB(inst)), R(GC(inst))); CHECK_ERR(); DISPATCH(); }
    L_POW:  { pc++; SYNC_TOP_MM(); TRY_MM_ARITH(38, R(GB(inst)), R(GC(inst)), GA(inst)); R(GA(inst)) = arith_op(38, R(GB(inst)), R(GC(inst))); CHECK_ERR(); DISPATCH(); }
    L_DIV: {
      Val vb = R(GB(inst)), vc = R(GC(inst)); pc++;
      if (is_flt(vb) && is_flt(vc)) R(GA(inst)) = make_flt(as_flt(vb) / as_flt(vc));
      else { SYNC_TOP_MM(); TRY_MM_ARITH(39, vb, vc, GA(inst)); R(GA(inst)) = arith_op(39, vb, vc); CHECK_ERR(); }
      DISPATCH();
    }
    L_IDIV: { pc++; SYNC_TOP_MM(); TRY_MM_ARITH(40, R(GB(inst)), R(GC(inst)), GA(inst)); R(GA(inst)) = arith_op(40, R(GB(inst)), R(GC(inst))); CHECK_ERR(); DISPATCH(); }
    L_BAND: { pc++; SYNC_TOP_MM(); TRY_MM_ARITH(41, R(GB(inst)), R(GC(inst)), GA(inst)); R(GA(inst)) = arith_op(41, R(GB(inst)), R(GC(inst))); CHECK_ERR(); DISPATCH(); }
    L_BOR:  { pc++; SYNC_TOP_MM(); TRY_MM_ARITH(42, R(GB(inst)), R(GC(inst)), GA(inst)); R(GA(inst)) = arith_op(42, R(GB(inst)), R(GC(inst))); CHECK_ERR(); DISPATCH(); }
    L_BXOR: { pc++; SYNC_TOP_MM(); TRY_MM_ARITH(43, R(GB(inst)), R(GC(inst)), GA(inst)); R(GA(inst)) = arith_op(43, R(GB(inst)), R(GC(inst))); CHECK_ERR(); DISPATCH(); }
    L_SHL:  { pc++; SYNC_TOP_MM(); TRY_MM_ARITH(44, R(GB(inst)), R(GC(inst)), GA(inst)); R(GA(inst)) = arith_op(44, R(GB(inst)), R(GC(inst))); CHECK_ERR(); DISPATCH(); }
    L_SHR:  { pc++; SYNC_TOP_MM(); TRY_MM_ARITH(45, R(GB(inst)), R(GC(inst)), GA(inst)); R(GA(inst)) = arith_op(45, R(GB(inst)), R(GC(inst))); CHECK_ERR(); DISPATCH(); }
    L_MMBIN: L_MMBINI: L_MMBINK: DISPATCH();
    L_UNM: {
      Val vb = R(GB(inst));
      if (is_flt(vb)) R(GA(inst)) = make_flt(-as_flt(vb));
      else if (is_int48(vb)) R(GA(inst)) = make_int(-as_int48(vb));
      else { SYNC_TOP(); TRY_MM_ARITH(49, vb, V_NIL, GA(inst)); R(GA(inst)) = arith_op(49, vb, V_NIL); CHECK_ERR(); }
      DISPATCH();
    }
    L_BNOT: { SYNC_TOP(); TRY_MM_ARITH(50, R(GB(inst)), V_NIL, GA(inst)); R(GA(inst)) = arith_op(50, R(GB(inst)), V_NIL); CHECK_ERR(); DISPATCH(); }
    L_NOT: R(GA(inst)) = is_falsy(R(GB(inst))) ? V_TRUE : V_FALSE; DISPATCH();
    L_LEN: {
      SYNC_TOP();
      Val _lv = R(GB(inst));
      if (cur_thread != main_thread && !is_str(_lv)) {
        Val _mm = get_mm(_lv, S_mm_len);
        if (is_clos(_mm)) { Val _ma[2] = {_lv, _lv}; PUSH_MM_CLOS(as_clos(_mm), &R(GA(inst)), 1, _ma, 2, MMC_NONE, 0, 0, 0); }
      }
      R(GA(inst)) = val_len(_lv); CHECK_ERR(); DISPATCH();
    }
    L_CONCAT: {
      SYNC_TOP();
      if (cur_thread != main_thread) {
        concat_a = GA(inst); concat_top = GB(inst);
        goto L_CONCAT_RESUME;
      }
      val_concat(base, GA(inst), GB(inst)); CHECK_ERR(); DISPATCH();
    }
    L_CONCAT_RESUME: {
      while (concat_top > 1) {
        Val _rhs = R(concat_a + concat_top - 1), _lhs = R(concat_a + concat_top - 2);
        if ((is_str(_lhs) || is_num(_lhs)) && (is_str(_rhs) || is_num(_rhs))) {
          Str* _sl = val_tostring(_lhs); Str* _sr = val_tostring(_rhs);
          size_t _tot = _sl->len + _sr->len;
          char _cbuf[512]; char* _cp = _tot < sizeof(_cbuf) ? _cbuf : (char*)malloc(_tot);
          memcpy(_cp, _sl->data, _sl->len); memcpy(_cp + _sl->len, _sr->data, _sr->len);
          R(concat_a + concat_top - 2) = make_str(_cp, _tot);
          if (_cp != _cbuf) free(_cp);
          concat_top--;
        } else {
          Val _mm = get_bin_mm(_lhs, _rhs, S_mm_concat);
          if (is_clos(_mm)) {
            Val _ma[2] = {_lhs, _rhs};
            PUSH_MM_CLOS(as_clos(_mm), &R(concat_a + concat_top - 2), 1, _ma, 2, MMC_CONCAT, concat_a, 0, concat_top);
          }
          val_concat(base, concat_a, concat_top); CHECK_ERR();
          DISPATCH();
        }
      }
      DISPATCH();
    }
    L_CLOSE: SYNC_TOP(); close_upvs(&R(GA(inst)), false); CHECK_ERR(); DISPATCH();
    L_TBC: SYNC_TOP(); new_tbc(&R(GA(inst))); CHECK_ERR(); DISPATCH();
    #define GC_SAFEPOINT() do { \
      if (__builtin_expect(young_allocs >= young_threshold && !in_gc && !gc_stopped, 0)) { \
        SYNC_ERR_PC(); \
        Val* _sp_save = top; \
        if (cur_top > top) top = cur_top; \
        gc_minor(); \
        top = _sp_save; \
      } \
    } while (0)
    L_JMP: {
      int32_t sj = GsJ(inst);
      pc += sj;
      if (sj < 0) GC_SAFEPOINT();
      DISPATCH();
    }
    L_EQ: {
      Val va = R(GA(inst)), vb = R(GB(inst));
      bool eq;
      if (va == vb) eq = !is_flt(va) || as_flt(va) == as_flt(va);
      else {
        SYNC_TOP();
        if (cur_thread != main_thread && is_tab(va) && is_tab(vb)) {
          Tab *ta = as_tab(va), *tb = as_tab(vb);
          Val mm = ta->mt ? tab_get_str(ta->mt, make_ptr(TAG_STR, S_mm_eq)) : V_NIL;
          if (mm == V_NIL && tb->mt) mm = tab_get_str(tb->mt, make_ptr(TAG_STR, S_mm_eq));
          if (is_clos(mm)) { Val _ma[2] = {va, vb}; PUSH_MM_CLOS(as_clos(mm), top, 1, _ma, 2, MMC_COND, 0, GK(inst), 0); }
        }
        eq = val_eq(va, vb); CHECK_ERR();
      }
      CHECK_ERR(); COND_JMP(eq);
    }
    L_LT: {
      Val va = R(GA(inst)), vb = R(GB(inst));
      bool lt;
      if (is_flt(va) && is_flt(vb)) lt = as_flt(va) < as_flt(vb);
      else if (is_int48(va) && is_int48(vb)) lt = as_int48(va) < as_int48(vb);
      else {
        SYNC_TOP();
        if (cur_thread != main_thread && !(is_num(va) && is_num(vb)) && !(is_str(va) && is_str(vb))) {
          Val mm = get_bin_mm(va, vb, S_mm_lt);
          if (is_clos(mm)) { Val _ma[2] = {va, vb}; PUSH_MM_CLOS(as_clos(mm), top, 1, _ma, 2, MMC_COND, 0, GK(inst), 0); }
        }
        lt = val_lt(va, vb); CHECK_ERR();
      }
      COND_JMP(lt);
    }
    L_LE: {
      Val va = R(GA(inst)), vb = R(GB(inst));
      bool le;
      if (is_flt(va) && is_flt(vb)) le = as_flt(va) <= as_flt(vb);
      else if (is_int48(va) && is_int48(vb)) le = as_int48(va) <= as_int48(vb);
      else {
        SYNC_TOP();
        if (cur_thread != main_thread && !(is_num(va) && is_num(vb)) && !(is_str(va) && is_str(vb))) {
          Val mm = get_bin_mm(va, vb, S_mm_le);
          if (is_clos(mm)) { Val _ma[2] = {va, vb}; PUSH_MM_CLOS(as_clos(mm), top, 1, _ma, 2, MMC_COND, 0, GK(inst), 0); }
        }
        le = val_le(va, vb); CHECK_ERR();
      }
      COND_JMP(le);
    }
    L_EQK: {
      Val va = R(GA(inst)), vb = K[GB(inst)];
      bool eq;
      if (va == vb) eq = !is_flt(va) || as_flt(va) == as_flt(va);
      else {
        if (cur_thread != main_thread && is_tab(va) && is_tab(vb)) {
          Tab *ta = as_tab(va), *tb = as_tab(vb);
          Val mm = ta->mt ? tab_get_str(ta->mt, make_ptr(TAG_STR, S_mm_eq)) : V_NIL;
          if (mm == V_NIL && tb->mt) mm = tab_get_str(tb->mt, make_ptr(TAG_STR, S_mm_eq));
          if (is_clos(mm)) { SYNC_TOP(); Val _ma[2] = {va, vb}; PUSH_MM_CLOS(as_clos(mm), top, 1, _ma, 2, MMC_COND, 0, GK(inst), 0); }
        }
        eq = val_eq(va, vb);
      }
      CHECK_ERR(); COND_JMP(eq);
    }
    L_EQI: {
      Val va = R(GA(inst)); int32_t sb = GsB(inst);
      bool eq = is_int48(va) ? (as_int48(va) == sb) : (is_flt(va) ? (as_flt(va) == (double)sb) : (is_int(va) && as_int(va) == sb));
      COND_JMP(eq);
    }
    L_LTI: {
      Val va = R(GA(inst)); int32_t sb = GsB(inst);
      bool lt;
      if (is_int48(va)) lt = as_int48(va) < sb;
      else if (is_flt(va)) lt = as_flt(va) < (double)sb;
      else {
        SYNC_TOP();
        if (cur_thread != main_thread && !is_num(va)) {
          Val vb = GC(inst) ? make_flt((double)sb) : make_int(sb);
          Val mm = get_bin_mm(va, vb, S_mm_lt);
          if (is_clos(mm)) { Val _ma[2] = {va, vb}; PUSH_MM_CLOS(as_clos(mm), top, 1, _ma, 2, MMC_COND, 0, GK(inst), 0); }
        }
        lt = val_cmp_imm(62, va, sb, GC(inst) != 0); CHECK_ERR();
      }
      COND_JMP(lt);
    }
    L_LEI: {
      Val va = R(GA(inst)); int32_t sb = GsB(inst);
      bool le;
      if (is_int48(va)) le = as_int48(va) <= sb;
      else if (is_flt(va)) le = as_flt(va) <= (double)sb;
      else {
        SYNC_TOP();
        if (cur_thread != main_thread && !is_num(va)) {
          Val vb = GC(inst) ? make_flt((double)sb) : make_int(sb);
          Val mm = get_bin_mm(va, vb, S_mm_le);
          if (is_clos(mm)) { Val _ma[2] = {va, vb}; PUSH_MM_CLOS(as_clos(mm), top, 1, _ma, 2, MMC_COND, 0, GK(inst), 0); }
        }
        le = val_cmp_imm(63, va, sb, GC(inst) != 0); CHECK_ERR();
      }
      COND_JMP(le);
    }
    L_GTI: {
      Val va = R(GA(inst)); int32_t sb = GsB(inst);
      bool gt;
      if (is_int48(va)) gt = as_int48(va) > sb;
      else if (is_flt(va)) gt = as_flt(va) > (double)sb;
      else {
        SYNC_TOP();
        if (cur_thread != main_thread && !is_num(va)) {
          Val vb = GC(inst) ? make_flt((double)sb) : make_int(sb);
          Val mm = get_bin_mm(vb, va, S_mm_lt);
          if (is_clos(mm)) { Val _ma[2] = {vb, va}; PUSH_MM_CLOS(as_clos(mm), top, 1, _ma, 2, MMC_COND, 0, GK(inst), 0); }
        }
        gt = val_cmp_imm(64, va, sb, GC(inst) != 0); CHECK_ERR();
      }
      COND_JMP(gt);
    }
    L_GEI: {
      Val va = R(GA(inst)); int32_t sb = GsB(inst);
      bool ge;
      if (is_int48(va)) ge = as_int48(va) >= sb;
      else if (is_flt(va)) ge = as_flt(va) >= (double)sb;
      else {
        SYNC_TOP();
        if (cur_thread != main_thread && !is_num(va)) {
          Val vb = GC(inst) ? make_flt((double)sb) : make_int(sb);
          Val mm = get_bin_mm(vb, va, S_mm_le);
          if (is_clos(mm)) { Val _ma[2] = {vb, va}; PUSH_MM_CLOS(as_clos(mm), top, 1, _ma, 2, MMC_COND, 0, GK(inst), 0); }
        }
        ge = val_cmp_imm(65, va, sb, GC(inst) != 0); CHECK_ERR();
      }
      COND_JMP(ge);
    }
    L_TEST: {
      COND_JMP(is_truthy(R(GA(inst))));
    }
    L_TESTSET: {
      Val vb = R(GB(inst));
      if (is_truthy(vb) != (bool)GK(inst)) pc++;
      else { R(GA(inst)) = vb; uint32_t _j = code[pc++]; pc += GsJ(_j); }
      DISPATCH();
    }
    L_CALL: {
      uint32_t a = GA(inst), b = GB(inst), c = GC(inst);
      int ca = (b == 0) ? (int)(cur_top - (base + a + 1)) : (int)(b - 1);
      int cr = (int)c - 1;
      Val fn = R(a);
      if (__builtin_expect(is_clos(fn), 1)) {
        GC_SAFEPOINT();
        Clos* ncl = as_clos(fn); Proto* np_ = ncl->p;
        Val* new_base = base + a + 1;
        if (use_jit && cur_thread == main_thread && call_depth < 120 && fp < 64 &&
            (np_->jit_fn || (call_depth <= 32 && ++np_->calls == 4 && (np_->jit_fn = compile_jit(np_, (np_->tier == 1 && !getenv("NOT2")) ? (np_->tier = 2, true) : false, ncl))))) {
          SYNC_ERR_PC();
          top = base + a + 1 + ca;
          int got = call_jit(ncl, &R(a + 1), ca, &R(a), cr);
          top = base + p->maxstack;
          CHECK_ERR();
          cur_top = (cr < 0) ? (base + a + got) : top;
          DISPATCH();
        }
        if (__builtin_expect(fp >= MAX_FRAMES - 1 || new_base + np_->maxstack >= stack_lim, 0)) { SYNC_ERR_PC(); raise("stack overflow"); goto L_ERR; }
        push_frame({cl, code, ics, K, U, base, top_save, dst, pc, varg_off, saved_varg_top, nvararg, nret, pcall_cr, is_pcall, is_xpcall, xpcall_msgh, cur_mm_cont, cur_mm_a, cur_mm_k, cur_mm_concat_top});
        int nparams = np_->numparams;
        saved_varg_top = varg_top; varg_off = saved_varg_top; nvararg = 0;
        if (np_->flag && ca > nparams) {
          nvararg = ca - nparams;
          if (__builtin_expect(varg_off + (uint32_t)nvararg >= varg_cap, 0)) { SYNC_ERR_PC(); raise("stack overflow"); goto L_ERR; }
          for (int i = 0; i < nvararg; i++) vargs[varg_off + i] = new_base[nparams + i];
          varg_top = varg_off + nvararg;
        }
        for (int i = ca; i < nparams; i++) new_base[i] = V_NIL;
        cl = ncl; p = np_; code = p->code; ics = p->ic; K = p->k; U = cl->upvs;
        dst = base + a; base = new_base; top_save = top;
        nret = cr; pcall_cr = 0; is_pcall = false; is_xpcall = false; xpcall_msgh = V_NIL; pc = 0;
        top = base + p->maxstack; cur_top = top;
        DISPATCH();
      } else if (__builtin_expect(is_cfn(fn), 1)) {
        NativeId nid = (NativeId)as_cfn(fn);
        if (nid == NF_CO_YIELD) {
          if (cur_thread == main_thread) { SYNC_ERR_PC(); raise("attempt to yield from outside a coroutine"); goto L_ERR; }
          if (cur_thread->c_depth > 0) { SYNC_ERR_PC(); raise("attempt to yield across a C-call boundary"); goto L_ERR; }
          yield_buf.assign(&R(a + 1), &R(a + 1) + ca);
          cur_thread->frames.clear();
          cur_thread->frames.reserve(fp + 1);
          for (int i = 0; i < fp; i++) cur_thread->frames.push_back(get_frame(i));
          cur_thread->frames.push_back({cl, code, ics, K, U, base, top_save, dst, pc, varg_off, saved_varg_top, nvararg, nret, pcall_cr, is_pcall, is_xpcall, xpcall_msgh, cur_mm_cont, cur_mm_a, cur_mm_k, cur_mm_concat_top});
          cur_thread->yield_a = (int)a; cur_thread->yield_cr = cr; cur_thread->yield_is_tail = false;
          yielding = true; top = base + p->maxstack;
          return 0;
        }
        if (nid == NF_PCALL && ca >= 1 && is_clos(R(a + 1))) {
          Clos* ncl = as_clos(R(a + 1)); Proto* np_ = ncl->p;
          if (use_jit && cur_thread == main_thread && call_depth < 120 && fp < 64 &&
              (np_->jit_fn || (call_depth <= 32 && ++np_->calls == 4 && (np_->jit_fn = compile_jit(np_, (np_->tier == 1 && !getenv("NOT2")) ? (np_->tier = 2, true) : false, ncl))))) {
            SYNC_ERR_PC();
            top = base + a + 1 + ca;
            int got = call_native(NF_PCALL, &R(a + 1), ca, &R(a), cr, &ics[pc - 1]);
            top = base + p->maxstack;
            CHECK_ERR();
            cur_top = (cr < 0) ? (base + a + got) : top;
            DISPATCH();
          }
          Val* new_base = base + a + 2;
          if (__builtin_expect(fp >= MAX_FRAMES - 1 || new_base + np_->maxstack >= stack_lim, 0)) { SYNC_ERR_PC(); raise("stack overflow"); goto L_ERR; }
          int pca = ca - 1;
          push_frame({cl, code, ics, K, U, base, top_save, dst, pc, varg_off, saved_varg_top, nvararg, nret, pcall_cr, is_pcall, is_xpcall, xpcall_msgh, cur_mm_cont, cur_mm_a, cur_mm_k, cur_mm_concat_top});
          int nparams = np_->numparams;
          saved_varg_top = varg_top; varg_off = saved_varg_top; nvararg = 0;
          if (np_->flag && pca > nparams) {
            nvararg = pca - nparams;
            if (__builtin_expect(varg_off + (uint32_t)nvararg >= varg_cap, 0)) { SYNC_ERR_PC(); raise("stack overflow"); goto L_ERR; }
            for (int i = 0; i < nvararg; i++) vargs[varg_off + i] = new_base[nparams + i];
            varg_top = varg_off + nvararg;
          }
          for (int i = pca; i < nparams; i++) new_base[i] = V_NIL;
          cl = ncl; p = np_; code = p->code; ics = p->ic; K = p->k; U = cl->upvs;
          dst = base + a + 1; base = new_base; top_save = top;
          pcall_cr = cr; nret = (cr < 0 ? -1 : (cr > 0 ? cr - 1 : 0)); is_pcall = true; is_xpcall = false; xpcall_msgh = V_NIL; pc = 0;
          top = base + p->maxstack; cur_top = top;
          DISPATCH();
        }
        if (nid == NF_XPCALL && ca >= 2 && is_clos(R(a + 1)) && is_func_val(R(a + 2))) {
          Clos* ncl = as_clos(R(a + 1)); Proto* np_ = ncl->p;
          Val* new_base = base + a + 3;
          if (__builtin_expect(fp >= MAX_FRAMES - 1 || new_base + np_->maxstack >= stack_lim, 0)) { SYNC_ERR_PC(); raise("stack overflow"); goto L_ERR; }
          int pca = ca - 2;
          Val msgh = R(a + 2);
          push_frame({cl, code, ics, K, U, base, top_save, dst, pc, varg_off, saved_varg_top, nvararg, nret, pcall_cr, is_pcall, is_xpcall, xpcall_msgh, cur_mm_cont, cur_mm_a, cur_mm_k, cur_mm_concat_top});
          int nparams = np_->numparams;
          saved_varg_top = varg_top; varg_off = saved_varg_top; nvararg = 0;
          if (np_->flag && pca > nparams) {
            nvararg = pca - nparams;
            if (__builtin_expect(varg_off + (uint32_t)nvararg >= varg_cap, 0)) { SYNC_ERR_PC(); raise("stack overflow"); goto L_ERR; }
            for (int i = 0; i < nvararg; i++) vargs[varg_off + i] = new_base[nparams + i];
            varg_top = varg_off + nvararg;
          }
          for (int i = pca; i < nparams; i++) new_base[i] = V_NIL;
          cl = ncl; p = np_; code = p->code; ics = p->ic; K = p->k; U = cl->upvs;
          dst = base + a + 1; base = new_base; top_save = top;
          pcall_cr = cr; nret = (cr < 0 ? -1 : (cr > 0 ? cr - 1 : 0)); is_pcall = true; is_xpcall = true; xpcall_msgh = msgh; pc = 0;
          top = base + p->maxstack; cur_top = top;
          DISPATCH();
        }
        if (nid == NF_OBJ_CALL && ca >= 2 && is_obj(R(a + 1)) && is_str(R(a + 2))) {
          void* o = as_obj(R(a + 1)); Str* nm = as_str(R(a + 2));
          REFrameworkTypeDefinitionHandle td = RFBridge::safe_get_td(o);
          if (__builtin_expect(td != nullptr, 1)) {
            IC& ic = ics[pc - 1];
            RFMethodEntry* m;
            if (__builtin_expect(ic.t == td && ic.name == nm, 1)) m = (RFMethodEntry*)ic.ptr;
            else { m = lookup_method(td, nm); ic.t = td; ic.name = nm; ic.ptr = m; }
            if (!m) {
              if (cr != 0) { R(a) = V_NIL; for (int i = 1; i < cr; i++) R(a + i) = V_NIL; }
              cur_top = (cr < 0) ? (base + a + 1) : top;
              DISPATCH();
            }
            Val rv = V_NIL;
            if (__builtin_expect(rf_try_invoke_method(m, o, &R(a + 3), ca - 2, rv), 1)) {
              if (__builtin_expect(err, 0)) { SYNC_ERR_PC(); goto L_ERR; }
              if (cr != 0) { R(a) = rv; for (int i = 1; i < cr; i++) R(a + i) = V_NIL; }
              cur_top = (cr < 0) ? (base + a + 1) : top;
              DISPATCH();
            }
          }
        }
        if (nid == NF_MATH_ABS && ca >= 1 && is_num(R(a + 1))) {
          Val v = R(a + 1);
          Val rv = is_flt(v) ? make_flt(fabs(as_flt(v))) : make_int(as_int(v) < 0 ? (int64_t)(0ULL - (uint64_t)as_int(v)) : as_int(v));
          if (cr != 0) { R(a) = rv; for (int i = 1; i < cr; i++) R(a + i) = V_NIL; }
          cur_top = (cr < 0) ? (base + a + 1) : top;
          DISPATCH();
        }
        if (nid == NF_MATH_SQRT && ca >= 1 && is_num(R(a + 1))) {
          Val rv = make_flt(sqrt(to_num(R(a + 1))));
          if (cr != 0) { R(a) = rv; for (int i = 1; i < cr; i++) R(a + i) = V_NIL; }
          cur_top = (cr < 0) ? (base + a + 1) : top;
          DISPATCH();
        }
        if (nid == NF_TYPE && ca >= 1) {
          Val v = R(a + 1);
          if (is_box(v)) {
            uint8_t k = as_box(v)->kind;
            if (k == BOX_HOST || k == BOX_BOUND || k == BOX_COWRAP || k == GC_THREAD) {
              SYNC_ERR_PC();
              top = base + a + 1 + ca;
              int got = call_native(NF_TYPE, &R(a + 1), ca, &R(a), cr, nullptr);
              top = base + p->maxstack;
              cur_top = (cr < 0) ? (base + a + got) : top; DISPATCH();
            }
          }
          Str* r = is_num(v) ? S_number : (v == V_NIL ? S_nil : (is_tab(v) ? S_table : (is_str(v) ? S_string : (is_bool(v) ? S_boolean : ((is_clos(v) || is_cfn(v)) ? S_function : S_userdata)))));
          if (cr != 0) { R(a) = make_ptr(TAG_STR, r); for (int i = 1; i < cr; i++) R(a + i) = V_NIL; }
          cur_top = (cr < 0) ? (base + a + 1) : top;
          DISPATCH();
        }
        if (nid == NF_TOSTRING && ca >= 1 && is_int48(R(a + 1))) {
          Val rv = make_ptr(TAG_STR, int_to_str(as_int48(R(a + 1))));
          if (cr != 0) { R(a) = rv; for (int i = 1; i < cr; i++) R(a + i) = V_NIL; }
          cur_top = (cr < 0) ? (base + a + 1) : top;
          DISPATCH();
        }
        SYNC_ERR_PC();
        top = base + a + 1 + ca;
        int got = call_native(nid, &R(a + 1), ca, &R(a), cr, &ics[pc - 1]);
        top = base + p->maxstack;
        CHECK_ERR();
        cur_top = (cr < 0) ? (base + a + got) : top;
        DISPATCH();
      }
      if (cur_thread != main_thread) {
        Val _mm = get_mm(fn, S_mm_call);
        if (is_clos(_mm)) {
          SYNC_TOP();
          PUSH_MM_CLOS(as_clos(_mm), &R(a), cr, &R(a), ca + 1, MMC_NONE, 0, 0, 0);
        }
      }
      SYNC_ERR_PC();
      top = base + a + 1 + ca;
      int got = call_val(fn, &R(a + 1), ca, &R(a), cr, &ics[pc - 1]);
      top = base + p->maxstack;
      CHECK_ERR();
      cur_top = (cr < 0) ? (base + a + got) : top;
      DISPATCH();
    }
    L_TAILCALL: {
      uint32_t a = GA(inst), b = GB(inst);
      int ca = (b == 0) ? (int)(cur_top - (base + a + 1)) : (int)(b - 1);
      Val fn = R(a);
      IC* ic = &ics[pc - 1];
      SYNC_ERR_PC();
      close_upvs(base);
      if (__builtin_expect(is_clos(fn), 1)) {
        GC_SAFEPOINT();
        Clos* ncl = as_clos(fn); Proto* np_ = ncl->p;
        if (__builtin_expect(base + np_->maxstack >= stack_lim, 0)) { SYNC_ERR_PC(); raise("stack overflow"); goto L_ERR; }
        int nparams = np_->numparams;
        varg_top = saved_varg_top; varg_off = saved_varg_top; nvararg = 0;
        Val* src = base + a + 1;
        if (np_->flag && ca > nparams) {
          nvararg = ca - nparams;
          if (__builtin_expect(varg_off + (uint32_t)nvararg >= varg_cap, 0)) { SYNC_ERR_PC(); raise("stack overflow"); goto L_ERR; }
          for (int i = 0; i < nvararg; i++) vargs[varg_off + i] = src[nparams + i];
          varg_top = varg_off + nvararg;
        }
        int cn = ca < nparams ? ca : nparams;
        for (int i = 0; i < cn; i++) base[i] = src[i];
        for (int i = cn; i < nparams; i++) base[i] = V_NIL;
        cl = ncl; p = np_; code = p->code; ics = p->ic; K = p->k; U = cl->upvs;
        pc = 0; top = base + p->maxstack; cur_top = top;
        DISPATCH();
      }
      if (__builtin_expect(is_cfn(fn), 1)) {
        NativeId nid = (NativeId)as_cfn(fn);
        if (nid == NF_CO_YIELD) {
          if (cur_thread == main_thread) { SYNC_ERR_PC(); raise("attempt to yield from outside a coroutine"); goto L_ERR; }
          if (cur_thread->c_depth > 0) { SYNC_ERR_PC(); raise("attempt to yield across a C-call boundary"); goto L_ERR; }
          yield_buf.assign(&R(a + 1), &R(a + 1) + ca);
          cur_thread->frames.clear();
          cur_thread->frames.reserve(fp + 1);
          for (int i = 0; i < fp; i++) cur_thread->frames.push_back(get_frame(i));
          cur_thread->frames.push_back({cl, code, ics, K, U, base, top_save, dst, pc, varg_off, saved_varg_top, nvararg, nret, pcall_cr, is_pcall, is_xpcall, xpcall_msgh, cur_mm_cont, cur_mm_a, cur_mm_k, cur_mm_concat_top});
          cur_thread->yield_a = 0; cur_thread->yield_cr = nret; cur_thread->yield_is_tail = true;
          yielding = true; top = base + p->maxstack;
          return 0;
        }
        if (nid == NF_PCALL && ca >= 1 && is_clos(R(a + 1)) && pc < p->ncode && OP(code[pc]) == 70) {
          Clos* ncl = as_clos(R(a + 1)); Proto* np_ = ncl->p;
          if (!(use_jit && cur_thread == main_thread && call_depth < 120 && fp < 64 &&
                (np_->jit_fn || (call_depth <= 32 && ++np_->calls == 4 && (np_->jit_fn = compile_jit(np_, (np_->tier == 1 && !getenv("NOT2")) ? (np_->tier = 2, true) : false, ncl)))))) {
            Val* new_base = base + a + 2;
            if (__builtin_expect(fp >= MAX_FRAMES - 1 || new_base + np_->maxstack >= stack_lim, 0)) { SYNC_ERR_PC(); raise("stack overflow"); goto L_ERR; }
            int pca = ca - 1;
            push_frame({cl, code, ics, K, U, base, top_save, dst, pc, varg_off, saved_varg_top, nvararg, nret, pcall_cr, is_pcall, is_xpcall, xpcall_msgh, cur_mm_cont, cur_mm_a, cur_mm_k, cur_mm_concat_top});
            int nparams = np_->numparams;
            saved_varg_top = varg_top; varg_off = saved_varg_top; nvararg = 0;
            if (np_->flag && pca > nparams) {
              nvararg = pca - nparams;
              if (__builtin_expect(varg_off + (uint32_t)nvararg >= varg_cap, 0)) { SYNC_ERR_PC(); raise("stack overflow"); goto L_ERR; }
              for (int i = 0; i < nvararg; i++) vargs[varg_off + i] = new_base[nparams + i];
              varg_top = varg_off + nvararg;
            }
            for (int i = pca; i < nparams; i++) new_base[i] = V_NIL;
            cl = ncl; p = np_; code = p->code; ics = p->ic; K = p->k; U = cl->upvs;
            dst = base + a + 1; base = new_base; top_save = top;
            pcall_cr = -1; nret = -1; is_pcall = true; is_xpcall = false; xpcall_msgh = V_NIL; pc = 0;
            top = base + p->maxstack; cur_top = top;
            DISPATCH();
          }
        }
        if (nid == NF_XPCALL && ca >= 2 && is_clos(R(a + 1)) && is_func_val(R(a + 2)) && pc < p->ncode && OP(code[pc]) == 70) {
          Clos* ncl = as_clos(R(a + 1)); Proto* np_ = ncl->p;
          Val* new_base = base + a + 3;
          if (__builtin_expect(fp >= MAX_FRAMES - 1 || new_base + np_->maxstack >= stack_lim, 0)) { SYNC_ERR_PC(); raise("stack overflow"); goto L_ERR; }
          int pca = ca - 2;
          Val msgh = R(a + 2);
          push_frame({cl, code, ics, K, U, base, top_save, dst, pc, varg_off, saved_varg_top, nvararg, nret, pcall_cr, is_pcall, is_xpcall, xpcall_msgh, cur_mm_cont, cur_mm_a, cur_mm_k, cur_mm_concat_top});
          int nparams = np_->numparams;
          saved_varg_top = varg_top; varg_off = saved_varg_top; nvararg = 0;
          if (np_->flag && pca > nparams) {
            nvararg = pca - nparams;
            if (__builtin_expect(varg_off + (uint32_t)nvararg >= varg_cap, 0)) { SYNC_ERR_PC(); raise("stack overflow"); goto L_ERR; }
            for (int i = 0; i < nvararg; i++) vargs[varg_off + i] = new_base[nparams + i];
            varg_top = varg_off + nvararg;
          }
          for (int i = pca; i < nparams; i++) new_base[i] = V_NIL;
          cl = ncl; p = np_; code = p->code; ics = p->ic; K = p->k; U = cl->upvs;
          dst = base + a + 1; base = new_base; top_save = top;
          pcall_cr = -1; nret = -1; is_pcall = true; is_xpcall = true; xpcall_msgh = msgh; pc = 0;
          top = base + p->maxstack; cur_top = top;
          DISPATCH();
        }
        if (nid == NF_OBJ_CALL && ca >= 2 && is_obj(R(a + 1)) && is_str(R(a + 2))) {
          void* o = as_obj(R(a + 1)); Str* nm = as_str(R(a + 2));
          REFrameworkTypeDefinitionHandle td = RFBridge::safe_get_td(o);
          if (__builtin_expect(td != nullptr, 1)) {
            RFMethodEntry* m;
            if (__builtin_expect(ic->t == td && ic->name == nm, 1)) m = (RFMethodEntry*)ic->ptr;
            else { m = lookup_method(td, nm); ic->t = td; ic->name = nm; ic->ptr = m; }
            if (!m) {
              if (nret != 0) { dst[0] = V_NIL; for (int i = 1; i < nret; i++) dst[i] = V_NIL; }
              ret_got = nret < 0 ? 1 : nret;
              goto L_RET_DONE;
            }
            Val rv = V_NIL;
            if (__builtin_expect(rf_try_invoke_method(m, o, &R(a + 3), ca - 2, rv), 1)) {
              if (__builtin_expect(err, 0)) { SYNC_ERR_PC(); goto L_ERR; }
              if (nret != 0) { dst[0] = rv; for (int i = 1; i < nret; i++) dst[i] = V_NIL; }
              ret_got = nret < 0 ? 1 : nret;
              goto L_RET_DONE;
            }
          }
        }
        if (nid == NF_OBJ_ADDR) {
          if (ca < 1 || !is_obj(R(a + 1))) { SYNC_ERR_PC(); raise_val(make_str("nil object")); goto L_ERR; }
          Val rv = make_int((int64_t)(uintptr_t)as_obj(R(a + 1)));
          if (nret != 0) { dst[0] = rv; for (int i = 1; i < nret; i++) dst[i] = V_NIL; }
          ret_got = nret < 0 ? 1 : nret;
          goto L_RET_DONE;
        }
        SYNC_ERR_PC();
        top = base + a + 1 + ca;
        ret_got = call_native(nid, &R(a + 1), ca, dst, nret, ic);
        top = base + p->maxstack;
        CHECK_ERR();
        goto L_RET_DONE;
      }
      if (cur_thread != main_thread) {
        Val _mm = get_mm(fn, S_mm_call);
        if (is_clos(_mm)) {
          Clos* ncl = as_clos(_mm); Proto* np_ = ncl->p;
          int tca = ca + 1;
          if (__builtin_expect(base + np_->maxstack >= stack_lim, 0)) { SYNC_ERR_PC(); raise("stack overflow"); goto L_ERR; }
          Val tbuf[16]; Val* tp = tca <= 16 ? tbuf : (Val*)malloc(tca * sizeof(Val));
          for (int i = 0; i < tca; i++) tp[i] = R(a + i);
          int nparams = np_->numparams;
          varg_top = saved_varg_top; varg_off = saved_varg_top; nvararg = 0;
          if (np_->flag && tca > nparams) {
            nvararg = tca - nparams;
            if (__builtin_expect(varg_off + (uint32_t)nvararg >= varg_cap, 0)) { if (tp != tbuf) free(tp); SYNC_ERR_PC(); raise("stack overflow"); goto L_ERR; }
            for (int i = 0; i < nvararg; i++) vargs[varg_off + i] = tp[nparams + i];
            varg_top = varg_off + nvararg;
          }
          int cn = tca < nparams ? tca : nparams;
          for (int i = 0; i < cn; i++) base[i] = tp[i];
          for (int i = cn; i < nparams; i++) base[i] = V_NIL;
          if (tp != tbuf) free(tp);
          cl = ncl; p = np_; code = p->code; ics = p->ic; K = p->k; U = cl->upvs;
          pc = 0; top = base + p->maxstack; cur_top = top;
          DISPATCH();
        }
      }
      SYNC_ERR_PC();
      top = base + a + 1 + ca;
      ret_got = call_val(fn, &R(a + 1), ca, dst, nret, ic);
      top = base + p->maxstack;
      CHECK_ERR();
      goto L_RET_DONE;
    }
    L_RETURN0: {
      SYNC_TOP(); close_upvs(base, false); CHECK_ERR();
      for (int i = 0; i < nret; i++) dst[i] = V_NIL;
      ret_got = nret < 0 ? 0 : nret;
      goto L_RET_DONE;
    }
    L_RETURN1: {
      Val rv = R(GA(inst));
      SYNC_TOP(); close_upvs(base, false); CHECK_ERR();
      if (nret != 0) {
        dst[0] = rv;
        for (int i = 1; i < nret; i++) dst[i] = V_NIL;
      }
      ret_got = nret < 0 ? 1 : nret;
      goto L_RET_DONE;
    }
    L_RETURN: {
      uint32_t a = GA(inst), b = GB(inst);
      int nr = (b == 0) ? (int)(cur_top - (base + a)) : (int)(b - 1);
      Val rtmp[16]; Val* rbuf = (nr <= 16) ? rtmp : (Val*)malloc(nr * sizeof(Val));
      for (int i = 0; i < nr; i++) rbuf[i] = R(a + i);
      SYNC_TOP(); close_upvs(base, false);
      if (err) { if (rbuf != rtmp) free(rbuf); goto L_ERR; }
      if (nret < 0) {
        for (int i = 0; i < nr; i++) dst[i] = rbuf[i];
        ret_got = nr;
      } else {
        int m = nr < nret ? nr : nret;
        for (int i = 0; i < m; i++) dst[i] = rbuf[i];
        for (int i = m; i < nret; i++) dst[i] = V_NIL;
        ret_got = nret;
      }
      if (rbuf != rtmp) free(rbuf);
    }
    L_RET_DONE: {
      if (is_pcall) {
        if (pcall_cr != 0) dst[-1] = V_TRUE;
        ret_got = (pcall_cr < 0) ? (1 + ret_got) : pcall_cr;
      }
      varg_top = saved_varg_top;
      if (__builtin_expect(fp == 0, 0)) {
        top = top_save;
        return ret_got;
      }
      MMCont done_mm = cur_mm_cont;
      uint8_t done_ma = cur_mm_a, done_mk = cur_mm_k;
      uint16_t done_mct = cur_mm_concat_top;
      Val done_mm_res = (done_mm == MMC_COND || done_mm == MMC_COND_NEG) ? dst[0] : V_NIL;
      bool was_multi = (is_pcall ? pcall_cr : nret) < 0;
      Val* ret_start = is_pcall ? (dst - 1) : dst;
      Frame& fr = get_frame(--fp);
      cl = fr.cl; p = cl->p; code = fr.code; ics = fr.ics; K = fr.K; U = fr.U;
      base = fr.base; top_save = fr.top_save; dst = fr.dst; pc = fr.pc;
      varg_off = fr.varg_off; saved_varg_top = fr.saved_varg_top; nvararg = fr.nvararg;
      nret = fr.nret; pcall_cr = fr.pcall_cr; is_pcall = fr.is_pcall;
      is_xpcall = fr.is_xpcall; xpcall_msgh = fr.xpcall_msgh;
      cur_mm_cont = fr.mm_cont; cur_mm_a = fr.mm_a; cur_mm_k = fr.mm_k; cur_mm_concat_top = fr.mm_concat_top;
      top = base + p->maxstack;
      cur_top = was_multi ? (ret_start + ret_got) : top;
      if (__builtin_expect(done_mm != MMC_NONE, 0)) {
        cur_top = top;
        if (done_mm == MMC_COND || done_mm == MMC_COND_NEG) {
          bool cond = is_truthy(done_mm_res) ^ (done_mm == MMC_COND_NEG);
          if (cond != (bool)done_mk) pc++;
          else { uint32_t _j = code[pc++]; pc += GsJ(_j); }
        } else if (done_mm == MMC_CONCAT) {
          concat_a = done_ma;
          concat_top = (uint32_t)(done_mct - 1);
          goto L_CONCAT_RESUME;
        }
      }
      DISPATCH();
    }
    L_FORPREP: {
      uint32_t a = GA(inst);
      Val vi = R(a), vl = R(a + 1), vs = R(a + 2);
      Val ni, nl, ns;
      if (!val_to_num(vi, ni)) { SYNC_ERR_PC(); raise_fmt("bad 'for' initial value (number expected, got %s)", type_name(vi)); goto L_ERR; }
      if (!val_to_num(vl, nl)) { SYNC_ERR_PC(); raise_fmt("bad 'for' limit (number expected, got %s)", type_name(vl)); goto L_ERR; }
      if (!val_to_num(vs, ns)) { SYNC_ERR_PC(); raise_fmt("bad 'for' step (number expected, got %s)", type_name(vs)); goto L_ERR; }
      if (!p->from_55) {
        // Native Lua 5.4.3 4-register FORPREP: R[A]=idx, R[A+1]=cnt/lim, R[A+2]=step, R[A+3]=loop var
        if (is_int(ni) && is_int(ns)) {
          int64_t init = as_int(ni), step = as_int(ns);
          if (step == 0) { SYNC_ERR_PC(); raise("'for' step is zero"); goto L_ERR; }
          int64_t lim;
          if (is_int(nl)) lim = as_int(nl);
          else {
            double fl = as_flt(nl);
            if (fl != fl) { pc += GBx(inst) + 1; DISPATCH(); }
            if (step > 0) {
              if (fl < -9223372036854775808.0) { pc += GBx(inst) + 1; DISPATCH(); }
              lim = (fl >= 9223372036854775808.0) ? LLONG_MAX : (int64_t)floor(fl);
            } else {
              if (fl >= 9223372036854775808.0) { pc += GBx(inst) + 1; DISPATCH(); }
              lim = (fl < -9223372036854775808.0) ? LLONG_MIN : (int64_t)ceil(fl);
            }
          }
          if ((step > 0 && init > lim) || (step < 0 && init < lim)) { pc += GBx(inst) + 1; DISPATCH(); }
          uint64_t cnt = (step > 0) ? (((uint64_t)lim - (uint64_t)init) / (uint64_t)step)
                                    : (((uint64_t)init - (uint64_t)lim) / (uint64_t)(0ULL - (uint64_t)step));
          R(a) = make_int(init);
          R(a + 1) = make_int((int64_t)cnt);
          R(a + 2) = make_int(step);
          R(a + 3) = make_int(init);
        } else {
          double init = to_num(ni), lim = to_num(nl), step = to_num(ns);
          if (step == 0.0) { SYNC_ERR_PC(); raise("'for' step is zero"); goto L_ERR; }
          if ((step > 0 ? init > lim : init < lim) || init != init || lim != lim) { pc += GBx(inst) + 1; DISPATCH(); }
          R(a) = make_flt(init);
          R(a + 1) = make_flt(lim);
          R(a + 2) = make_flt(step);
          R(a + 3) = make_flt(init);
        }
      } else {
        // Lua 5.5 host simulation adapter (3-register FORPREP)
        if (is_int(ni) && is_int(ns)) {
          int64_t init = as_int(ni), step = as_int(ns);
          if (step == 0) { SYNC_ERR_PC(); raise("'for' step is zero"); goto L_ERR; }
          int64_t lim;
          if (is_int(nl)) lim = as_int(nl);
          else {
            double fl = as_flt(nl);
            if (fl != fl) { pc += GBx(inst) + 1; DISPATCH(); }
            if (step > 0) {
              if (fl < -9223372036854775808.0) { pc += GBx(inst) + 1; DISPATCH(); }
              lim = (fl >= 9223372036854775808.0) ? LLONG_MAX : (int64_t)floor(fl);
            } else {
              if (fl >= 9223372036854775808.0) { pc += GBx(inst) + 1; DISPATCH(); }
              lim = (fl < -9223372036854775808.0) ? LLONG_MIN : (int64_t)ceil(fl);
            }
          }
          if ((step > 0 && init > lim) || (step < 0 && init < lim)) { pc += GBx(inst) + 1; DISPATCH(); }
          uint64_t cnt = (step > 0) ? (((uint64_t)lim - (uint64_t)init) / (uint64_t)step)
                                    : (((uint64_t)init - (uint64_t)lim) / (uint64_t)(0ULL - (uint64_t)step));
          R(a) = make_int((int64_t)cnt);
          R(a + 1) = make_int(step);
          R(a + 2) = make_int(init);
        } else {
          double init = to_num(ni), lim = to_num(nl), step = to_num(ns);
          if (step == 0.0) { SYNC_ERR_PC(); raise("'for' step is zero"); goto L_ERR; }
          if ((step > 0 ? init > lim : init < lim) || init != init || lim != lim) { pc += GBx(inst) + 1; DISPATCH(); }
          R(a) = make_flt(lim);
          R(a + 1) = make_flt(step);
          R(a + 2) = make_flt(init);
        }
      }
      DISPATCH();
    }
    L_FORLOOP: {
      uint32_t a = GA(inst);
      if (!p->from_55) {
        // Native Lua 5.4.3 4-register FORLOOP
        if (is_int(R(a + 2))) {
          uint64_t cnt = (uint64_t)as_int(R(a + 1));
          if (cnt > 0) {
            R(a + 1) = make_int((int64_t)(cnt - 1));
            int64_t idx = (int64_t)((uint64_t)as_int(R(a)) + (uint64_t)as_int(R(a + 2)));
            Val vi = make_int(idx);
            R(a) = vi; R(a + 3) = vi;
            pc -= GBx(inst);
            GC_SAFEPOINT();
          }
        } else {
          double step = as_flt(R(a + 2)), lim = as_flt(R(a + 1)), idx = as_flt(R(a)) + step;
          if (step > 0 ? idx <= lim : idx >= lim) {
            Val vf = make_flt(idx);
            R(a) = vf; R(a + 3) = vf;
            pc -= GBx(inst);
            GC_SAFEPOINT();
          }
        }
      } else {
        if (is_int(R(a + 1))) {
          uint64_t cnt = (uint64_t)as_int(R(a));
          if (cnt > 0) {
            R(a) = make_int((int64_t)(cnt - 1));
            R(a + 2) = make_int((int64_t)((uint64_t)as_int(R(a + 2)) + (uint64_t)as_int(R(a + 1))));
            pc -= GBx(inst);
            GC_SAFEPOINT();
          }
        } else {
          double step = as_flt(R(a + 1)), lim = as_flt(R(a)), idx = as_flt(R(a + 2)) + step;
          if (step > 0 ? idx <= lim : idx >= lim) {
            R(a + 2) = make_flt(idx);
            pc -= GBx(inst);
            GC_SAFEPOINT();
          }
        }
      }
      DISPATCH();
    }
    L_TFORPREP: {
      uint32_t a = GA(inst);
      if (!p->from_55) {
        // Native Lua 5.4.3 TFORPREP: R[A+3] is TBC, no swap!
        SYNC_TOP(); new_tbc(&R(a + 3)); CHECK_ERR();
      } else {
        Val ctrl = R(a + 2);
        R(a + 2) = R(a + 3);
        R(a + 3) = ctrl;
        SYNC_TOP(); new_tbc(&R(a + 2)); CHECK_ERR();
      }
      pc += GBx(inst);
      DISPATCH();
    }
    L_TFORCALL: {
      uint32_t a = GA(inst), c = GC(inst);
      Val fn = R(a);
      if (!p->from_55) {
        // Native Lua 5.4.3 TFORCALL: calls R[A](R[A+1], R[A+2]) -> R[A+4 .. A+3+C]
        if (__builtin_expect(fn == make_cfn(NF_IPAIRS_ITER) && is_tab(R(a + 1)) && is_int48(R(a + 2)), 1)) {
          Tab* t = as_tab(R(a + 1));
          int64_t i = as_int48(R(a + 2)) + 1;
          if (__builtin_expect(!t->mt, 1)) {
            Val v = ((uint64_t)(i - 1) < (uint64_t)t->acap) ? t->arr[i - 1] : tab_get_int(t, i);
            if (v == V_NIL) { R(a + 4) = V_NIL; if (c > 1) R(a + 5) = V_NIL; }
            else { R(a + 4) = make_int(i); if (c > 1) R(a + 5) = v; }
            for (uint32_t k = 2; k < c; k++) R(a + 4 + k) = V_NIL;
            DISPATCH();
          }
          if (t->host_ptr) {
            Table* h = (Table*)t->host_ptr;
            if (!h->metatable) {
              const TValue* tv = ((lua_Unsigned)i - 1u < h->alimit) ? &h->array[i - 1] : luaH_getint(h, i);
              Val v;
              if (decode_host_tval_fast(tv, v)) {
                if (v == V_NIL) { R(a + 4) = V_NIL; if (c > 1) R(a + 5) = V_NIL; }
                else { R(a + 4) = make_int(i); if (c > 1) R(a + 5) = v; }
                for (uint32_t k = 2; k < c; k++) R(a + 4 + k) = V_NIL;
                DISPATCH();
              }
            }
          }
        }
        Val ca[2] = { R(a + 1), R(a + 2) };
        SYNC_TOP();
        call_val(fn, ca, 2, &R(a + 4), (int)c, nullptr);
        CHECK_ERR();
        DISPATCH();
      }
      if (__builtin_expect(fn == make_cfn(NF_IPAIRS_ITER) && is_tab(R(a + 1)) && !as_tab(R(a + 1))->mt && is_int48(R(a + 3)), 1)) {
        int64_t i = as_int48(R(a + 3)) + 1;
        Tab* t = as_tab(R(a + 1));
        Val v = ((uint64_t)(i - 1) < (uint64_t)t->acap) ? t->arr[i - 1] : tab_get_int(t, i);
        if (v == V_NIL) { R(a + 3) = V_NIL; if (c > 1) R(a + 4) = V_NIL; }
        else { R(a + 3) = make_int(i); if (c > 1) R(a + 4) = v; }
        for (uint32_t k = 2; k < c; k++) R(a + 3 + k) = V_NIL;
        DISPATCH();
      }
      Val ca[2] = { R(a + 1), R(a + 3) };
      SYNC_TOP();
      call_val(fn, ca, 2, &R(a + 3), (int)c, nullptr);
      CHECK_ERR();
      DISPATCH();
    }
    L_TFORLOOP: {
      uint32_t a = GA(inst);
      if (!p->from_55) {
        if (R(a + 4) != V_NIL) { R(a + 2) = R(a + 4); pc -= GBx(inst); GC_SAFEPOINT(); }
      } else {
        if (R(a + 3) != V_NIL) { pc -= GBx(inst); GC_SAFEPOINT(); }
      }
      DISPATCH();
    }
    L_SETLIST: {
      // Lua 5.4.3 iABC SETLIST
      uint32_t a = GA(inst);
      uint32_t n = GB(inst);
      uint32_t last = GC(inst);
      if (GK(inst)) last += (code[pc++] >> 7) * 256u;
      if (n == 0) n = (uint32_t)(cur_top - (base + a + 1));
      Tab* t = as_tab(R(a));
      if (last == 0 && n > 0 && (n > t->acap || t->acap == 8)) tab_exact_arr(t, n); else if (last + n > t->acap) tab_grow_arr(t, last + n);
      for (uint32_t i = 0; i < n; i++) { Val v = R(a + 1 + i); t->arr[last + i] = v; wb_val(t, v); }
      if (last + n > t->asize) t->asize = last + n;
      cur_top = top;
      DISPATCH();
    }
    L_CLOSURE: {
      Proto* cp = p->protos[GBx(inst)];
      Clos* nc = alloc_clos(cp);
      for (uint32_t i = 0; i < cp->nup; i++) {
        if (cp->updescs[i].instack) nc->upvs[i] = find_or_create_upv(&R(cp->updescs[i].idx));
        else nc->upvs[i] = U[cp->updescs[i].idx];
      }
      R(GA(inst)) = make_ptr(TAG_CLOS, nc);
      DISPATCH();
    }
    L_VARARG: {
      uint32_t a = GA(inst), c = GC(inst);
      int want = (int)c - 1;
      if (want < 0) {
        if (__builtin_expect(base + a + nvararg >= stack_lim, 0)) { SYNC_ERR_PC(); raise("stack overflow"); goto L_ERR; }
        for (int i = 0; i < nvararg; i++) R(a + i) = vargs[varg_off + i];
        cur_top = base + a + nvararg;
      } else {
        int m = nvararg < want ? nvararg : want;
        for (int i = 0; i < m; i++) R(a + i) = vargs[varg_off + i];
        for (int i = m; i < want; i++) R(a + i) = V_NIL;
      }
      DISPATCH();
    }
    L_GETVARG: {
      Val k = R(GC(inst));
      if (is_int(k)) {
        int64_t i = as_int(k);
        R(GA(inst)) = (i >= 1 && i <= nvararg) ? vargs[varg_off + i - 1] : V_NIL;
      } else R(GA(inst)) = V_NIL;
      DISPATCH();
    }
    L_ERRNNIL: {
      if (R(GA(inst)) != V_NIL) { SYNC_ERR_PC(); raise("global already defined"); goto L_ERR; }
      DISPATCH();
    }
    L_VARARGPREP: DISPATCH();
    L_EXTRAARG: DISPATCH();
    L_BAD: SYNC_ERR_PC(); raise("unknown opcode");
    L_ERR: {
      for (;;) {
        close_upvs(base, true);
        varg_top = saved_varg_top;
        if (is_pcall) {
          Val ev = err_val; err = false; err_val = V_NIL;
          if (is_xpcall && xpcall_msgh != V_NIL) {
            Val mv = ev;
            call_val(xpcall_msgh, &ev, 1, &mv, 1, nullptr);
            if (err) { mv = make_str("error in error handling"); err = false; err_val = V_NIL; }
            ev = mv;
          }
          if (pcall_cr != 0) {
            dst[-1] = V_FALSE;
            if (pcall_cr < 0 || pcall_cr >= 2) dst[0] = ev;
            for (int i = 2; i < pcall_cr; i++) dst[i - 1] = V_NIL;
          }
          bool was_multi = pcall_cr < 0;
          Val* ret_start = dst - 1;
          if (fp == 0) { top = top_save; return was_multi ? 2 : pcall_cr; }
          Frame& fr = get_frame(--fp);
          cl = fr.cl; p = cl->p; code = fr.code; ics = fr.ics; K = fr.K; U = fr.U;
          base = fr.base; top_save = fr.top_save; dst = fr.dst; pc = fr.pc;
          varg_off = fr.varg_off; saved_varg_top = fr.saved_varg_top; nvararg = fr.nvararg;
          nret = fr.nret; pcall_cr = fr.pcall_cr; is_pcall = fr.is_pcall;
          is_xpcall = fr.is_xpcall; xpcall_msgh = fr.xpcall_msgh;
          top = base + p->maxstack;
          cur_top = was_multi ? (ret_start + 2) : top;
          DISPATCH();
        }
        if (fp == 0) { top = top_save; return 0; }
        Frame& fr = get_frame(--fp);
        cl = fr.cl; p = cl->p; code = fr.code; ics = fr.ics; K = fr.K; U = fr.U;
        base = fr.base; top_save = fr.top_save; dst = fr.dst; pc = fr.pc;
        varg_off = fr.varg_off; saved_varg_top = fr.saved_varg_top; nvararg = fr.nvararg;
        nret = fr.nret; pcall_cr = fr.pcall_cr; is_pcall = fr.is_pcall;
        is_xpcall = fr.is_xpcall; xpcall_msgh = fr.xpcall_msgh;
      }
    }

    #undef OP
    #undef GA
    #undef GK
    #undef GB
    #undef GC
    #undef GBx
    #undef GsBx
    #undef GsJ
    #undef GsC
    #undef GsB
    #undef R
    #undef RK
    #undef DISPATCH
    #undef CHECK_ERR
    #undef COND_JMP
    #undef SYNC_TOP
    #undef SYNC_TOP_MM
    #undef SYNC_ERR_PC
  }

  // ---- Native Lua 5.4.3 Binary Chunk Undumper (+ Lua 5.5.1 Host Simulation Adapter) ----
  struct Reader54 {
    const uint8_t* b; size_t len, p;
    VM* vm;
    bool ok = true;
    uint8_t u8() {
      if (p >= len) { ok = false; return 0; }
      return b[p++];
    }
    bool read_bytes(void* dst, size_t n) {
      if (n > len - p) { ok = false; return false; }
      if (n) memcpy(dst, b + p, n);
      p += n;
      return true;
    }
    uint64_t loadUnsigned() {
      uint64_t x = 0; uint8_t c;
      int cnt = 0;
      do {
        if (!ok || ++cnt > 10) { ok = false; return 0; }
        c = u8();
        x = (x << 7) | (c & 0x7f);
      } while ((c & 0x80) == 0);
      return x;
    }
    uint32_t loadInt() { return (uint32_t)loadUnsigned(); }
    Str* loadStr() {
      size_t sz = (size_t)loadUnsigned();
      if (!ok || sz == 0) return nullptr;
      if (sz - 1 > len - p) { ok = false; return nullptr; }
      Str* s = vm->intern_const((const char*)(b + p), sz - 1);
      p += sz - 1;
      return s;
    }
    Proto* load_proto(Str* psource) {
      if (!ok) return nullptr;
      Proto* pr = new Proto();
      pr->from_55 = false;
      Str* src = loadStr();
      pr->source = src ? src : psource;
      pr->linedefined = (int32_t)loadInt();
      pr->lastlinedefined = (int32_t)loadInt();
      pr->compute_short_src();
      pr->numparams = u8();
      pr->flag = u8(); // is_vararg
      pr->maxstack = u8();
      pr->ncode = loadInt();
      if (!ok || (uint64_t)pr->ncode * 4ULL > len - p) { ok = false; delete pr; return nullptr; }
      pr->code = (uint32_t*)malloc(std::max<uint32_t>(1, pr->ncode) * 4);
      if (pr->ncode && !read_bytes(pr->code, (size_t)pr->ncode * 4)) { delete pr; return nullptr; }
      // 5.4 numbers SHRI=32, SHLI=33; the interpreter and both JIT tiers use the 5.5 order (SHLI=32, SHRI=33).
      for (uint32_t i = 0; i < pr->ncode; i++) { uint32_t op = pr->code[i] & 0x7f; if (op == 32 || op == 33) pr->code[i] ^= 1;
        // 5.4 puts the method name of SELF in a register when its constant number is over 255 (k = 0). 5.5 has no such form.
        else if (op == 20 && !((pr->code[i] >> 15) & 1)) { pr->code[i] = (pr->code[i] & ~0x7fu) | 86; pr->no_jit = true; } }
      pr->ic = (IC*)calloc(std::max<uint32_t>(1, pr->ncode), sizeof(IC));
      pr->nk = loadInt();
      if (!ok || pr->nk > len - p) { ok = false; delete pr; return nullptr; }
      pr->k = (Val*)malloc(std::max<uint32_t>(1, pr->nk) * sizeof(Val));
      for (uint32_t i = 0; i < pr->nk && ok; i++) {
        uint8_t t = u8();
        if (t == 0x00) pr->k[i] = V_NIL;
        else if (t == 0x01) pr->k[i] = V_FALSE;
        else if (t == 0x11) pr->k[i] = V_TRUE;
        else if (t == 0x03) { int64_t iv = 0; if (!read_bytes(&iv, 8)) break; pr->k[i] = vm->make_const_int(iv); }
        else if (t == 0x13) { double d = 0; if (!read_bytes(&d, 8)) break; pr->k[i] = make_flt(d); }
        else if (t == 0x04 || t == 0x14) { Str* s = loadStr(); pr->k[i] = make_ptr(TAG_STR, s ? s : vm->S_empty); }
        else pr->k[i] = V_NIL;
      }
      if (!ok) { delete pr; return nullptr; }
      pr->nup = loadInt();
      if (!ok || (uint64_t)pr->nup * 3ULL > len - p) { ok = false; delete pr; return nullptr; }
      pr->updescs = (UpDesc*)malloc(std::max<uint32_t>(1, pr->nup) * sizeof(UpDesc));
      for (uint32_t i = 0; i < pr->nup && ok; i++) { uint8_t a_ = u8(), b_ = u8(), c_ = u8(); pr->updescs[i] = {a_, b_, c_}; }
      if (!ok) { delete pr; return nullptr; }
      pr->np = loadInt();
      if (!ok || pr->np > len - p) { ok = false; delete pr; return nullptr; }
      pr->protos = (Proto**)malloc(std::max<uint32_t>(1, pr->np) * sizeof(Proto*));
      for (uint32_t i = 0; i < pr->np && ok; i++) pr->protos[i] = load_proto(pr->source);
      if (!ok) { delete pr; return nullptr; }
      // Debug info (Lua 5.4.3 format)
      pr->nlineinfo = loadInt();
      if (!ok || pr->nlineinfo > len - p) { ok = false; delete pr; return nullptr; }
      if (pr->nlineinfo > 0) {
        pr->lineinfo = (int8_t*)malloc(pr->nlineinfo);
        if (!read_bytes(pr->lineinfo, pr->nlineinfo)) { delete pr; return nullptr; }
      }
      pr->nabslineinfo = loadInt();
      if (!ok || (uint64_t)pr->nabslineinfo * 2ULL > len - p) { ok = false; delete pr; return nullptr; }
      if (pr->nabslineinfo > 0) {
        pr->abslineinfo = (Proto::AbsLineInfo*)malloc(pr->nabslineinfo * sizeof(Proto::AbsLineInfo));
        for (uint32_t i = 0; i < pr->nabslineinfo && ok; i++) {
          pr->abslineinfo[i].pc = (int32_t)loadInt();
          pr->abslineinfo[i].line = (int32_t)loadInt();
        }
      }
      if (!ok) { delete pr; return nullptr; }
      pr->nlocvars = loadInt();
      if (!ok || (uint64_t)pr->nlocvars * 3ULL > len - p) { ok = false; delete pr; return nullptr; }
      if (pr->nlocvars > 0) {
        pr->locvars = (Proto::LocVar*)malloc(pr->nlocvars * sizeof(Proto::LocVar));
        for (uint32_t i = 0; i < pr->nlocvars && ok; i++) {
          pr->locvars[i].name = loadStr();
          pr->locvars[i].startpc = (int32_t)loadInt();
          pr->locvars[i].endpc = (int32_t)loadInt();
        }
      }
      if (!ok) { delete pr; return nullptr; }
      pr->nupvnames = loadInt();
      if (!ok || pr->nupvnames > len - p) { ok = false; delete pr; return nullptr; }
      if (pr->nupvnames > 0) {
        pr->upvnames = (Str**)malloc(pr->nupvnames * sizeof(Str*));
        for (uint32_t i = 0; i < pr->nupvnames && ok; i++) pr->upvnames[i] = loadStr();
      }
      if (!ok) { delete pr; return nullptr; }
      vm->protos.push_back(pr);
      return pr;
    }
  };

  struct Reader55 {
    const uint8_t* b; size_t len, p;
    std::vector<Str*> strs;
    VM* vm;
    uint8_t u8() { return b[p++]; }
    uint64_t varint() {
      uint64_t x = 0;
      for (;;) { uint8_t c = u8(); x = (x << 7) | (c & 0x7f); if (!(c & 0x80)) return x; }
    }
    void align(size_t a) { size_t r = p % a; if (r) p += a - r; }
    Str* load_str() {
      size_t sz = (size_t)varint();
      if (sz == 0) {
        size_t idx = (size_t)varint();
        return idx ? strs[idx - 1] : nullptr;
      }
      Str* s = vm->intern_const((const char*)(b + p), sz - 1);
      p += sz;
      strs.push_back(s);
      return s;
    }
    Proto* load_proto() {
      Proto* pr = new Proto();
      pr->from_55 = true;
      pr->linedefined = (int32_t)varint();
      pr->lastlinedefined = (int32_t)varint();
      pr->numparams = u8();
      pr->flag = u8();
      pr->maxstack = u8();
      pr->ncode = (uint32_t)varint();
      align(4);
      pr->code = (uint32_t*)malloc(std::max<uint32_t>(1, pr->ncode) * 4);
      memcpy(pr->code, b + p, pr->ncode * 4); p += pr->ncode * 4;
      // Lower 5.5 instruction encodings (NEWTABLE/SETLIST ivABC, VARARGPREP=83->81, EXTRAARG=84->82) into 5.4.3 opcodes!
      for (uint32_t i = 0; i < pr->ncode; i++) {
        uint32_t inst = pr->code[i];
        uint32_t op = inst & 0x7f;
        uint32_t A = (inst >> 7) & 0xff;
        uint32_t K = (inst >> 15) & 1;
        if (op == 19) { // 5.5 NEWTABLE ivABC -> 5.4.3 iABC + EXTRAARG(82)
          uint32_t vb = (inst >> 16) & 0x3f;
          uint32_t vc = (inst >> 22) & 0x3ff;
          if (K && i + 1 < pr->ncode) vc += (pr->code[i + 1] >> 7) << 10;
          uint32_t c54 = vc & 0xff, ax54 = vc >> 8, k54 = ax54 ? 1u : 0u;
          pr->code[i] = 19u | (A << 7) | (k54 << 15) | (vb << 16) | (c54 << 24);
          if (i + 1 < pr->ncode) { pr->code[i + 1] = 82u | (ax54 << 7); i++; }
        } else if (op == 78) { // 5.5 SETLIST ivABC -> 5.4.3 iABC (+ EXTRAARG=82)
          uint32_t vb = (inst >> 16) & 0x3f;
          uint32_t vc = (inst >> 22) & 0x3ff;
          if (K && i + 1 < pr->ncode) vc += (pr->code[i + 1] >> 7) << 10;
          if (K && i + 1 < pr->ncode) {
            pr->code[i] = 78u | (A << 7) | (1u << 15) | (vb << 16) | ((vc & 0xff) << 24);
            pr->code[i + 1] = 82u | ((vc >> 8) << 7);
            i++;
          } else {
            pr->code[i] = 78u | (A << 7) | (0u << 15) | (vb << 16) | ((vc & 0xff) << 24);
          }
        } else if (op == 81) {
          pr->code[i] = (inst & ~0x7fu) | 83u; // 5.5 GETVARG adapter
        } else if (op == 82) {
          pr->code[i] = (inst & ~0x7fu) | 84u; // 5.5 ERRNNIL adapter
        } else if (op == 83) {
          pr->code[i] = (inst & ~0x7fu) | 81u; // 5.4.3 VARARGPREP
        } else if (op == 84) {
          pr->code[i] = (inst & ~0x7fu) | 82u; // 5.4.3 EXTRAARG
        }
      }
      pr->ic = (IC*)calloc(std::max<uint32_t>(1, pr->ncode), sizeof(IC));
      pr->nk = (uint32_t)varint();
      pr->k = (Val*)malloc(std::max<uint32_t>(1, pr->nk) * sizeof(Val));
      for (uint32_t i = 0; i < pr->nk; i++) {
        uint8_t t = u8();
        if (t == 0) pr->k[i] = V_NIL;
        else if (t == 1) pr->k[i] = V_FALSE;
        else if (t == 17) pr->k[i] = V_TRUE;
        else if (t == 3) { uint64_t u = varint(); int64_t sv = (int64_t)((u >> 1) ^ -(u & 1)); pr->k[i] = vm->make_const_int(sv); }
        else if (t == 19) { double d; memcpy(&d, b + p, 8); p += 8; pr->k[i] = make_flt(d); }
        else if (t == 4 || t == 20) { pr->k[i] = make_ptr(TAG_STR, load_str()); }
        else { pr->k[i] = V_NIL; }
      }
      pr->nup = (uint32_t)varint();
      pr->updescs = (UpDesc*)malloc(std::max<uint32_t>(1, pr->nup) * sizeof(UpDesc));
      for (uint32_t i = 0; i < pr->nup; i++) { pr->updescs[i] = {u8(), u8(), u8()}; }
      pr->np = (uint32_t)varint();
      pr->protos = (Proto**)malloc(std::max<uint32_t>(1, pr->np) * sizeof(Proto*));
      for (uint32_t i = 0; i < pr->np; i++) pr->protos[i] = load_proto();
      pr->source = load_str();
      pr->compute_short_src();
      pr->nlineinfo = (uint32_t)varint();
      if (pr->nlineinfo > 0) {
        pr->lineinfo = (int8_t*)malloc(pr->nlineinfo);
        memcpy(pr->lineinfo, b + p, pr->nlineinfo);
        p += pr->nlineinfo;
      }
      pr->nabslineinfo = (uint32_t)varint();
      if (pr->nabslineinfo > 0) {
        align(4);
        pr->abslineinfo = (Proto::AbsLineInfo*)malloc(pr->nabslineinfo * sizeof(Proto::AbsLineInfo));
        memcpy(pr->abslineinfo, b + p, pr->nabslineinfo * sizeof(Proto::AbsLineInfo));
        p += pr->nabslineinfo * sizeof(Proto::AbsLineInfo);
      }
      pr->nlocvars = (uint32_t)varint();
      if (pr->nlocvars > 0) {
        pr->locvars = (Proto::LocVar*)malloc(pr->nlocvars * sizeof(Proto::LocVar));
        for (uint32_t i = 0; i < pr->nlocvars; i++) {
          pr->locvars[i].name = load_str();
          pr->locvars[i].startpc = (int32_t)varint();
          pr->locvars[i].endpc = (int32_t)varint();
        }
      }
      pr->nupvnames = (uint32_t)varint();
      if (pr->nupvnames > 0) {
        pr->upvnames = (Str**)malloc(pr->nupvnames * sizeof(Str*));
        for (uint32_t i = 0; i < pr->nupvnames; i++) pr->upvnames[i] = load_str();
      }
      vm->protos.push_back(pr);
      return pr;
    }
  };

  Proto* undump(const uint8_t* data, size_t len) {
    if (len < 32 || data[0] != 0x1b || data[1] != 'L' || data[2] != 'u' || data[3] != 'a') {
      raise("bad binary chunk header"); return nullptr;
    }
    uint8_t ver = data[4];
    if (ver == 0x54) {
      // Native Lua 5.4.3 binary chunk!
      Reader54 r{data, len, 31, this, true}; // 4 sig + 1 ver + 1 fmt + 6 LUAC_DATA + 3 sizes + 8 int + 8 num = 31
      (void)r.u8(); // sizeupvalues
      Proto* pr = r.load_proto(nullptr);
      if (!pr || !r.ok) { raise("truncated binary chunk"); return nullptr; }
      return pr;
    }
    // Lua 5.5.1 simulation host adapter -> lowered to Lua 5.4.3 opcodes
    Reader55 r{data, len, 12, {}, this};
    for (int i = 0; i < 4; i++) { uint8_t sz = r.u8(); r.p += sz; }
    (void)r.u8(); // sizeupvalues
    return r.load_proto();
  }

  // ---- Init VM & stdlib ----
  ~VM() {
    closing = true;
    for (int c = 0; c < 7; c++) {
      void* p = fl_buf[c];
      while (p) { void* nx = *(void**)p; free(p); p = nx; }
      fl_buf[c] = nullptr;
    }
    auto free_chain = [](GCHdr* o) {
      while (o) {
        GCHdr* nx = o->next;
        if (o->kind == GC_TAB) {
          Tab* t = (Tab*)o;
          if (t->arr && t->arr != t->small_arr) free(t->arr);
          if (t->entries != t->small) free(t->entries);
        } else if (o->kind == GC_STR) {
          Str* s = (Str*)o;
          if (s->gen != 3) free(s);
        } else if (o->kind == BOX_GMATCH) {
          delete (GMatchState*)o;
        } else if (o->kind == GC_THREAD) {
          Thread* th = (Thread*)o;
          if (th->stack) vm_free_pages(th->stack, th->stack_cap * sizeof(Val));
          if (th->vargs) vm_free_pages(th->vargs, th->varg_cap * sizeof(Val));
          delete th;
        }
        o = nx;
      }
    };
    free_chain(young_head); young_head = nullptr;
    free_chain(old_head); old_head = nullptr;
    for (uint32_t i = 0; i < n_free_co; i++) {
      vm_free_pages(free_co[i].stack, CO_STACK_CAP * sizeof(Val));
      vm_free_pages(free_co[i].vargs, CO_VARG_CAP * sizeof(Val));
    }
    n_free_co = 0;
    for (Thread* th : fl_thread) delete th;
    fl_thread.clear();
    for (const InlineICArr& ia : inline_ics) free(ia.ptr);
    inline_ics.clear();
    for (Proto* pr : protos) delete pr;
    protos.clear();
    free(str_tab); str_tab = nullptr;
    free(obj_cache); obj_cache = nullptr;
    free(sud_cache); sud_cache = nullptr;
    if (ret_buf) { vm_free_pages(ret_buf, RET_BUF_CAP * sizeof(Val)); ret_buf = nullptr; }
    #ifdef _WIN32
    clear_win64_jit_rfs();
    if (jit_entry_pdata_registered) { RtlDeleteFunctionTable(&jit_entry_pdata); jit_entry_pdata_registered = false; }
    #endif
    if (jit_mem) { jit_free_exec(jit_mem, JIT_CAP); jit_mem = nullptr; }
    for (char* ac : arena_chunks) free(ac);
    arena_chunks.clear();
  }
  void init(LS* l) {
    if (inited) return;
    inited = true;
    L = l;
    arena = (char*)malloc(ARENA_CHUNK);
    arena_chunks.push_back(arena);
    void* rb = vm_alloc_pages(RET_BUF_CAP * sizeof(Val));
    ret_buf = rb ? (Val*)rb : (Val*)calloc(RET_BUF_CAP, sizeof(Val));
    obj_cache_cap = 2048;
    obj_cache = (ObjCacheEntry*)calloc(obj_cache_cap, sizeof(ObjCacheEntry));
    sud_cap = 256;
    sud_cache = (StaticUDEntry*)calloc(sud_cap, sizeof(StaticUDEntry));
    yield_buf.reserve(64);
    main_thread = alloc_thread(V_NIL, STACK_CAP, VARG_CAP);
    main_thread->status = TH_RUNNING;
    cur_thread = main_thread;
    load_thread(main_thread);
    use_jit = false; // Default to interpreter (NOJIT=1); enabled explicitly via set_jit_enabled(true)
    // Weak-value caches for VM->host Clos*, CFn, Box*, Thread* proxies, plus weak-k pure host fn cache
    auto make_weak_table = [&](LS* st, const char* mode) {
      int r = LUA_NOREF;
      FL_NOGC(st,
        lua_createtable(st, 0, 16);
        lua_createtable(st, 0, 1);
        lua_pushstring(st, mode);
        lua_setfield(st, -2, "__mode");
        lua_setmetatable(st, -2);
        r = luaL_ref(st, REG);
      );
      return r;
    };
    clos_proxy_cache_ref = make_weak_table(L, "v");
    FL_NOGC(L, lua_createtable(L, 0, 1); lua_pushcclosure(L, clos_pin_gc, 0); lua_setfield(L, -2, "__gc"); clos_pin_mt_ref = luaL_ref(L, REG));

    cfn_proxy_cache_ref = make_weak_table(L, "v");

    box_proxy_cache_ref = make_weak_table(L, "v");
    FL_NOGC(L, lua_createtable(L, 0, 1); lua_pushcclosure(L, box_pin_gc, 0); lua_setfield(L, -2, "__gc"); box_pin_mt_ref = luaL_ref(L, REG));

    thread_proxy_cache_ref = make_weak_table(L, "v");
    thread_pin_tab_ref = make_weak_table(L, "k");
    FL_NOGC(L, lua_createtable(L, 0, 1); lua_pushcclosure(L, thread_pin_gc, 0); lua_setfield(L, -2, "__gc"); thread_pin_mt_ref = luaL_ref(L, REG));

    pure_fn_cache_ref = make_weak_table(L, "k");
    FL_NOGC(L, lua_createtable(L, 0, 64); host_str_pin_ref = luaL_ref(L, REG));
    FL_NOGC(L, lua_pushlstring(L, "__index", 7); host_str_index_ref = luaL_ref(L, REG));
    host_sentinel_mt = alloc_tab(0, 0);

    S_call = intern_const("call"); S_get_field = intern_const("get_field"); S_get_address = intern_const("get_address");
    S_get_type_definition = intern_const("get_type_definition"); S_get_size = intern_const("get_size");
    S_get_element = intern_const("get_element"); S_get_position = intern_const("get_position");
    S_x = intern_const("x"); S_y = intern_const("y"); S_z = intern_const("z"); S_w = intern_const("w");
    S_length = intern_const("length");
    S_get_full_name = intern_const("get_full_name"); S_get_method = intern_const("get_method");
    S_get_methods = intern_const("get_methods"); S_get_fields = intern_const("get_fields");
    S_get_name = intern_const("get_name"); S_get_return_type = intern_const("get_return_type");
    S_is_static = intern_const("is_static"); S_get_num_params = intern_const("get_num_params");
    S_get_param_types = intern_const("get_param_types");
    S_get_type = intern_const("get_type"); S_get_data = intern_const("get_data");
    S_mm_index = intern_const("__index"); S_mm_newindex = intern_const("__newindex"); S_mm_call = intern_const("__call");
    S_mm_tostring = intern_const("__tostring"); S_mm_len = intern_const("__len"); S_mm_pairs = intern_const("__pairs");
    S_mm_eq = intern_const("__eq"); S_mm_lt = intern_const("__lt"); S_mm_le = intern_const("__le");
    S_mm_add = intern_const("__add"); S_mm_sub = intern_const("__sub"); S_mm_mul = intern_const("__mul");
    S_mm_mod = intern_const("__mod"); S_mm_pow = intern_const("__pow"); S_mm_div = intern_const("__div"); S_mm_idiv = intern_const("__idiv");
    S_mm_band = intern_const("__band"); S_mm_bor = intern_const("__bor"); S_mm_bxor = intern_const("__bxor");
    S_mm_shl = intern_const("__shl"); S_mm_shr = intern_const("__shr"); S_mm_unm = intern_const("__unm"); S_mm_bnot = intern_const("__bnot");
    S_mm_concat = intern_const("__concat"); S_mm_gc = intern_const("__gc"); S_mm_mode = intern_const("__mode");
    S_mm_close = intern_const("__close"); S_mm_metatable = intern_const("__metatable"); S_mm_name = intern_const("__name");
    S_nil = intern_const("nil"); S_boolean = intern_const("boolean"); S_number = intern_const("number");
    S_string = intern_const("string"); S_table = intern_const("table"); S_function = intern_const("function");
    S_userdata = intern_const("userdata"); S_thread = intern_const("thread"); S_true = intern_const("true"); S_false = intern_const("false");
    S_empty = intern_const(""); S_integer = intern_const("integer"); S_float = intern_const("float");
    S_json = intern_const("json"); S_fs = intern_const("fs"); S_imgui = intern_const("imgui");
    S_load_file = intern_const("load_file"); S_dump_file = intern_const("dump_file");
    S_load_string = intern_const("load_string"); S_dump_string = intern_const("dump_string");
    S_glob = intern_const("glob"); S_combo = intern_const("combo");

    // Capture host string & math functions for fallback
    FL_NOGC(L,
      lua_getglobal(L, "string");
      const char* sfn[8] = {"find", "match", "gmatch", "gsub", "format", "pack", "unpack", "packsize"};
      for (int i = 0; i < 8; i++) { lua_getfield(L, -1, sfn[i]); host_str_refs[i] = luaL_ref(L, REG); }
      pop(L, 1);
      lua_getglobal(L, "math");
      const char* mfn[2] = {"random", "randomseed"};
      for (int i = 0; i < 2; i++) { lua_getfield(L, -1, mfn[i]); host_math_refs[i] = luaL_ref(L, REG); }
      pop(L, 1);
    );

    G = alloc_tab(0, 64);
    G->is_env = true;
    auto setg = [&](const char* k, Val v) { tab_set_str(G, make_str(k), v); };
    auto sett = [&](Tab* t, const char* k, Val v) { tab_set_str(t, make_str(k), v); };

    setg("_G", make_ptr(TAG_TAB, G));
    setg("_VERSION", make_str("Lua 5.4"));
    setg("pcall", make_cfn(NF_PCALL));
    setg("xpcall", make_cfn(NF_XPCALL));
    setg("error", make_cfn(NF_ERROR));
    setg("assert", make_cfn(NF_ASSERT));
    setg("type", make_cfn(NF_TYPE));
    setg("tostring", make_cfn(NF_TOSTRING));
    setg("tonumber", make_cfn(NF_TONUMBER));
    setg("pairs", make_cfn(NF_PAIRS));
    setg("ipairs", make_cfn(NF_IPAIRS));
    setg("next", make_cfn(NF_NEXT));
    setg("select", make_cfn(NF_SELECT));
    setg("rawget", make_cfn(NF_RAWGET));
    setg("rawset", make_cfn(NF_RAWSET));
    setg("rawequal", make_cfn(NF_RAWEQUAL));
    setg("rawlen", make_cfn(NF_RAWLEN));
    setg("getmetatable", make_cfn(NF_GETMT));
    setg("setmetatable", make_cfn(NF_SETMT));
    setg("print", make_cfn(NF_PRINT));
    setg("collectgarbage", make_cfn(NF_COLLECTGARBAGE));
    setg("loadfile", make_cfn(NF_LOADFILE));
    setg("load", make_cfn(NF_LOAD));
    setg("require", make_cfn(NF_REQUIRE));

    Tab* mt_math = alloc_tab(0, 32);
    sett(mt_math, "abs", make_cfn(NF_MATH_ABS)); sett(mt_math, "sqrt", make_cfn(NF_MATH_SQRT));
    sett(mt_math, "sin", make_cfn(NF_MATH_SIN)); sett(mt_math, "cos", make_cfn(NF_MATH_COS));
    sett(mt_math, "tan", make_cfn(NF_MATH_TAN)); sett(mt_math, "asin", make_cfn(NF_MATH_ASIN));
    sett(mt_math, "acos", make_cfn(NF_MATH_ACOS)); sett(mt_math, "atan", make_cfn(NF_MATH_ATAN));
    sett(mt_math, "rad", make_cfn(NF_MATH_RAD)); sett(mt_math, "deg", make_cfn(NF_MATH_DEG));
    sett(mt_math, "floor", make_cfn(NF_MATH_FLOOR)); sett(mt_math, "ceil", make_cfn(NF_MATH_CEIL));
    sett(mt_math, "min", make_cfn(NF_MATH_MIN)); sett(mt_math, "max", make_cfn(NF_MATH_MAX));
    sett(mt_math, "fmod", make_cfn(NF_MATH_FMOD)); sett(mt_math, "modf", make_cfn(NF_MATH_MODF));
    sett(mt_math, "exp", make_cfn(NF_MATH_EXP)); sett(mt_math, "log", make_cfn(NF_MATH_LOG));
    sett(mt_math, "tointeger", make_cfn(NF_MATH_TOINT)); sett(mt_math, "type", make_cfn(NF_MATH_TYPE));
    sett(mt_math, "ult", make_cfn(NF_MATH_ULT));
    sett(mt_math, "random", make_cfn(NF_MATH_RANDOM)); sett(mt_math, "randomseed", make_cfn(NF_MATH_RANDOMSEED));
    sett(mt_math, "huge", make_flt(HUGE_VAL)); sett(mt_math, "pi", make_flt(3.14159265358979323846));
    sett(mt_math, "maxinteger", make_int(LLONG_MAX)); sett(mt_math, "mininteger", make_int(LLONG_MIN));
    setg("math", make_ptr(TAG_TAB, mt_math));

    Tab* mt_tab = alloc_tab(0, 16);
    sett(mt_tab, "insert", make_cfn(NF_TAB_INSERT)); sett(mt_tab, "remove", make_cfn(NF_TAB_REMOVE));
    sett(mt_tab, "concat", make_cfn(NF_TAB_CONCAT)); sett(mt_tab, "sort", make_cfn(NF_TAB_SORT));
    sett(mt_tab, "move", make_cfn(NF_TAB_MOVE)); sett(mt_tab, "pack", make_cfn(NF_TAB_PACK));
    sett(mt_tab, "unpack", make_cfn(NF_TAB_UNPACK));
    setg("table", make_ptr(TAG_TAB, mt_tab));

    string_tab = alloc_tab(0, 16);
    sett(string_tab, "lower", make_cfn(NF_STR_LOWER)); sett(string_tab, "upper", make_cfn(NF_STR_UPPER));
    sett(string_tab, "sub", make_cfn(NF_STR_SUB)); sett(string_tab, "byte", make_cfn(NF_STR_BYTE));
    sett(string_tab, "char", make_cfn(NF_STR_CHAR)); sett(string_tab, "len", make_cfn(NF_STR_LEN));
    sett(string_tab, "rep", make_cfn(NF_STR_REP)); sett(string_tab, "reverse", make_cfn(NF_STR_REVERSE));
    sett(string_tab, "find", make_cfn(NF_STR_FIND)); sett(string_tab, "match", make_cfn(NF_STR_MATCH));
    sett(string_tab, "gmatch", make_cfn(NF_STR_GMATCH)); sett(string_tab, "gsub", make_cfn(NF_STR_GSUB));
    sett(string_tab, "format", make_cfn(NF_STR_FORMAT));
    sett(string_tab, "pack", make_cfn(NF_STR_PACK)); sett(string_tab, "unpack", make_cfn(NF_STR_UNPACK));
    sett(string_tab, "packsize", make_cfn(NF_STR_PACKSIZE));
    setg("string", make_ptr(TAG_TAB, string_tab));
    string_mt = alloc_tab(0, 4);
    tab_set_str(string_mt, make_ptr(TAG_STR, S_mm_index), make_ptr(TAG_TAB, string_tab));

    Tab* mt_os = alloc_tab(0, 16);
    sett(mt_os, "clock", make_cfn(NF_OS_CLOCK)); sett(mt_os, "getenv", make_cfn(NF_OS_GETENV));
    sett(mt_os, "time", make_cfn(NF_OS_TIME)); sett(mt_os, "difftime", make_cfn(NF_OS_DIFFTIME));
    sett(mt_os, "date", make_cfn(NF_OS_DATE)); sett(mt_os, "remove", make_cfn(NF_OS_REMOVE));
    sett(mt_os, "rename", make_cfn(NF_OS_RENAME));
    setg("os", make_ptr(TAG_TAB, mt_os));

    Tab* mt_dbg = alloc_tab(0, 16);
    FL_NOGC(L, lua_getglobal(L, "debug"));
    if (lua_type(L, -1) == TTAB) {
      int tidx = lua_gettop(L);
      lua_pushnil(L);
      while (lua_next(L, tidx)) {
        Val k = from_host(L, -2);
        Val v = from_host(L, -1);
        tab_rawset(mt_dbg, k, v);
        pop(L, 1);
      }
    }
    pop(L, 1);
    sett(mt_dbg, "traceback", make_cfn(NF_DEBUG_TRACEBACK));
    sett(mt_dbg, "getinfo", make_cfn(NF_DEBUG_GETINFO));
    setg("debug", make_ptr(TAG_TAB, mt_dbg));

    Tab* mt_co = alloc_tab(0, 16);
    sett(mt_co, "create", make_cfn(NF_CO_CREATE)); sett(mt_co, "resume", make_cfn(NF_CO_RESUME));
    sett(mt_co, "yield", make_cfn(NF_CO_YIELD)); sett(mt_co, "wrap", make_cfn(NF_CO_WRAP));
    sett(mt_co, "status", make_cfn(NF_CO_STATUS)); sett(mt_co, "running", make_cfn(NF_CO_RUNNING));
    sett(mt_co, "isyieldable", make_cfn(NF_CO_ISYIELDABLE)); sett(mt_co, "close", make_cfn(NF_CO_CLOSE));
    setg("coroutine", make_ptr(TAG_TAB, mt_co));

    // Fast vector/quaternion constructors ONLY if startup probe confirmed genuine C constructors & metatables
    if (rf.vec_fast_ok) {
      if (rf.t_v3 && rf.r_v3_new != LUA_NOREF) { Tab* tv3 = alloc_tab(0, 4); sett(tv3, "new", make_cfn(NF_V3_NEW)); setg("Vector3f", make_ptr(TAG_TAB, tv3)); }
      if (rf.t_v4 && rf.r_v4_new != LUA_NOREF) { Tab* tv4 = alloc_tab(0, 4); sett(tv4, "new", make_cfn(NF_V4_NEW)); setg("Vector4f", make_ptr(TAG_TAB, tv4)); }
      if (rf.t_q  && rf.r_q_new  != LUA_NOREF) { Tab* tq  = alloc_tab(0, 4); sett(tq,  "new", make_cfn(NF_Q_NEW));  setg("Quaternion", make_ptr(TAG_TAB, tq)); }
    }
    // Map original host stdlib table pointers -> VM stdlib tables so require("string") == string, etc.
    host_stdlib_tab_to_vm.clear();
    {
      const struct { const char* name; Val v; } stdtabs[] = {
        {"_G", make_ptr(TAG_TAB, G)},
        {"math", make_ptr(TAG_TAB, mt_math)},
        {"table", make_ptr(TAG_TAB, mt_tab)},
        {"string", make_ptr(TAG_TAB, string_tab)},
        {"os", make_ptr(TAG_TAB, mt_os)},
        {"debug", make_ptr(TAG_TAB, mt_dbg)},
        {"coroutine", make_ptr(TAG_TAB, mt_co)},
      };
      for (const auto& st : stdtabs) {
        FL_NOGC(L, lua_getglobal(L, st.name));
        if (lua_type(L, -1) == TTAB) {
          host_stdlib_tab_to_vm[lua_topointer(L, -1)] = st.v;
        }
        pop(L, 1);
      }
    }
    // Record all VM built-in stdlib globals so user/shared globals always read & write host _G directly (zero split!).
    stdlib_globals.clear();
    for (uint32_t i = 0; i < G->hcap; i++) {
      if (is_str(G->entries[i].key) && G->entries[i].val != V_NIL) {
        Str* sk = as_str(G->entries[i].key);
        if (sk->gen != 3 && sk->age != 255) { sk->age = 255; pinned_strs.push_back(sk); }
        stdlib_globals.insert(sk);
      }
    }
    // `sdk` stays on host _G (imported dynamically via global miss), so all real REFramework SDK functions & BREAK probes work naturally.
  }
};

static int VM_REG_KEY = 0;
struct VMHolder { VM* vm; };
static VM* get_vm(LS* L) {
  lua_rawgetp(L, REG, &VM_REG_KEY);
  VMHolder* h = (VMHolder*)lua_touserdata(L, -1);
  pop(L, 1);
  return h ? h->vm : nullptr;
}
static int vm_holder_gc(LS* L) {
  VMHolder* h = (VMHolder*)lua_touserdata(L, 1);
  if (h && h->vm) {
    h->vm->run_close_finalizers();
    h->vm->closing = true;
    delete h->vm;
    h->vm = nullptr;
  }
  return 0;
}

// ---- Native x86-64 Assembler & Lua 5.5 Bytecode JIT Compiler ----
struct Asm {
  uint8_t* buf;
  size_t pos;
  size_t cap;
  enum Reg : uint8_t { RAX=0, RCX=1, RDX=2, RBX=3, RSP=4, RBP=5, RSI=6, RDI=7, R8=8, R9=9, R10=10, R11=11, R12=12, R13=13, R14=14, R15=15 };
  enum CC : uint8_t { CC_B=2, CC_AE=3, CC_E=4, CC_NE=5, CC_BE=6, CC_A=7, CC_P=0xA, CC_NP=0xB, CC_L=0xC, CC_GE=0xD, CC_LE=0xE, CC_G=0xF };

  inline void e8(uint8_t b) { buf[pos++] = b; }
  inline void e32(uint32_t v) { memcpy(buf + pos, &v, 4); pos += 4; }
  inline void e64(uint64_t v) { memcpy(buf + pos, &v, 8); pos += 8; }
  inline void rex(bool w, int r, int x, int b) {
    uint8_t v = 0x40 | (w ? 8 : 0) | ((r >> 3) << 2) | ((x >> 3) << 1) | (b >> 3);
    if (v != 0x40) e8(v);
  }
  inline void modrm_rr(int r, int rm) { e8(0xC0 | ((r & 7) << 3) | (rm & 7)); }
  inline void modrm_mem(int r, int base, int32_t disp) {
    int rm = base & 7;
    int mod = (disp == 0 && rm != 5) ? 0 : ((disp >= -128 && disp <= 127) ? 1 : 2);
    e8((mod << 6) | ((r & 7) << 3) | rm);
    if (rm == 4) e8(0x24);
    if (mod == 1) e8((uint8_t)(int8_t)disp);
    else if (mod == 2) e32((uint32_t)disp);
  }
  inline void modrm_sib(int r, int base, int idx, int scale_sh, int32_t disp) {
    int b = base & 7, x = idx & 7;
    int mod = (disp == 0 && b != 5) ? 0 : ((disp >= -128 && disp <= 127) ? 1 : 2);
    e8((mod << 6) | ((r & 7) << 3) | 4);
    e8((scale_sh << 6) | (x << 3) | b);
    if (mod == 1) e8((uint8_t)(int8_t)disp);
    else if (mod == 2) e32((uint32_t)disp);
  }

  void push_r(int r) { if (r >= 8) e8(0x41); e8(0x50 | (r & 7)); }
  void pop_r(int r)  { if (r >= 8) e8(0x41); e8(0x58 | (r & 7)); }
  void ret() { e8(0xC3); }
  void cdqe() { e8(0x48); e8(0x98); }

  void mov_rr(int d, int s) { rex(1, s, 0, d); e8(0x89); modrm_rr(s, d); }
  void mov_ri64(int d, uint64_t imm) { rex(1, 0, 0, d); e8(0xB8 | (d & 7)); e64(imm); }
  void mov_ri32(int d, uint32_t imm) { if (d >= 8) e8(0x41); e8(0xB8 | (d & 7)); e32(imm); }
  void mov_ri32s(int d, int32_t imm) { rex(1, 0, 0, d); e8(0xC7); modrm_rr(0, d); e32((uint32_t)imm); }
  void mov_rm(int d, int base, int32_t disp) { rex(1, d, 0, base); e8(0x8B); modrm_mem(d, base, disp); }
  void mov_mr(int base, int32_t disp, int s) { rex(1, s, 0, base); e8(0x89); modrm_mem(s, base, disp); }
  void mov32_rm(int d, int base, int32_t disp) { rex(0, d, 0, base); e8(0x8B); modrm_mem(d, base, disp); }
  void mov32_mr(int base, int32_t disp, int s) { rex(0, s, 0, base); e8(0x89); modrm_mem(s, base, disp); }
  void mov32_mi(int base, int32_t disp, uint32_t imm) { rex(0, 0, 0, base); e8(0xC7); modrm_mem(0, base, disp); e32(imm); }
  void movzx8_rm(int d, int base, int32_t disp) { rex(0, d, 0, base); e8(0x0F); e8(0xB6); modrm_mem(d, base, disp); }
  void mov8_mi(int base, int32_t disp, uint8_t imm) { rex(0, 0, 0, base); e8(0xC6); modrm_mem(0, base, disp); e8(imm); }
  void cmp8_mi(int base, int32_t disp, uint8_t imm) { rex(0, 0, 0, base); e8(0x80); modrm_mem(7, base, disp); e8(imm); }
  void cmp_mi0(int base, int32_t disp) { rex(1, 0, 0, base); e8(0x83); modrm_mem(7, base, disp); e8(0); }
  void lea_rm(int d, int base, int32_t disp) { rex(1, d, 0, base); e8(0x8D); modrm_mem(d, base, disp); }
  void lea_sib8(int d, int base, int idx, int32_t disp) { rex(1, d, idx, base); e8(0x8D); modrm_sib(d, base, idx, 3, disp); }
  void mov_rm_sib(int d, int base, int idx, int scale_sh, int32_t disp) { rex(1, d, idx, base); e8(0x8B); modrm_sib(d, base, idx, scale_sh, disp); }
  void mov_mr_sib(int base, int idx, int scale_sh, int32_t disp, int s) { rex(1, s, idx, base); e8(0x89); modrm_sib(s, base, idx, scale_sh, disp); }
  void cmp_mr_sib(int base, int idx, int scale_sh, int32_t disp, int r) { rex(1, r, idx, base); e8(0x39); modrm_sib(r, base, idx, scale_sh, disp); }

  void alu_rr(uint8_t op, int d, int s) { rex(1, s, 0, d); e8(op); modrm_rr(s, d); }
  void add_rr(int d, int s) { alu_rr(0x01, d, s); }
  void sub_rr(int d, int s) { alu_rr(0x29, d, s); }
  void and_rr(int d, int s) { alu_rr(0x21, d, s); }
  void or_rr(int d, int s)  { alu_rr(0x09, d, s); }
  void xor_rr(int d, int s) { alu_rr(0x31, d, s); }
  void cmp_rr(int d, int s) { alu_rr(0x39, d, s); }
  void test_rr(int d, int s){ alu_rr(0x85, d, s); }
  void cmovne_rr(int d, int s) { rex(1, d, 0, s); e8(0x0F); e8(0x45); modrm_rr(d, s); }
  void cmp32_rr(int d, int s) { rex(0, s, 0, d); e8(0x39); modrm_rr(s, d); }
  void cmp32_rm(int d, int base, int32_t disp) { rex(0, d, 0, base); e8(0x3B); modrm_mem(d, base, disp); }
  void alu_ri(int ext, int d, int32_t imm, bool w = true) {
    rex(w, 0, 0, d);
    if (imm >= -128 && imm <= 127) { e8(0x83); modrm_rr(ext, d); e8((uint8_t)(int8_t)imm); }
    else { e8(0x81); modrm_rr(ext, d); e32((uint32_t)imm); }
  }
  void add_ri(int d, int32_t imm) { alu_ri(0, d, imm, true); }
  void sub_ri(int d, int32_t imm) { alu_ri(5, d, imm, true); }
  void cmp_ri(int d, int32_t imm) { alu_ri(7, d, imm, true); }
  void cmp32_ri(int d, int32_t imm) { alu_ri(7, d, imm, false); }
  void imul_rr(int d, int s) { rex(1, d, 0, s); e8(0x0F); e8(0xAF); modrm_rr(d, s); }
  void neg_r(int d) { rex(1, 0, 0, d); e8(0xF7); modrm_rr(3, d); }
  void shl_ri(int d, uint8_t n) { rex(1, 0, 0, d); e8(0xC1); modrm_rr(4, d); e8(n); }
  void shl_r_cl(int d) { rex(1, 0, 0, d); e8(0xD3); modrm_rr(4, d); }
  void shr_ri(int d, uint8_t n) { rex(1, 0, 0, d); e8(0xC1); modrm_rr(5, d); e8(n); }
  void sar_ri(int d, uint8_t n) { rex(1, 0, 0, d); e8(0xC1); modrm_rr(7, d); e8(n); }
  void btr_ri(int d, uint8_t n) { rex(1, 0, 0, d); e8(0x0F); e8(0xBA); modrm_rr(6, d); e8(n); }
  void btc_ri(int d, uint8_t n) { rex(1, 0, 0, d); e8(0x0F); e8(0xBA); modrm_rr(7, d); e8(n); }
  void bt_rr(int d, int s) { rex(1, s, 0, d); e8(0x0F); e8(0xA3); modrm_rr(s, d); }
  void inc_m64(int base, int32_t disp) { rex(1, 0, 0, base); e8(0xFF); modrm_mem(0, base, disp); }
  void inc_m32(int base, int32_t disp) { rex(0, 0, 0, base); e8(0xFF); modrm_mem(0, base, disp); }
  void dec_m32(int base, int32_t disp) { rex(0, 0, 0, base); e8(0xFF); modrm_mem(1, base, disp); }
  void cmp_rm(int d, int base, int32_t disp) { rex(1, d, 0, base); e8(0x3B); modrm_mem(d, base, disp); }
  void mov64_mi0(int base, int32_t disp) { rex(1, 0, 0, base); e8(0xC7); modrm_mem(0, base, disp); e32(0); }
  void cmp32_mi(int base, int32_t disp, int32_t imm) { rex(0, 0, 0, base); e8(0x81); modrm_mem(7, base, disp); e32((uint32_t)imm); }
  size_t lea_rm_disp32_ph(int d, int base) {
    rex(1, d, 0, base); e8(0x8D);
    int rm = base & 7;
    e8((2 << 6) | ((d & 7) << 3) | rm);
    if (rm == 4) e8(0x24);
    size_t ph = pos; e32(0); return ph;
  }
  void patch_imm32(size_t ph, int32_t val) { memcpy(buf + ph, &val, 4); }
  void jmp_r(int r) { if (r >= 8) e8(0x41); e8(0xFF); modrm_rr(4, r); }
  void call_r(int r) { if (r >= 8) e8(0x41); e8(0xFF); modrm_rr(2, r); }
  void prep_arg7(int r) {
    #ifndef _WIN32
    sub_ri(RSP, 16);
    mov_mr(RSP, 0, r);
    #else
    mov_mr(RSP, 48, r);
    #endif
  }
  void done_arg7() {
    #ifndef _WIN32
    add_ri(RSP, 16);
    #endif
  }
  template<class F> void call_fn(F fn) {
    #ifndef _WIN32
    mov_ri64(R10, (uint64_t)(uintptr_t)fn); call_r(R10);
    #else
    // SysV (RDI,RSI,RDX,RCX,R8,R9,[arg7 at RSP+48]) -> Win64 (RCX,RDX,R8,R9,[RSP+32],[RSP+40],[RSP+48])
    // Frame prologue pre-allocates 64B outgoing call area at [RSP+0..63] so RSP never changes after prologue!
    mov_mr(RSP, 32, R8);
    mov_mr(RSP, 40, R9);
    mov_rr(R9, RCX);
    mov_rr(R8, RDX);
    mov_rr(RDX, RSI);
    mov_rr(RCX, RDI);
    mov_ri64(R10, (uint64_t)(uintptr_t)fn);
    call_r(R10);
    #endif
  }
  void call_c_r10() {
    #ifndef _WIN32
    call_r(R10);
    #else
    mov_mr(RSP, 32, R8);
    mov_mr(RSP, 40, R9);
    mov_rr(R9, RCX);
    mov_rr(R8, RDX);
    mov_rr(RDX, RSI);
    mov_rr(RCX, RDI);
    call_r(R10);
    #endif
  }

  size_t jmp_ph() { e8(0xE9); size_t p = pos; e32(0); return p; }
  size_t jcc_ph(CC cc) { e8(0x0F); e8(0x80 | cc); size_t p = pos; e32(0); return p; }
  void patch(size_t ph, size_t target) { int32_t rel = (int32_t)((intptr_t)target - (intptr_t)(ph + 4)); memcpy(buf + ph, &rel, 4); }
  void patch_here(size_t ph) { patch(ph, pos); }
  void jmp_to(size_t target) { size_t ph = jmp_ph(); patch(ph, target); }
  void jcc_to(CC cc, size_t target) { size_t ph = jcc_ph(cc); patch(ph, target); }

  // SSE2 (xmm0..xmm7)
  void movq_xr(int x, int r) { e8(0x66); rex(1, x, 0, r); e8(0x0F); e8(0x6E); modrm_rr(x, r); }
  void movq_rx(int r, int x) { e8(0x66); rex(1, x, 0, r); e8(0x0F); e8(0x7E); modrm_rr(x, r); }
  void movsd_xm(int x, int base, int32_t disp) { e8(0xF2); rex(0, x, 0, base); e8(0x0F); e8(0x10); modrm_mem(x, base, disp); }
  void movsd_mx(int base, int32_t disp, int x) { e8(0xF2); rex(0, x, 0, base); e8(0x0F); e8(0x11); modrm_mem(x, base, disp); }
  void cvtss2sd_xm(int x, int base, int32_t disp) { e8(0xF3); rex(0, x, 0, base); e8(0x0F); e8(0x5A); modrm_mem(x, base, disp); }
  void cvtsd2ss_xx(int d, int s) { e8(0xF2); rex(0, d, 0, s); e8(0x0F); e8(0x5A); modrm_rr(d, s); }
  void movss_mx(int base, int32_t disp, int x) { e8(0xF3); rex(0, x, 0, base); e8(0x0F); e8(0x11); modrm_mem(x, base, disp); }
  void cvtsi2sd_xr(int x, int r) { e8(0xF2); rex(1, x, 0, r); e8(0x0F); e8(0x2A); modrm_rr(x, r); }
  void addsd(int d, int s) { e8(0xF2); e8(0x0F); e8(0x58); modrm_rr(d, s); }
  void subsd(int d, int s) { e8(0xF2); e8(0x0F); e8(0x5C); modrm_rr(d, s); }
  void mulsd(int d, int s) { e8(0xF2); e8(0x0F); e8(0x59); modrm_rr(d, s); }
  void divsd(int d, int s) { e8(0xF2); e8(0x0F); e8(0x5E); modrm_rr(d, s); }
  void sqrtsd(int d, int s){ e8(0xF2); e8(0x0F); e8(0x51); modrm_rr(d, s); }
  void ucomisd(int a, int b) { e8(0x66); e8(0x0F); e8(0x2E); modrm_rr(a, b); }
  void movups_xm(int x, int base, int32_t disp) { rex(0, x, 0, base); e8(0x0F); e8(0x10); modrm_mem(x, base, disp); }
  void movups_mx(int base, int32_t disp, int x) { rex(0, x, 0, base); e8(0x0F); e8(0x11); modrm_mem(x, base, disp); }
  void punpcklqdq(int d, int s) { e8(0x66); rex(0, d, 0, s); e8(0x0F); e8(0x6C); modrm_rr(d, s); }
};

// ---- C++ runtime helpers called from JIT code ----
struct JitRipGuard {
  VM* vm;
  VM::CallSeg seg{};
  __attribute__((always_inline)) JitRipGuard(VM* v, void* rip) : vm(v) {
    seg.prev = v->cur_seg;
    seg.kind = VM::SEG_JIT;
    seg.leaf_rip = (uintptr_t)rip;
    seg.leaf_rbp = v->jit_rbp;
    v->cur_seg = &seg;
  }
  __attribute__((always_inline)) ~JitRipGuard() { vm->cur_seg = seg.prev; }
};
static __attribute__((noinline)) void jit_gc_safepoint(VM* vm, Val* frame_top) {
  JitRipGuard _jrg(vm, __builtin_return_address(0));
  if (vm->in_gc || vm->gc_stopped || vm->young_allocs < vm->young_threshold) return;
  Val* saved_top = vm->top;
  if (frame_top > vm->top) vm->top = frame_top;
  vm->gc_minor();
  vm->top = saved_top;
}
static __attribute__((noinline)) void jit_close_upvs(VM* vm, Val* base) { JitRipGuard _jrg(vm, __builtin_return_address(0)); vm->close_upvs(base, false); }
static __attribute__((noinline)) void jit_close_upvs_err(VM* vm, Val* base) { JitRipGuard _jrg(vm, __builtin_return_address(0)); vm->close_upvs(base, true); }
static __attribute__((noinline)) void jit_tbc(VM* vm, Val* slot) { JitRipGuard _jrg(vm, __builtin_return_address(0)); vm->new_tbc(slot); }
static __attribute__((noinline)) void jit_enter_vararg(VM* vm, Val* base, int nargs, int np, int64_t* slots) {
  JitRipGuard _jrg(vm, __builtin_return_address(0));
  // slots[0]=nvararg, slots[1]=varg_off, slots[2]=saved_varg_top (rbp-72, rbp-64, rbp-56)
  uint32_t svt = vm->varg_top;
  slots[2] = (int64_t)svt;
  slots[1] = (int64_t)svt;
  if (nargs > np) {
    int nv = nargs - np;
    if (svt + (uint32_t)nv >= vm->varg_cap) {
      slots[0] = 0;
      vm->raise("stack overflow");
      return;
    }
    slots[0] = nv;
    for (int i = 0; i < nv; i++) vm->vargs[svt + i] = base[np + i];
    vm->varg_top = svt + nv;
  } else {
    slots[0] = 0;
    for (int i = nargs; i < np; i++) base[i] = V_NIL;
  }
}
static __attribute__((noinline)) Val* jit_vararg(VM* vm, Val* base, uint32_t a, uint32_t c, int64_t varg_off, int64_t nvararg) {
  JitRipGuard _jrg(vm, __builtin_return_address(0));
  int want = (int)c - 1;
  if (want < 0) {
    if (base + a + nvararg >= vm->stack_lim) { vm->raise("stack overflow"); return base + a; }
    for (int64_t i = 0; i < nvararg; i++) base[a + i] = vm->vargs[varg_off + i];
    return base + a + nvararg;
  }
  int64_t m = nvararg < want ? nvararg : want;
  for (int64_t i = 0; i < m; i++) base[a + i] = vm->vargs[varg_off + i];
  for (int64_t i = m; i < want; i++) base[a + i] = V_NIL;
  return nullptr;
}
static Val jit_getvarg(VM* vm, Val kv, int64_t varg_off, int64_t nvararg) {
  if (vm->is_int(kv)) {
    int64_t i = vm->as_int(kv);
    return (i >= 1 && i <= nvararg) ? vm->vargs[varg_off + i - 1] : V_NIL;
  }
  return V_NIL;
}
static Tab* jit_alloc_tab8(VM* vm) { return vm->alloc_tab(0, 8); }
static Val jit_newtable(VM* vm, uint32_t vc, uint32_t hcap) { Tab* t = vm->alloc_tab(vc, hcap); if (vc > 8) vm->tab_exact_arr(t, vc); return make_ptr(TAG_TAB, t); }
static __attribute__((noinline)) int jit_call_host_field(VM* vm, int host_ref, Str* field, Val* args, int ca, Val* dst, int cr) {
  JitRipGuard _jrg(vm, __builtin_return_address(0));
  return vm->call_host_field(host_ref, field, args, ca, dst, cr);
}
static __attribute__((noinline)) Val jit_getprop(VM* vm, Val obj, Val key, IC* ic) { JitRipGuard _jrg(vm, __builtin_return_address(0)); return vm->get_prop(obj, key, ic); }
static __attribute__((noinline)) void jit_ver_deopt(Proto* rp, Tab* t1, Tab* t2) {
  if ((t1 && t1->ver == 2) || (t2 && t2->ver == 2)) {
    if (rp && rp->jit_fn) { rp->jit_fn = nullptr; rp->tier = 1; rp->calls = 3; }
  }
}
static __attribute__((noinline)) void jit_tab_bump_ver_str(VM* vm, Tab* t, Val ks) {
  vm->tab_bump_ver_str_slow(t, ks);
}
static __attribute__((noinline)) void jit_setprop(VM* vm, Val obj, Val key, Val val, IC* ic) { JitRipGuard _jrg(vm, __builtin_return_address(0)); vm->set_prop(obj, key, val, ic); }
static __attribute__((noinline)) Val jit_geti_slow(VM* vm, Val obj, int64_t ci) { JitRipGuard _jrg(vm, __builtin_return_address(0)); return vm->get_prop(obj, vm->make_int(ci)); }
static __attribute__((noinline)) void jit_seti_slow(VM* vm, Val obj, int64_t bi, Val val) { JitRipGuard _jrg(vm, __builtin_return_address(0)); vm->set_prop(obj, vm->make_int(bi), val); }
static __attribute__((noinline)) Val jit_self_slow(VM* vm, Val obj, Val key, IC* ic) { JitRipGuard _jrg(vm, __builtin_return_address(0)); return vm->get_prop(obj, key, ic); }
static __attribute__((noinline)) int jit_obj_call_fast(VM* vm, Val* args, int ca, Val* dst, int cr, IC* ic) {
  JitRipGuard _jrg(vm, __builtin_return_address(0));
  return vm->call_native(NF_OBJ_CALL, args, ca, dst, cr, ic);
}
static __attribute__((noinline)) int jit_obj_field_fast(VM* vm, Val* args, int ca, Val* dst, int cr, IC* ic) {
  JitRipGuard _jrg(vm, __builtin_return_address(0));
  return vm->call_native(NF_OBJ_FIELD, args, ca, dst, cr, ic);
}
static __attribute__((noinline)) int jit_fd_data_fast(VM* vm, Val* args, int ca, Val* dst, int cr) {
  JitRipGuard _jrg(vm, __builtin_return_address(0));
  return vm->call_native(NF_FD_DATA, args, ca, dst, cr, nullptr);
}
static __attribute__((noinline)) int jit_pcall_cfn(VM* vm, Val fn, Val* args, int ca, Val* dst, int cr, IC* ic) {
  JitRipGuard _jrg(vm, __builtin_return_address(0));
  VM::CFrameGuard _cfg(vm);
  int inner_cr = cr < 0 ? -1 : (cr > 0 ? cr - 1 : 0);
  int got = vm->call_native((NativeId)as_cfn(fn), args, ca, (cr != 0 ? dst + 1 : nullptr), inner_cr, ic);
  if (__builtin_expect(vm->err, 0)) {
    Val ev = vm->err_val; vm->err = false; vm->err_val = V_NIL;
    if (cr != 0) {
      dst[0] = V_FALSE;
      if (cr < 0 || cr >= 2) dst[1] = ev;
      for (int k = 2; k < cr; k++) dst[k] = V_NIL;
    }
    return cr < 0 ? 2 : cr;
  }
  if (cr != 0) dst[0] = V_TRUE;
  return cr < 0 ? (1 + got) : cr;
}
static Val jit_v3_new(VM* vm, Val* args) {
  Val rv = V_NIL;
  vm->call_native(NF_V3_NEW, args, 3, &rv, 1, nullptr);
  return rv;
}
static Val jit_q_new(VM* vm, Val* args) {
  Val rv = V_NIL;
  vm->call_native(NF_Q_NEW, args, 4, &rv, 1, nullptr);
  return rv;
}
static __attribute__((noinline)) int jit_call_slow(VM* vm, Val fn, Val* args, int ca, Val* dst, int cr, IC* ic) {
  JitRipGuard _jrg(vm, __builtin_return_address(0));
  return vm->call_val(fn, args, ca, dst, cr, ic);
}
static __attribute__((noinline)) int jit_tailcall_slow(VM* vm, Val fn, Val* args, int ca, Val* dst, int cr, IC* ic) {
  JitRipGuard _jrg(vm, __builtin_return_address(0));
  if (is_clos(fn) && vm->call_depth >= 120) return vm->exec_clos(as_clos(fn), args, ca, dst, cr, false);
  return vm->call_val(fn, args, ca, dst, cr, ic);
}
static __attribute__((noinline)) Val jit_arith_slow(VM* vm, uint32_t op, Val a, Val b) { JitRipGuard _jrg(vm, __builtin_return_address(0)); return vm->arith_op(op, a, b); }
static __attribute__((noinline)) Val jit_len(VM* vm, Val vb) { JitRipGuard _jrg(vm, __builtin_return_address(0)); return vm->val_len(vb); }
static __attribute__((noinline)) void jit_concat(VM* vm, Val* base, uint32_t a, uint32_t n) { JitRipGuard _jrg(vm, __builtin_return_address(0)); vm->val_concat(base, a, n); }
static __attribute__((noinline)) int jit_val_eq(VM* vm, Val a, Val b) { JitRipGuard _jrg(vm, __builtin_return_address(0)); return vm->val_eq(a, b) ? 1 : 0; }
static __attribute__((noinline)) int jit_val_lt(VM* vm, Val a, Val b) { JitRipGuard _jrg(vm, __builtin_return_address(0)); return vm->val_lt(a, b) ? 1 : 0; }
static __attribute__((noinline)) int jit_val_le(VM* vm, Val a, Val b) { JitRipGuard _jrg(vm, __builtin_return_address(0)); return vm->val_le(a, b) ? 1 : 0; }
static __attribute__((noinline)) int jit_cmpi(VM* vm, uint32_t op_flags, Val va, int64_t sb) {
  JitRipGuard _jrg(vm, __builtin_return_address(0));
  return vm->val_cmp_imm(op_flags & 0xff, va, sb, (op_flags & 0x100) != 0) ? 1 : 0;
}
static __attribute__((noinline)) int jit_forprep_54(VM* vm, Val* base, uint32_t a) {
  JitRipGuard _jrg(vm, __builtin_return_address(0));
  Val ni, nl, ns;
  if (!vm->val_to_num(base[a], ni)) { vm->raise_fmt("bad 'for' initial value (number expected, got %s)", vm->type_name(base[a])); return 1; }
  if (!vm->val_to_num(base[a + 1], nl)) { vm->raise_fmt("bad 'for' limit (number expected, got %s)", vm->type_name(base[a + 1])); return 1; }
  if (!vm->val_to_num(base[a + 2], ns)) { vm->raise_fmt("bad 'for' step (number expected, got %s)", vm->type_name(base[a + 2])); return 1; }
  if (vm->is_int(ni) && vm->is_int(ns)) {
    int64_t init = vm->as_int(ni), step = vm->as_int(ns);
    if (step == 0) { vm->raise("'for' step is zero"); return 1; }
    int64_t lim;
    if (vm->is_int(nl)) lim = vm->as_int(nl);
    else {
      double fl = as_flt(nl);
      if (fl != fl) return 1;
      if (step > 0) { if (fl < -9223372036854775808.0) return 1; lim = (fl >= 9223372036854775808.0) ? LLONG_MAX : (int64_t)floor(fl); }
      else { if (fl >= 9223372036854775808.0) return 1; lim = (fl < -9223372036854775808.0) ? LLONG_MIN : (int64_t)ceil(fl); }
    }
    if ((step > 0 && init > lim) || (step < 0 && init < lim)) return 1;
    uint64_t cnt = (step > 0) ? (((uint64_t)lim - (uint64_t)init) / (uint64_t)step)
                              : (((uint64_t)init - (uint64_t)lim) / (uint64_t)(0ULL - (uint64_t)step));
    base[a] = vm->make_int(init);
    base[a + 1] = vm->make_int((int64_t)cnt);
    base[a + 2] = vm->make_int(step);
    base[a + 3] = vm->make_int(init);
    return 0;
  }
  double init = vm->to_num(ni), lim = vm->to_num(nl), step = vm->to_num(ns);
  if (step == 0.0) { vm->raise("'for' step is zero"); return 1; }
  if ((step > 0 ? init > lim : init < lim) || init != init || lim != lim) return 1;
  base[a] = make_flt(init);
  base[a + 1] = make_flt(lim);
  base[a + 2] = make_flt(step);
  base[a + 3] = make_flt(init);
  return 0;
}
static int jit_forloop_54_slow(VM* vm, Val* base, uint32_t a) {
  if (vm->is_int(base[a + 2])) {
    uint64_t cnt = (uint64_t)vm->as_int(base[a + 1]);
    if (cnt > 0) {
      base[a + 1] = vm->make_int((int64_t)(cnt - 1));
      Val vi = vm->make_int((int64_t)((uint64_t)vm->as_int(base[a]) + (uint64_t)vm->as_int(base[a + 2])));
      base[a] = vi; base[a + 3] = vi;
      return 1;
    }
    return 0;
  }
  double step = as_flt(base[a + 2]), lim = as_flt(base[a + 1]), idx = as_flt(base[a]) + step;
  if (step > 0 ? idx <= lim : idx >= lim) { Val vf = make_flt(idx); base[a] = vf; base[a + 3] = vf; return 1; }
  return 0;
}
static __attribute__((noinline)) void jit_tforcall_54(VM* vm, Val* base, uint32_t a, uint32_t c) {
  JitRipGuard _jrg(vm, __builtin_return_address(0));
  Val ca[2] = { base[a + 1], base[a + 2] };
  vm->call_val(base[a], ca, 2, &base[a + 4], (int)c, nullptr);
}
static __attribute__((noinline)) int jit_forprep(VM* vm, Val* base, uint32_t a) {
  JitRipGuard _jrg(vm, __builtin_return_address(0));
  Val ni, nl, ns;
  if (!vm->val_to_num(base[a], ni)) { vm->raise_fmt("bad 'for' initial value (number expected, got %s)", vm->type_name(base[a])); return 1; }
  if (!vm->val_to_num(base[a + 1], nl)) { vm->raise_fmt("bad 'for' limit (number expected, got %s)", vm->type_name(base[a + 1])); return 1; }
  if (!vm->val_to_num(base[a + 2], ns)) { vm->raise_fmt("bad 'for' step (number expected, got %s)", vm->type_name(base[a + 2])); return 1; }
  if (vm->is_int(ni) && vm->is_int(ns)) {
    int64_t init = vm->as_int(ni), step = vm->as_int(ns);
    if (step == 0) { vm->raise("'for' step is zero"); return 1; }
    int64_t lim;
    if (vm->is_int(nl)) lim = vm->as_int(nl);
    else {
      double fl = as_flt(nl);
      if (fl != fl) return 1;
      if (step > 0) { if (fl < -9223372036854775808.0) return 1; lim = (fl >= 9223372036854775808.0) ? LLONG_MAX : (int64_t)floor(fl); }
      else { if (fl >= 9223372036854775808.0) return 1; lim = (fl < -9223372036854775808.0) ? LLONG_MIN : (int64_t)ceil(fl); }
    }
    if ((step > 0 && init > lim) || (step < 0 && init < lim)) return 1;
    uint64_t cnt = (step > 0) ? (((uint64_t)lim - (uint64_t)init) / (uint64_t)step)
                              : (((uint64_t)init - (uint64_t)lim) / (uint64_t)(0ULL - (uint64_t)step));
    base[a] = vm->make_int((int64_t)cnt);
    base[a + 1] = vm->make_int(step);
    base[a + 2] = vm->make_int(init);
    return 0;
  }
  double init = vm->to_num(ni), lim = vm->to_num(nl), step = vm->to_num(ns);
  if (step == 0.0) { vm->raise("'for' step is zero"); return 1; }
  if ((step > 0 ? init > lim : init < lim) || init != init || lim != lim) return 1;
  base[a] = make_flt(lim);
  base[a + 1] = make_flt(step);
  base[a + 2] = make_flt(init);
  return 0;
}
static int jit_forloop_55_slow(VM* vm, Val* base, uint32_t a) {
  if (vm->is_int(base[a + 1])) {
    uint64_t cnt = (uint64_t)vm->as_int(base[a]);
    if (cnt > 0) {
      base[a] = vm->make_int((int64_t)(cnt - 1));
      base[a + 2] = vm->make_int((int64_t)((uint64_t)vm->as_int(base[a + 2]) + (uint64_t)vm->as_int(base[a + 1])));
      return 1;
    }
    return 0;
  }
  double step = as_flt(base[a + 1]), lim = as_flt(base[a]), idx = as_flt(base[a + 2]) + step;
  if (step > 0 ? idx <= lim : idx >= lim) { base[a + 2] = make_flt(idx); return 1; }
  return 0;
}
static __attribute__((noinline)) void jit_tforcall(VM* vm, Val* base, uint32_t a, uint32_t c) {
  JitRipGuard _jrg(vm, __builtin_return_address(0));
  Val ca[2] = { base[a + 1], base[a + 3] };
  vm->call_val(base[a], ca, 2, &base[a + 3], (int)c, nullptr);
}
static __attribute__((noinline)) int jit_ipairs_host(VM* vm, Tab* t, int64_t prev_i, Val* dst, uint32_t c) {
  Table* h = (Table*)t->host_ptr;
  if (!h || h->metatable) return 0;
  int64_t i = prev_i + 1;
  const TValue* tv = ((lua_Unsigned)i - 1u < h->alimit) ? &h->array[i - 1] : luaH_getint(h, i);
  Val v;
  if (!vm->decode_host_tval_fast(tv, v)) return 0;
  if (v == V_NIL) { dst[0] = V_NIL; if (c > 1) dst[1] = V_NIL; }
  else { dst[0] = vm->make_int(i); if (c > 1) dst[1] = v; }
  for (uint32_t k = 2; k < c; k++) dst[k] = V_NIL;
  return 1;
}
static void jit_wb_val(VM* vm, GCHdr* o, Val v) { vm->wb_val(o, v); }
static void jit_setlist(VM* vm, Val* base, uint32_t a, uint32_t n, uint32_t last, Val* cur_top) {
  if (n == 0) n = (uint32_t)(cur_top - (base + a + 1));
  Tab* t = as_tab(base[a]);
  if (last == 0 && n > 0 && (n > t->acap || t->acap == 8)) vm->tab_exact_arr(t, n); else if (last + n > t->acap) vm->tab_grow_arr(t, last + n);
  for (uint32_t i = 0; i < n; i++) { Val v = base[a + 1 + i]; t->arr[last + i] = v; vm->wb_val(t, v); }
  if (last + n > t->asize) t->asize = last + n;
}
static Val jit_closure(VM* vm, Proto* cp, Val* base, Upval** U) {
  Clos* nc = vm->alloc_clos(cp);
  for (uint32_t i = 0; i < cp->nup; i++) {
    if (cp->updescs[i].instack) nc->upvs[i] = vm->find_or_create_upv(&base[cp->updescs[i].idx]);
    else nc->upvs[i] = U[cp->updescs[i].idx];
  }
  return make_ptr(TAG_CLOS, nc);
}
static __attribute__((noinline)) void jit_errnnil(VM* vm) { JitRipGuard _jrg(vm, __builtin_return_address(0)); vm->raise("global already defined"); }
static __attribute__((noinline)) int jit_fallback_exec(VM* vm, Clos* cl, Val* args, Val* dst, int nret, int nargs) {
  JitRipGuard _jrg(vm, __builtin_return_address(0));
  if (args + nargs > vm->top) vm->top = args + nargs;
  return vm->exec_clos(cl, args, nargs, dst, nret, false);
}
static __attribute__((noinline)) int jit_stack_ovf_tail(VM* vm) {
  JitRipGuard _jrg(vm, __builtin_return_address(0));
  vm->raise("stack overflow");
  return 0;
}
static Val jit_tostring_int(VM* vm, int64_t x) { return make_ptr(TAG_STR, vm->int_to_str(x)); }

#ifdef _WIN32
void VM::init_win64_jit_trampoline() {
  // Emit shared Win64 UNWIND_INFO tables at jit_mem + [0..63] + 16-byte-aligned Win64 -> internal SysV entry trampoline
  // Win64 entry: RCX=fn, RDX=vm, R8=cl, R9=base, [rsp+40]=dst, [rsp+48]=nret, [rsp+56]=nargs
  Asm a{jit_mem, 0, JIT_CAP};
  using R = Asm::Reg;
  auto uwc = [](uint8_t off, uint8_t op, uint8_t info) -> uint16_t {
    return (uint16_t)off | ((uint16_t)(op & 0xF) << 8) | ((uint16_t)(info & 0xF) << 12);
  };
  // Offset 0: UW_LEAF (0 stack, 0 saved regs)
  struct { uint8_t vf, prolog, cnt, frm; } uw_leaf{1, 0, 0, 0};
  memcpy(jit_mem + 0, &uw_leaf, sizeof(uw_leaf));
  // Offset 8: UW_WIN64_ENTRY (push rbp [+1]; mov rbp,rsp [+4]; push rdi [+5]; push rsi [+6])
  struct { uint8_t vf, prolog, cnt, frm; uint16_t c[4]; } uw_entry{
    1, 6, 3, 0, { uwc(6, 0, 6), uwc(5, 0, 7), uwc(1, 0, 5), 0 }
  };
  memcpy(jit_mem + 8, &uw_entry, sizeof(uw_entry));
  // Offset 24: UW_TAIL_STUB (push rbp [+1]; sub rsp, 64 [+5])
  struct { uint8_t vf, prolog, cnt, frm; uint16_t c[2]; } uw_tail{
    1, 5, 2, 0, { uwc(5, 2, 7), uwc(1, 0, 5) }
  };
  memcpy(jit_mem + 24, &uw_tail, sizeof(uw_tail));
  // Offset 32: UW_JIT_BODY (push rbp [+1]; mov rbp,rsp [+4]; push rbx..r15 [+5,+7,+9,+11,+13]; sub rsp, 376 [+20])
  struct { uint8_t vf, prolog, cnt, frm; uint16_t c[8]; } uw_body{
    1, 20, 8, 0, {
      uwc(20, 1, 0), (uint16_t)(376 / 8),
      uwc(13, 0, 15), uwc(11, 0, 14), uwc(9, 0, 13), uwc(7, 0, 12), uwc(5, 0, 3), uwc(1, 0, 5)
    }
  };
  memcpy(jit_mem + 32, &uw_body, sizeof(uw_body));

  a.pos = 64;
  jit_win64_entry = (Win64JitEntry)(jit_mem + a.pos);
  a.push_r(R::RBP);
  a.mov_rr(R::RBP, R::RSP);
  a.push_r(R::RDI);
  a.push_r(R::RSI);
  // Stack after push rbp + push rdi + push rsi: RSP is 16-byte aligned.
  // Original Win64 args relative to RBP: [rbp+48]=dst, [rbp+56]=nret, [rbp+64]=nargs
  a.mov_rr(R::R10, R::RCX);       // fn
  a.mov_rr(R::RDI, R::RDX);       // vm
  a.mov_rr(R::RSI, R::R8);        // cl
  a.mov_rr(R::RDX, R::R9);        // base
  a.mov_rm(R::RCX, R::RBP, 48);   // dst
  a.mov_rm(R::R8,  R::RBP, 56);   // nret
  a.mov_rm(R::R9,  R::RBP, 64);   // nargs
  a.call_r(R::R10);
  a.pop_r(R::RSI);
  a.pop_r(R::RDI);
  a.pop_r(R::RBP);
  a.ret();
  size_t entry_end = a.pos;
  a.pos = (a.pos + 15) & ~15ULL;
  jit_base_pos = a.pos;
  jit_pos = jit_base_pos;
  jit_entry_pdata.BeginAddress = 64;
  jit_entry_pdata.EndAddress = (DWORD)entry_end;
  jit_entry_pdata.UnwindData = 8;
  jit_entry_pdata_registered = RtlAddFunctionTable(&jit_entry_pdata, 1, (DWORD64)jit_mem) != 0;
}
#endif

int VM::call_jit(Clos* cl, Val* args, int nargs, Val* dst, int nret) {
  if (top + cl->p->maxstack >= stack_lim) { raise("stack overflow"); return 0; }
  if (call_depth >= 120) return exec_clos(cl, args, nargs, dst, nret, false);
  Val* base = top;
  for (int i = 0; i < nargs; i++) base[i] = args[i];
  #ifndef _WIN32
  int r = cl->p->jit_fn(this, cl, base, dst, nret, nargs);
  #else
  int r = jit_win64_entry(cl->p->jit_fn, this, cl, base, dst, nret, nargs);
  #endif
  top = base;
  return r;
}

static void jit_record_fb(VM* vm, IC* ic, Val fn, Val pfn) {
  bool added_young = false;
  if (is_cfn(fn) || is_clos(fn)) {
    if (ic->fb_fn == 0) {
      ic->fb_fn = fn;
      if (is_clos(fn) && as_clos(fn)->gen == 0) added_young = true;
    } else if (ic->fb_fn != fn) ic->fb_fn = 1;
  } else {
    ic->fb_fn = 1;
  }
  if (fn == make_cfn(NF_PCALL) && pfn != 0) {
    if (is_clos(pfn)) {
      if (ic->fb_pcall_fn == 0) {
        ic->fb_pcall_fn = pfn;
        if (as_clos(pfn)->gen == 0) added_young = true;
      } else if (ic->fb_pcall_fn != pfn) ic->fb_pcall_fn = 1;
    } else {
      ic->fb_pcall_fn = 1;
    }
  }
  if (added_young) vm->young_fb_ics.push_back(ic);
}
static void jit_tier2_upgrade(VM* vm, Clos* cl) {
  if (cl->p->tier < 2 && !getenv("NOT2")) {
    if (vm->call_depth > 32) { cl->p->calls = 20; return; }
    cl->p->tier = 2;
    JitFn t2 = vm->compile_jit(cl->p, true, cl);
    if (t2) cl->p->jit_fn = t2;
  }
}
struct JitUpvBind { uint8_t kind; uint32_t idx; Upval* exact_u; }; // 0=root R13[idx], 1=exact_u, 2=root stack [rbx+idx*8]
static Val jit_closure_ubind(VM* vm, Proto* cp, Val* root_base, Upval** root_U, const JitUpvBind* ub) {
  Clos* nc = vm->alloc_clos(cp);
  for (uint32_t i = 0; i < cp->nup; i++) {
    if (ub[i].kind == 2) nc->upvs[i] = vm->find_or_create_upv(&root_base[ub[i].idx]);
    else if (ub[i].kind == 1) nc->upvs[i] = ub[i].exact_u;
    else nc->upvs[i] = root_U[ub[i].idx];
  }
  return make_ptr(TAG_CLOS, nc);
}
static bool can_inline_proto(Proto* cp, const std::vector<Proto*>& stack_ps, int depth, int budget, bool allow_clos = false, bool force_tiny = false) {
  if (!cp || depth >= 4 || cp->no_jit) return false;
  uint32_t lim = (depth == 0) ? 65 : (depth == 1 ? 50 : (depth == 2 ? 32 : 20));
  if (cp->ncode > lim) return false;
  if (!force_tiny && cp->ncode > 18 && budget < (int)cp->ncode) return false;
  for (Proto* sp : stack_ps) if (sp == cp) return false;
  for (uint32_t i = 0; i < cp->ncode; i++) {
    uint32_t op = cp->code[i] & 0x7f;
    if (op == 54 || op == 55 || op == 73 || op == 74 || op == 75 || op == 76 || op == 77 || op == 78 || op == 83) return false;
    if (op == 79 && !allow_clos) return false;
  }
  return true;
}
static bool param_only_called_or_pcalled(Proto* tcp, uint32_t preg) {
  if (!tcp || preg >= tcp->numparams) return false;
  uint8_t is_dc[256] = {};
  is_dc[preg] = 1;
  // Reject backward jumps & compute jump targets so MOVE aliases across join points are rejected
  std::vector<uint8_t> is_tgt(tcp->ncode + 1, 0);
  for (uint32_t k = 0; k < tcp->ncode; k++) {
    uint32_t inst = tcp->code[k], op = inst & 0x7f;
    if (op == 56) {
      int32_t sj = (int32_t)(inst >> 7) - 16777215;
      if (sj < 0) return false;
      uint32_t t = (uint32_t)((int32_t)(k + 1) + sj);
      if (t <= tcp->ncode) is_tgt[t] = 1;
    } else if (op == 4 || op == 19) k++;
    else if (op == 57 || op == 58 || op == 59 || op == 60 || (op >= 61 && op <= 67)) {
      uint32_t jmp = tcp->code[k + 1];
      int32_t sj = (int32_t)(jmp >> 7) - 16777215;
      if (sj < 0) return false;
      uint32_t t = (uint32_t)((int32_t)(k + 2) + sj);
      if (t <= tcp->ncode) is_tgt[t] = 1;
      k++;
    }
  }
  bool any_use = false;
  for (uint32_t k = 0; k < tcp->ncode; k++) {
    if (is_tgt[k]) {
      for (uint32_t r = 0; r < 256; r++) if (r != preg && is_dc[r]) return false;
    }
    uint32_t inst = tcp->code[k], op = inst & 0x7f;
    uint32_t a = (inst >> 7) & 0xff, b = (inst >> 16) & 0xff, c = (inst >> 24) & 0xff;
    bool kbit = ((inst >> 15) & 1) != 0;
    if (op == 0) { // MOVE a = b
      if (a == preg) return false;
      if (is_dc[b]) { is_dc[a] = 1; continue; }
      is_dc[a] = 0; continue;
    }
    if (op == 66) { // TEST a (deferred closure is always truthy!)
      if (is_dc[a]) { k++; continue; }
      k++; continue;
    }
    if (op == 60) { // EQK a, K[b]
      if (is_dc[a]) {
        if (tcp->k[b] != V_NIL) return false;
        k++; continue;
      }
      k++; continue;
    }
    if (op == 68 || op == 69) { // CALL / TAILCALL
      if (b == 0) {
        // Variable arg count: check if any is_dc reg >= a (conservative: allow only if is_dc[a] or is_dc[a+1] and no higher is_dc)
        for (uint32_t r = a + 2; r < 256; r++) if (is_dc[r]) return false;
        if (is_dc[a] || is_dc[a + 1]) any_use = true;
      } else {
        uint32_t ca = b - 1;
        for (uint32_t r = 2; r <= ca; r++) if (a + r < 256 && is_dc[a + r]) return false;
        if (is_dc[a] && ca >= 1 && is_dc[a + 1]) return false;
        if (is_dc[a] || (ca >= 1 && is_dc[a + 1])) any_use = true;
      }
      if (op == 68) {
        int cr = (int)c - 1;
        uint32_t end_r = (cr < 0) ? 256 : (a + (uint32_t)cr);
        if (a <= preg && preg < end_r) return false;
        for (uint32_t r = a; r < end_r && r < 256; r++) is_dc[r] = 0;
      }
      continue;
    }
    if (op == 70) { // RETURN
      if (b == 0) { for (uint32_t r = a; r < 256; r++) if (is_dc[r]) return false; }
      else { for (uint32_t r = 0; r < b - 1; r++) if (a + r < 256 && is_dc[a + r]) return false; }
      continue;
    }
    if (op == 72) { if (is_dc[a]) return false; continue; }
    if (op == 71 || op == 56 || op == 46 || op == 47 || op == 48 || op == 81 || op == 82) continue;
    if (op == 1 || op == 2 || op == 3 || op == 4 || op == 5 || op == 6 || op == 7 || op == 9 || op == 11) {
      if (a == preg) return false;
      is_dc[a] = 0;
      if (op == 4) k++;
      continue;
    }
    if (op == 8) { for (uint32_t r = a; r <= a + b && r < 256; r++) { if (r == preg) return false; is_dc[r] = 0; } continue; }
    if (op == 19) { if (a == preg) return false; is_dc[a] = 0; k++; continue; }
    if (op == 12 || op == 13 || op == 14) {
      if (is_dc[b] || (op == 12 && is_dc[c])) return false;
      if (a == preg) return false;
      is_dc[a] = 0; continue;
    }
    if (op == 15) { if (!kbit && is_dc[c]) return false; continue; }
    if (op == 16) { if (is_dc[a] || is_dc[b] || (!kbit && is_dc[c])) return false; continue; }
    if (op == 17 || op == 18) { if (is_dc[a] || (!kbit && is_dc[c])) return false; continue; }
    if (op == 20) { if (is_dc[b]) return false; if (a == preg || a + 1 == preg) return false; is_dc[a] = 0; is_dc[a + 1] = 0; continue; }
    if (op == 10) { if (is_dc[a]) return false; continue; }
    if (op == 57 || op == 58 || op == 59) { if (is_dc[a] || is_dc[b]) return false; k++; continue; }
    if (op >= 61 && op <= 65) { if (is_dc[a]) return false; k++; continue; }
    if (op == 67) { if (is_dc[b]) return false; if (a == preg) return false; is_dc[a] = 0; k++; continue; }
    if (op == 80) {
      int w = (int)c - 1;
      uint32_t end_r = (w < 0) ? 256 : (a + (uint32_t)w);
      if (a <= preg && preg < end_r) return false;
      for (uint32_t r = a; r < end_r && r < 256; r++) is_dc[r] = 0;
      continue;
    }
    if (op >= 21 && op <= 33) { if (is_dc[b]) return false; if (a == preg) return false; is_dc[a] = 0; k++; continue; }
    if (op >= 34 && op <= 45) { if (is_dc[b] || is_dc[c]) return false; if (a == preg) return false; is_dc[a] = 0; k++; continue; }
    if (op >= 49 && op <= 52) { if (is_dc[b]) return false; if (a == preg) return false; is_dc[a] = 0; continue; }
    if (op == 53) { for (uint32_t r = a; r < a + b && r < 256; r++) if (is_dc[r]) return false; continue; }
    return false;
  }
  return any_use;
}

JitFn VM::compile_jit(Proto* p, bool tier2, Clos* hint_cl) {
  if (p->no_jit || call_depth > 32) return nullptr;
  if (!jit_mem || jit_pos + 131072 > JIT_CAP) return nullptr;
  jit_pos = (jit_pos + 15) & ~15ULL;
  uint8_t* entry = jit_mem + jit_pos;
  Asm a{jit_mem, jit_pos, JIT_CAP};
  using R = Asm::Reg;
  using CC = Asm::CC;

  #define JOP(x) ((x) & 0x7f)
  #define JGA(x) (((x) >> 7) & 0xff)
  #define JGK(x) (((x) >> 15) & 1)
  #define JGB(x) (((x) >> 16) & 0xff)
  #define JGC(x) (((x) >> 24) & 0xff)
  #define JGBx(x) ((x) >> 15)
  #define JGsBx(x) ((int32_t)((x) >> 15) - 65535)
  #define JGsJ(x) ((int32_t)((x) >> 7) - 16777215)
  #define JGsC(x) ((int32_t)JGC(x) - 127)
  #define JGsB(x) ((int32_t)JGB(x) - 127)

  uint32_t total_maxstack = p->maxstack;
  std::vector<size_t> maxstack_phs;
  struct PatchPool { std::vector<size_t> phs; size_t target_pos = 0; };
  std::deque<PatchPool> patch_pools;
  std::deque<std::vector<size_t>> pc_off_pools;
  struct ColdStub {
    std::vector<size_t> entries;
    size_t resume_pos;
    std::function<void()> emit;
  };
  std::vector<ColdStub> cold_stubs;
  PatchPool* root_err_pool = &patch_pools.emplace_back();
  int inline_budget = 360;

  auto add_cold = [&](std::vector<size_t> entries, size_t resume_pos, std::function<void()> fn) {
    cold_stubs.push_back({std::move(entries), resume_pos, std::move(fn)});
  };
  auto emit_check_err_pool = [&](PatchPool* ep) {
    a.cmp8_mi(R::R12, (int32_t)offsetof(VM, err), 0);
    ep->phs.push_back(a.jcc_ph(CC::CC_NE));
  };

  // ---- Prologue (tail-jump to interpreter at call_depth >= 120 BEFORE pushing frame!) ----
  a.cmp32_mi(R::RDI, (int32_t)offsetof(VM, call_depth), 120);
  size_t fb_exec_j = a.jcc_ph(CC::CC_GE);
  a.cmp_rm(R::RDX, R::RDI, (int32_t)offsetof(VM, stack_lim));
  size_t ovf_j = a.jcc_ph(CC::CC_AE);

  
  size_t jit_sites_start = jit_sites.size();
  #ifdef _WIN32
  size_t win_frame_start = a.pos;
  static constexpr int32_t JIT_STACK_SUB = 376; // 40B pushes + 376B = 416B (includes 64B Win64 outgoing call area at [RSP+0..63])
  #else
  static constexpr int32_t JIT_STACK_SUB = 280;
  #endif
  a.push_r(R::RBP);
  a.mov_rr(R::RBP, R::RSP);
  a.push_r(R::RBX); a.push_r(R::R12); a.push_r(R::R13); a.push_r(R::R14); a.push_r(R::R15);
  a.sub_ri(R::RSP, JIT_STACK_SUB);
  a.mov_mr(R::RBP, -264, R::RSI); // saved Clos* for GC rooting
  a.mov_ri32s(R::RAX, -1); a.mov_mr(R::RBP, -272, R::RAX); // pending host_ref for fused GETFIELD+CALL

  a.mov_rr(R::R12, R::RDI); // vm
  a.mov_rr(R::RBX, R::RDX); // base
  a.mov_mr(R::RBP, -96, R::RCX); // spilled dst!
  a.mov_rr(R::RAX, R::R8); a.cdqe(); a.mov_mr(R::RBP, -48, R::RAX); // nret
  a.mov_rm(R::RAX, R::R12, (int32_t)offsetof(VM, jit_rbp));
  a.mov_mr(R::RBP, -88, R::RAX); // saved prev jit_rbp
  a.mov_mr(R::R12, (int32_t)offsetof(VM, jit_rbp), R::RBP);
  a.lea_rm(R::R13, R::RSI, (int32_t)offsetof(Clos, upvs)); // cl->upvs
  a.mov_ri64(R::R14, QNAN); // QNAN == V_NIL
  a.mov_ri64(R::R15, PAYLOAD_MASK); // R15 = PAYLOAD_MASK (saves 10B per mask!)
  a.inc_m32(R::R12, (int32_t)offsetof(VM, call_depth));

  if (!tier2) {
    // Tier-1 hotness counter -> upgrade to Tier-2 at 40 calls (out-of-line cold stub!)
    a.mov_ri64(R::RAX, (uint64_t)(uintptr_t)&p->calls);
    a.inc_m32(R::RAX, 0);
    a.cmp32_mi(R::RAX, 0, 40);
    size_t go_t2 = a.jcc_ph(CC::CC_E);
    size_t resume_t2 = a.pos;
    add_cold({go_t2}, resume_t2, [&]() {
      a.mov_mr(R::RBP, -296, R::R9); a.mov_mr(R::RBP, -304, R::RSI);
      a.mov_rr(R::RDI, R::R12);
      a.call_fn(jit_tier2_upgrade);
      a.mov_rm(R::RSI, R::RBP, -304); a.mov_rm(R::R9, R::RBP, -296);
    });
  }

  if (p->flag) {
    a.mov32_rm(R::RAX, R::R12, (int32_t)offsetof(VM, varg_top));
    a.mov_mr(R::RBP, -56, R::RAX);
    a.mov_mr(R::RBP, -64, R::RAX);
    a.mov_ri32(R::RCX, 0);
    a.mov_mr(R::RBP, -72, R::RCX);
    a.cmp32_ri(R::R9, p->numparams);
    size_t ne_va = a.jcc_ph(CC::CC_NE);
    size_t varg_resume = a.pos;
    uint32_t np_v = p->numparams;
    add_cold({ne_va}, varg_resume, [&, p, np_v, root_err_pool]() {
      a.mov_rr(R::RDI, R::R12);
      a.mov_rr(R::RSI, R::RBX);
      a.mov_rr(R::RDX, R::R9);
      a.mov_ri32(R::RCX, np_v);
      a.lea_rm(R::R8, R::RBP, -72);
      a.call_fn(jit_enter_vararg);
      jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), p, 0, -1});
      emit_check_err_pool(root_err_pool);
    });
  } else if (p->numparams > 0) {
    a.cmp32_ri(R::R9, p->numparams);
    size_t fill_nil = a.jcc_ph(CC::CC_L);
    size_t nil_resume = a.pos;
    uint32_t np_v = p->numparams;
    add_cold({fill_nil}, nil_resume, [&, np_v]() {
      a.mov_rr(R::RAX, R::R9); a.cdqe();
      size_t loop_nil = a.pos;
      a.mov_mr_sib(R::RBX, R::RAX, 3, 0, R::R14);
      a.add_ri(R::RAX, 1);
      a.cmp32_ri(R::RAX, np_v);
      size_t back_nil = a.jcc_ph(CC::CC_L);
      a.patch(back_nil, loop_nil);
    });
  }
  maxstack_phs.push_back(a.lea_rm_disp32_ph(R::RAX, R::RBX));
  a.mov_mr(R::R12, (int32_t)offsetof(VM, top), R::RAX);
  a.mov_mr(R::RBP, -80, R::RAX);

  auto emit_jit_safepoint = [&]() {
    a.mov32_rm(R::RAX, R::R12, (int32_t)offsetof(VM, young_allocs));
    a.cmp32_rm(R::RAX, R::R12, (int32_t)offsetof(VM, young_threshold));
    size_t go_sp = a.jcc_ph(CC::CC_AE);
    size_t sp_resume = a.pos;
    add_cold({go_sp}, sp_resume, [&]() {
      a.mov_rr(R::RDI, R::R12);
      maxstack_phs.push_back(a.lea_rm_disp32_ph(R::RSI, R::RBX));
      a.mov_rm(R::RCX, R::RBP, -80);
      a.cmp_rr(R::RCX, R::RSI);
      size_t keep_ms = a.jcc_ph(CC::CC_BE);
      a.mov_rr(R::RSI, R::RCX);
      a.patch_here(keep_ms);
      a.call_fn(jit_gc_safepoint);
    });
  };
  emit_jit_safepoint();

  auto emit_sync_top = [&]() {
    maxstack_phs.push_back(a.lea_rm_disp32_ph(R::RAX, R::RBX));
    a.mov_rm(R::RCX, R::RBP, -80);
    a.cmp_rr(R::RCX, R::RAX);
    size_t ok = a.jcc_ph(CC::CC_BE);
    a.mov_rr(R::RAX, R::RCX);
    a.patch_here(ok);
    a.mov_mr(R::R12, (int32_t)offsetof(VM, top), R::RAX);
  };
  auto emit_restore_top = [&]() {
    maxstack_phs.push_back(a.lea_rm_disp32_ph(R::RCX, R::RBX));
    a.mov_mr(R::R12, (int32_t)offsetof(VM, top), R::RCX);
    a.mov_mr(R::RBP, -80, R::RCX);
  };
  auto emit_close_upvs = [&](bool is_err = false, Proto* sp = nullptr, int32_t spc = -1, int32_t pidx = -1, bool check_err = false, bool save_r8 = false) {
    a.mov_rm(R::RAX, R::R12, (int32_t)offsetof(VM, open_upvs));
    a.test_rr(R::RAX, R::RAX);
    size_t no_u = a.jcc_ph(CC::CC_E);
    a.cmp_rm(R::RBX, R::RAX, (int32_t)offsetof(Upval, loc));
    size_t has_u = a.jcc_ph(CC::CC_BE);
    a.patch_here(no_u);
    a.cmp32_mi(R::R12, (int32_t)offsetof(VM, tbc_top), 0);
    size_t has_t = a.jcc_ph(CC::CC_NE);
    size_t resume_pos = a.pos;
    if (is_err) {
      // Called inside error exit block (already cold!), emit inline
      size_t done = a.jmp_ph();
      a.patch_here(has_u); a.patch_here(has_t);
      emit_sync_top();
      a.mov_rr(R::RDI, R::R12);
      a.mov_rr(R::RSI, R::RBX);
      a.call_fn(jit_close_upvs_err);
      if (sp) jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), sp, spc, pidx});
      a.patch_here(done);
    } else {
      add_cold({has_u, has_t}, resume_pos, [&, sp, spc, pidx, check_err, save_r8, root_err_pool]() {
        if (save_r8) a.mov_mr(R::RBP, -296, R::R8);
        emit_sync_top();
        a.mov_rr(R::RDI, R::R12);
        a.mov_rr(R::RSI, R::RBX);
        a.call_fn(jit_close_upvs);
        if (sp) jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), sp, spc, pidx});
        if (save_r8) a.mov_rm(R::R8, R::RBP, -296);
        if (check_err) emit_check_err_pool(root_err_pool);
      });
    }
  };
  auto emit_epilogue = [&]() {
    a.mov_rm(R::RCX, R::RBP, -88);
    a.mov_mr(R::R12, (int32_t)offsetof(VM, jit_rbp), R::RCX);
    a.dec_m32(R::R12, (int32_t)offsetof(VM, call_depth));
    if (p->flag) {
      a.mov32_rm(R::RCX, R::RBP, -56);
      a.mov32_mr(R::R12, (int32_t)offsetof(VM, varg_top), R::RCX);
    }
    a.add_ri(R::RSP, JIT_STACK_SUB);
    a.pop_r(R::R15); a.pop_r(R::R14); a.pop_r(R::R13); a.pop_r(R::R12); a.pop_r(R::RBX); a.pop_r(R::RBP);
    a.ret();
  };

  auto is_reg_dead_after = [](const uint32_t* code, uint32_t ncode, uint32_t start, uint32_t reg) -> bool {
  for (uint32_t k = start; k < ncode; k++) {
    uint32_t inst = code[k];
    uint32_t op = inst & 0x7f;
    uint32_t a = (inst >> 7) & 0xff;
    uint32_t b = (inst >> 16) & 0xff;
    uint32_t c = (inst >> 24) & 0xff;
    if (op == 70 || op == 71 || op == 72) {
      if (op == 72) return a != reg;
      if (op == 71) return true;
      if (b == 0) return false;
      for (uint32_t r = 0; r < b - 1; r++) if (a + r == reg) return false;
      return true;
    }
    if (op == 56 || (op >= 57 && op <= 67) || op == 73 || op == 74 || op == 75 || op == 76 || op == 77) return false;
    if (op == 68 || op == 69 || op == 78 || op == 79 || op == 53 || op == 54 || op == 55) return false;
    if (op == 16) { if (a == reg || b == reg || (((inst >> 15) & 1) == 0 && c == reg)) return false; continue; }
    if (op == 17) { if (a == reg || (((inst >> 15) & 1) == 0 && c == reg)) return false; continue; }
    if (op == 18) { if (a == reg || (((inst >> 15) & 1) == 0 && c == reg)) return false; continue; }
    if (op == 15) { if (((inst >> 15) & 1) == 0 && c == reg) return false; continue; }
    if (op == 10) { if (a == reg) return false; continue; }
    if (op == 8) { if (reg >= a && reg <= a + b) return true; continue; }
    if (op == 0 || op == 49 || op == 50 || op == 51 || op == 52 || op == 14 || op == 13 || op == 20 || op == 21 || (op >= 22 && op <= 33)) {
      if (b == reg) return false;
      if (op == 20 && reg == a + 1) return true;
      if (a == reg) return true;
      continue;
    }
    if (op == 12 || (op >= 34 && op <= 45)) {
      if (b == reg || c == reg) return false;
      if (a == reg) return true;
      continue;
    }
    if (op == 1 || op == 2 || op == 3 || op == 4 || op == 5 || op == 7 || op == 9 || op == 11) {
      if (a == reg) return true;
      continue;
    }
    if (op == 46 || op == 47 || op == 48 || op == 81 || op == 82) continue;
    return false;
  }
  return true;
};

  // Recursive body emitter (handles both root function and multi-level inlined callees!)
  struct DeferredClos {
    Proto* chp = nullptr;
    JitUpvBind ubinds[64] = {};
  };
  struct InlineCtx {
    Proto* cp;
    Clos* exact_cl;     // non-null ONLY when inlined (guarded by fn == exact_cl)
    Clos* hint_cl;      // non-null for compile-time speculative value hints
    IC* site_ics;       // cp->ic for root, dedicated IC[] for inlined site
    int reg_off;        // register offset in [rbx + ...]
    int ret_dst_reg;    // >=0 for inlined CALL, -1 for root or tail-inlined into root
    int known_nret;     // >=-1 for inlined CALL, -2 for dynamic [rbp-48]
    int varg_base_reg;  // >=0 when inlined vararg callee has compile-time varargs
    int known_nvararg;  // >=0 when inlined vararg callee has compile-time varargs
    int depth;
    PatchPool* err_pool;
    PatchPool* ret_pool; // non-null when inlined!
    std::vector<Proto*>* inline_stack;
    Val* init_hints;    // optional parameter hints from caller
    int n_init_hints;
    Val* varg_hints;
    int32_t inline_parent_idx;
    bool has_upv_bind;
    JitUpvBind upv_bind[64];
    DeferredClos* init_deferred = nullptr;
    int n_init_deferred = 0;
  };

  struct EmitBodyState {
    Val hints[256] = {};
    Val const_tab[256] = {};
    DeferredClos deferred[256] = {};
  };

  auto emit_body = [&](auto&& self_emit, const InlineCtx& ctx) -> void {
    Proto* cp = ctx.cp;
    uint32_t ncode = cp->ncode;
    const uint32_t* code = cp->code;
    const Val* K = cp->k;
    int ro = ctx.reg_off;
    int32_t inl_pidx = ctx.inline_parent_idx;
    PatchPool* cur_err = ctx.err_pool;
    PatchPool* cur_ret = ctx.ret_pool;
    uint32_t cur_reg_end = (uint32_t)(ro + cp->maxstack);
    if (cur_reg_end > total_maxstack) total_maxstack = cur_reg_end;

    auto reg_disp = [ro](uint32_t r) -> int32_t { return (int32_t)(ro + (int)r) * 8; };
    auto emit_sync_call_top = [&](uint32_t call_a, int ca_k) {
      if (ca_k >= 0) {
        a.lea_rm(R::RAX, R::RBX, reg_disp(call_a + 1 + (uint32_t)ca_k));
      } else {
        a.mov_rm(R::RAX, R::RBP, -80);
      }
      a.mov_mr(R::R12, (int32_t)offsetof(VM, top), R::RAX);
    };
    auto emit_check_err = [&]() { emit_check_err_pool(cur_err); };
    auto emit_load_rk = [&](int reg, uint32_t inst, uint32_t c) {
      if (JGK(inst)) a.mov_ri64(reg, K[c]);
      else a.mov_rm(reg, R::RBX, reg_disp(c));
    };
    auto emit_load_upv_ptr = [&](int reg, uint32_t b) {
      if (ctx.has_upv_bind) {
        const JitUpvBind& ub = ctx.upv_bind[b];
        if (ub.kind == 1) a.mov_ri64(reg, (uint64_t)(uintptr_t)ub.exact_u);
        else a.mov_rm(reg, R::R13, (int32_t)ub.idx * 8);
      } else if (ctx.exact_cl) a.mov_ri64(reg, (uint64_t)(uintptr_t)ctx.exact_cl->upvs[b]);
      else a.mov_rm(reg, R::R13, (int32_t)b * 8);
    };
    auto rec_site = [&](uint32_t spc, int32_t pidx_ov = -2, bool is_tail = false) {
      int32_t pidx = (pidx_ov != -2) ? pidx_ov : inl_pidx;
      jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc, pidx, is_tail});
    };
    auto call_site = [&](auto fn, uint32_t spc, bool is_tail = false) {
      a.call_fn(fn);
      rec_site(spc, -2, is_tail);
    };
    auto emit_getfield_ic = [&](uint32_t dest_a, Val key_val, IC* ic_ptr, bool allow_vec, uint32_t site_pc, bool tab_is_nomt = false) {
      int32_t ddisp = reg_disp(dest_a);
      bool has_vec = !tab_is_nomt && allow_vec && is_str(key_val) &&
                     (as_str(key_val) == S_x || as_str(key_val) == S_y || as_str(key_val) == S_z || as_str(key_val) == S_w);
      bool vec_first = has_vec && tier2 && ic_ptr->ret_k == 0xFD;
      a.mov_rr(R::R8, R::RAX);
      PatchPool* slow_gp = &patch_pools.emplace_back();
      size_t resume_pos = 0;

      if (vec_first) {
        // Vec3/Vec4/Quat fast-first path (0 wasted table branches on .x/.y/.z/.w; cold inline Tab fallback!)
        Str* ks = as_str(key_val);
        a.mov_rr(R::RCX, R::RAX); a.shr_ri(R::RCX, 48); a.cmp32_ri(R::RCX, 0xFFFF);
        size_t not_box = a.jcc_ph(CC::CC_NE);
        a.and_rr(R::RAX, R::R15);
        a.cmp8_mi(R::RAX, (int32_t)offsetof(GCHdr, extra), 0);
        slow_gp->phs.push_back(a.jcc_ph(CC::CC_NE));
        a.movzx8_rm(R::RCX, R::RAX, (int32_t)offsetof(Box, kind));
        std::vector<size_t> nan_entries;
        auto emit_vec_load = [&](int32_t foff) {
          a.cvtss2sd_xm(0, R::RAX, (int32_t)offsetof(Box, v) + foff);
          a.ucomisd(0, 0);
          nan_entries.push_back(a.jcc_ph(CC::CC_P));
          a.movsd_mx(R::RBX, ddisp, 0);
        };
        if (ks == S_x || ks == S_y || ks == S_z) {
          int v_off = (ks == S_x ? 0 : (ks == S_y ? 4 : 8));
          int q_off = (ks == S_x ? rf.q_off[1] : (ks == S_y ? rf.q_off[2] : rf.q_off[3])) * 4;
          a.cmp32_ri(R::RCX, BOX_VEC3); size_t is_v3 = a.jcc_ph(CC::CC_E);
          a.cmp32_ri(R::RCX, BOX_VEC4); size_t is_v4 = a.jcc_ph(CC::CC_E);
          a.cmp32_ri(R::RCX, BOX_QUAT); slow_gp->phs.push_back(a.jcc_ph(CC::CC_NE));
          emit_vec_load(q_off);
          size_t vd = a.jmp_ph();
          a.patch_here(is_v3); a.patch_here(is_v4);
          emit_vec_load(v_off);
          a.patch_here(vd);
        } else {
          a.cmp32_ri(R::RCX, BOX_QUAT); size_t is_q = a.jcc_ph(CC::CC_E);
          a.cmp32_ri(R::RCX, BOX_VEC4); slow_gp->phs.push_back(a.jcc_ph(CC::CC_NE));
          emit_vec_load(12);
          size_t vd = a.jmp_ph();
          a.patch_here(is_q);
          emit_vec_load(rf.q_off[0] * 4);
          a.patch_here(vd);
        }
        resume_pos = a.pos;
        add_cold({not_box}, resume_pos, [&, ddisp, key_val, ic_ptr, slow_gp]() {
          a.cmp32_ri(R::RCX, 0xFFFB); slow_gp->phs.push_back(a.jcc_ph(CC::CC_NE));
          a.and_rr(R::RAX, R::R15);
          a.mov_ri64(R::RDX, (uint64_t)(uintptr_t)ic_ptr);
          a.mov32_rm(R::RCX, R::RDX, (int32_t)offsetof(IC, slot));
          a.cmp32_rm(R::RCX, R::RAX, (int32_t)offsetof(Tab, hcap)); slow_gp->phs.push_back(a.jcc_ph(CC::CC_AE));
          a.mov_rm(R::RDX, R::RAX, (int32_t)offsetof(Tab, entries));
          a.shl_ri(R::RCX, 4);
          a.mov_ri64(R::R9, key_val);
          a.cmp_mr_sib(R::RDX, R::RCX, 0, 0, R::R9); slow_gp->phs.push_back(a.jcc_ph(CC::CC_NE));
          a.mov_rm_sib(R::RCX, R::RDX, R::RCX, 0, 8);
          a.cmp_rr(R::RCX, R::R14); size_t nn = a.jcc_ph(CC::CC_NE);
          a.cmp_mi0(R::RAX, (int32_t)offsetof(Tab, mt)); slow_gp->phs.push_back(a.jcc_ph(CC::CC_NE));
          a.cmp8_mi(R::RAX, (int32_t)offsetof(Tab, is_env), 0); slow_gp->phs.push_back(a.jcc_ph(CC::CC_NE));
          a.patch_here(nn);
          a.mov_mr(R::RBX, ddisp, R::RCX);
        });
        add_cold(std::move(nan_entries), resume_pos, [&, ddisp]() {
          a.mov_ri64(R::RCX, 0x7FF8000000000000ULL);
          a.mov_mr(R::RBX, ddisp, R::RCX);
        });
      } else {
        size_t not_tab = 0;
        if (!tab_is_nomt) {
          a.mov_rr(R::RCX, R::RAX);
          a.shr_ri(R::RCX, 48);
          a.cmp32_ri(R::RCX, 0xFFFB);
          not_tab = a.jcc_ph(CC::CC_NE);
        }
        a.and_rr(R::RAX, R::R15);
        a.mov_ri64(R::RDX, (uint64_t)(uintptr_t)ic_ptr);
        a.mov32_rm(R::RCX, R::RDX, (int32_t)offsetof(IC, slot));
        a.cmp32_rm(R::RCX, R::RAX, (int32_t)offsetof(Tab, hcap));
        slow_gp->phs.push_back(a.jcc_ph(CC::CC_AE));
        a.mov_rm(R::RDX, R::RAX, (int32_t)offsetof(Tab, entries));
        a.shl_ri(R::RCX, 4);
        a.mov_ri64(R::R9, key_val);
        a.cmp_mr_sib(R::RDX, R::RCX, 0, 0, R::R9);
        size_t miss2 = a.jcc_ph(CC::CC_NE);
        a.mov_rm_sib(R::RCX, R::RDX, R::RCX, 0, 8);
        size_t is_nil_hit = 0;
        if (!tab_is_nomt) {
          a.cmp_rr(R::RCX, R::R14);
          is_nil_hit = a.jcc_ph(CC::CC_E);
        }
        a.mov_mr(R::RBX, ddisp, R::RCX);
        resume_pos = a.pos;

        if (has_vec) {
          size_t skip_vec = a.jmp_ph();
          a.patch_here(not_tab);
          Str* ks = as_str(key_val);
          a.cmp32_ri(R::RCX, 0xFFFF);
          slow_gp->phs.push_back(a.jcc_ph(CC::CC_NE));
          a.and_rr(R::RAX, R::R15);
          a.cmp8_mi(R::RAX, (int32_t)offsetof(GCHdr, extra), 0);
          slow_gp->phs.push_back(a.jcc_ph(CC::CC_NE));
          a.movzx8_rm(R::RCX, R::RAX, (int32_t)offsetof(Box, kind));
          std::vector<size_t> nan_entries;
          std::vector<size_t> vec_done;
          auto emit_vec_load = [&](int32_t foff) {
            a.cvtss2sd_xm(0, R::RAX, (int32_t)offsetof(Box, v) + foff);
            a.ucomisd(0, 0);
            nan_entries.push_back(a.jcc_ph(CC::CC_P));
            a.movsd_mx(R::RBX, ddisp, 0);
          };
          if (ks == S_x || ks == S_y || ks == S_z) {
            int v_off = (ks == S_x ? 0 : (ks == S_y ? 4 : 8));
            int q_off = (ks == S_x ? rf.q_off[1] : (ks == S_y ? rf.q_off[2] : rf.q_off[3])) * 4;
            a.cmp32_ri(R::RCX, BOX_VEC3); size_t is_v3 = a.jcc_ph(CC::CC_E);
            a.cmp32_ri(R::RCX, BOX_VEC4); size_t is_v4 = a.jcc_ph(CC::CC_E);
            a.cmp32_ri(R::RCX, BOX_QUAT); slow_gp->phs.push_back(a.jcc_ph(CC::CC_NE));
            emit_vec_load(q_off);
            vec_done.push_back(a.jmp_ph());
            a.patch_here(is_v3); a.patch_here(is_v4);
            emit_vec_load(v_off);
          } else {
            a.cmp32_ri(R::RCX, BOX_QUAT); size_t is_q = a.jcc_ph(CC::CC_E);
            a.cmp32_ri(R::RCX, BOX_VEC4); slow_gp->phs.push_back(a.jcc_ph(CC::CC_NE));
            emit_vec_load(12);
            vec_done.push_back(a.jmp_ph());
            a.patch_here(is_q);
            emit_vec_load(rf.q_off[0] * 4);
          }
          a.patch_here(skip_vec);
          for (size_t vd : vec_done) a.patch_here(vd);
          resume_pos = a.pos;
          add_cold(std::move(nan_entries), resume_pos, [&, ddisp]() {
            a.mov_ri64(R::RCX, 0x7FF8000000000000ULL);
            a.mov_mr(R::RBX, ddisp, R::RCX);
          });
        } else if (not_tab) {
          slow_gp->phs.push_back(not_tab);
        }

        if (is_nil_hit) {
          add_cold({is_nil_hit}, resume_pos, [&, ddisp, slow_gp]() {
            a.cmp_mi0(R::RAX, (int32_t)offsetof(Tab, mt));
            slow_gp->phs.push_back(a.jcc_ph(CC::CC_NE));
            a.cmp8_mi(R::RAX, (int32_t)offsetof(Tab, is_env), 0);
            slow_gp->phs.push_back(a.jcc_ph(CC::CC_NE));
            a.mov_mr(R::RBX, ddisp, R::R14);
          });
        }

        // Cold miss2: promoted host table fast path + 4-probe linear hash lookup -> shared slow_gp!
        const TString* host_pts = (is_str(key_val) && as_str(key_val)->len <= LUAI_MAXSHORTLEN) ? get_host_short_ts(as_str(key_val)) : nullptr;
        add_cold({miss2}, resume_pos, [&, ddisp, key_val, ic_ptr, slow_gp, resume_pos, host_pts]() {
          if (is_str(key_val)) {
            if (host_pts) {
              a.mov_rm(R::R11, R::RAX, (int32_t)offsetof(Tab, host_ptr));
              a.test_rr(R::R11, R::R11);
              size_t not_htab = a.jcc_ph(CC::CC_E);
              a.cmp_mi0(R::R11, (int32_t)offsetof(Table, metatable));
              slow_gp->phs.push_back(a.jcc_ph(CC::CC_NE));
              a.mov_ri64(R::RSI, (uint64_t)(uintptr_t)ic_ptr);
              a.mov32_rm(R::RDX, R::RSI, (int32_t)offsetof(IC, slot));
              a.movzx8_rm(R::RCX, R::R11, (int32_t)offsetof(Table, lsizenode));
              a.mov_ri32(R::R10, 1);
              a.shl_r_cl(R::R10);
              a.cmp32_rr(R::RDX, R::R10);
              slow_gp->phs.push_back(a.jcc_ph(CC::CC_AE));
              a.mov_rr(R::RCX, R::RDX); a.add_rr(R::RCX, R::RDX); a.add_rr(R::RCX, R::RDX); a.shl_ri(R::RCX, 3);
              a.mov_rm(R::R9, R::R11, (int32_t)offsetof(Table, node));
              a.add_rr(R::RCX, R::R9);
              a.cmp8_mi(R::RCX, (int32_t)offsetof(Node, u.key_tt), (uint8_t)ctb(LUA_VSHRSTR));
              slow_gp->phs.push_back(a.jcc_ph(CC::CC_NE));
              a.mov_ri64(R::R9, (uint64_t)(uintptr_t)host_pts);
              a.cmp_rm(R::R9, R::RCX, (int32_t)offsetof(Node, u.key_val));
              slow_gp->phs.push_back(a.jcc_ph(CC::CC_NE));
              a.movzx8_rm(R::R9, R::RCX, (int32_t)offsetof(Node, i_val.tt_));
              a.mov_rm(R::R10, R::RCX, (int32_t)offsetof(Node, i_val.value_));
              a.cmp32_ri(R::R9, LUA_VNUMFLT);
              size_t h_nf = a.jcc_ph(CC::CC_NE);
              a.movq_xr(0, R::R10); a.ucomisd(0, 0); size_t h_nan = a.jcc_ph(CC::CC_P);
              a.mov_mr(R::RBX, ddisp, R::R10); a.jmp_to(resume_pos);
              a.patch_here(h_nan);
              a.mov_ri64(R::R10, 0x7FF8000000000000ULL); a.mov_mr(R::RBX, ddisp, R::R10); a.jmp_to(resume_pos);
              a.patch_here(h_nf);
              a.cmp32_ri(R::R9, LUA_VNUMINT);
              size_t h_ni = a.jcc_ph(CC::CC_NE);
              a.mov_rr(R::R11, R::R10); a.shl_ri(R::R11, 16); a.sar_ri(R::R11, 16);
              a.cmp_rr(R::R11, R::R10); slow_gp->phs.push_back(a.jcc_ph(CC::CC_NE));
              a.and_rr(R::R10, R::R15); a.mov_ri64(R::R11, TAG_INT); a.or_rr(R::R10, R::R11);
              a.mov_mr(R::RBX, ddisp, R::R10); a.jmp_to(resume_pos);
              a.patch_here(h_ni);
              a.cmp32_ri(R::R9, LUA_VTRUE);
              size_t h_nt = a.jcc_ph(CC::CC_NE);
              a.mov_ri64(R::R10, V_TRUE); a.mov_mr(R::RBX, ddisp, R::R10); a.jmp_to(resume_pos);
              a.patch_here(h_nt);
              a.cmp32_ri(R::R9, LUA_VFALSE);
              slow_gp->phs.push_back(a.jcc_ph(CC::CC_NE));
              a.mov_ri64(R::R10, V_FALSE); a.mov_mr(R::RBX, ddisp, R::R10); a.jmp_to(resume_pos);
              a.patch_here(not_htab);
            }
            a.mov32_rm(R::RDI, R::RAX, (int32_t)offsetof(Tab, hcap));
            a.sub_ri(R::RDI, 1);
            a.mov_ri32(R::RCX, as_str(key_val)->hash);
            a.and_rr(R::RCX, R::RDI);
            a.mov_ri64(R::R9, key_val);
            a.mov_ri32(R::R10, 4);
            size_t p_lp = a.pos;
            a.mov_rr(R::R11, R::RCX); a.shl_ri(R::R11, 4);
            a.cmp_mr_sib(R::RDX, R::R11, 0, 0, R::R9);
            size_t p_hit = a.jcc_ph(CC::CC_E);
            a.cmp_mr_sib(R::RDX, R::R11, 0, 0, R::R14);
            size_t p_nil = a.jcc_ph(CC::CC_E);
            a.add_ri(R::RCX, 1); a.and_rr(R::RCX, R::RDI);
            a.sub_ri(R::R10, 1);
            size_t p_bk = a.jcc_ph(CC::CC_NE); a.patch(p_bk, p_lp);
            slow_gp->phs.push_back(a.jmp_ph());

            a.patch_here(p_hit);
            a.mov_rm_sib(R::R9, R::RDX, R::R11, 0, 8);
            a.cmp_rr(R::R9, R::R14);
            size_t p_not_nil = a.jcc_ph(CC::CC_NE);
            a.cmp_mi0(R::RAX, (int32_t)offsetof(Tab, mt));
            slow_gp->phs.push_back(a.jcc_ph(CC::CC_NE));
            a.cmp8_mi(R::RAX, (int32_t)offsetof(Tab, is_env), 0);
            slow_gp->phs.push_back(a.jcc_ph(CC::CC_NE));
            a.patch_here(p_not_nil);
            a.mov_ri64(R::RDX, (uint64_t)(uintptr_t)ic_ptr);
            a.mov32_mr(R::RDX, (int32_t)offsetof(IC, slot), R::RCX);
            a.mov_mr(R::RBX, ddisp, R::R9);
            a.jmp_to(resume_pos);

            a.patch_here(p_nil);
            a.cmp_mi0(R::RAX, (int32_t)offsetof(Tab, mt));
            slow_gp->phs.push_back(a.jcc_ph(CC::CC_NE));
            a.cmp8_mi(R::RAX, (int32_t)offsetof(Tab, is_env), 0);
            slow_gp->phs.push_back(a.jcc_ph(CC::CC_NE));
            a.mov_mr(R::RBX, ddisp, R::R14);
          } else {
            slow_gp->phs.push_back(a.jmp_ph());
          }
        });
      }

      // Single shared cold jit_getprop stub per site!
      add_cold({}, resume_pos, [&, slow_gp, ddisp, key_val, ic_ptr, site_pc, cp, inl_pidx, cur_err]() {
        slow_gp->target_pos = a.pos;
        a.mov_rr(R::RSI, R::R8); a.mov_rr(R::RDI, R::R12);
        a.mov_ri64(R::RDX, key_val); a.mov_ri64(R::RCX, (uint64_t)(uintptr_t)ic_ptr);
        a.call_fn(jit_getprop);
        jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)site_pc, inl_pidx, false});
        emit_check_err_pool(cur_err);
        a.mov_mr(R::RBX, ddisp, R::RAX);
      });
    };
    auto emit_setfield_ic = [&](uint32_t inst, uint32_t c_idx, Val key_val, IC* ic_ptr, uint32_t site_pc, bool tab_is_nomt = false, bool val_is_prim = false) {
      bool val_isk = JGK(inst) != 0;
      Val val_kv = val_isk ? K[c_idx] : 0;
      int32_t val_disp = val_isk ? 0 : reg_disp(c_idx);
      if (val_isk && !VM::is_gc_val(val_kv)) val_is_prim = true;
      a.mov_rr(R::R8, R::RAX);
      PatchPool* slow_sp = &patch_pools.emplace_back();
      if (!tab_is_nomt) {
        a.mov_rr(R::RCX, R::RAX); a.shr_ri(R::RCX, 48); a.cmp32_ri(R::RCX, 0xFFFB);
        slow_sp->phs.push_back(a.jcc_ph(CC::CC_NE));
      }
      a.and_rr(R::RAX, R::R15);
      if (!tab_is_nomt) {
        a.cmp_mi0(R::RAX, (int32_t)offsetof(Tab, mt));
        slow_sp->phs.push_back(a.jcc_ph(CC::CC_NE));
        a.cmp8_mi(R::RAX, (int32_t)offsetof(Tab, is_env), 0);
        slow_sp->phs.push_back(a.jcc_ph(CC::CC_NE));
      }
      a.mov_ri64(R::RDX, (uint64_t)(uintptr_t)ic_ptr);
      a.mov32_rm(R::RCX, R::RDX, (int32_t)offsetof(IC, slot));
      a.cmp32_rm(R::RCX, R::RAX, (int32_t)offsetof(Tab, hcap));
      slow_sp->phs.push_back(a.jcc_ph(CC::CC_AE));
      a.mov_rm(R::RDX, R::RAX, (int32_t)offsetof(Tab, entries));
      a.shl_ri(R::RCX, 4);
      a.mov_ri64(R::R9, key_val);
      a.cmp_mr_sib(R::RDX, R::RCX, 0, 0, R::R9);
      size_t s4 = a.jcc_ph(CC::CC_NE);
      if (val_isk) a.mov_ri64(R::R10, val_kv); else a.mov_rm(R::R10, R::RBX, val_disp);
      a.mov_mr_sib(R::RDX, R::RCX, 0, 8, R::R10);
      size_t do_ver = 0;
      if (!tab_is_nomt) {
        a.cmp32_mi(R::RAX, (int32_t)offsetof(Tab, ver), 1);
        do_ver = a.jcc_ph(CC::CC_E);
      }
      size_t do_wb = 0;
      if (!val_is_prim) {
        a.cmp8_mi(R::RAX, (int32_t)offsetof(Tab, gen), 1);
        do_wb = a.jcc_ph(CC::CC_E);
      }
      size_t resume_pos = a.pos;

      if (do_ver) {
        uint64_t kbit = is_str(key_val) ? (1ULL << (as_str(key_val)->hash & 63)) : ~0ULL;
        add_cold({do_ver}, resume_pos, [&, kbit, key_val, val_is_prim, resume_pos]() {
          if (kbit != ~0ULL) {
            a.mov_ri64(R::R9, kbit);
            a.mov_rm(R::R11, R::RAX, (int32_t)offsetof(Tab, pinned_mask));
            a.test_rr(R::R11, R::R9);
            size_t np = a.jcc_ph(CC::CC_E);
            a.mov_mr(R::RBP, -296, R::RAX); a.mov_mr(R::RBP, -304, R::R10);
            a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX); a.mov_ri64(R::RDX, key_val);
            a.call_fn(jit_tab_bump_ver_str);
            a.mov_rm(R::R10, R::RBP, -304); a.mov_rm(R::RAX, R::RBP, -296);
            a.patch_here(np);
          } else {
            a.mov32_mi(R::RAX, (int32_t)offsetof(Tab, ver), 2);
          }
          if (!val_is_prim) {
            a.cmp8_mi(R::RAX, (int32_t)offsetof(Tab, gen), 1);
            a.jcc_to(CC::CC_NE, resume_pos);
            a.cmp_rr(R::R10, R::R14);
            a.jcc_to(CC::CC_BE, resume_pos);
            a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX); a.mov_rr(R::RDX, R::R10);
            a.call_fn(jit_wb_val);
          }
        });
      }
      if (do_wb) {
        add_cold({do_wb}, resume_pos, [&, resume_pos]() {
          a.cmp_rr(R::R10, R::R14);
          a.jcc_to(CC::CC_BE, resume_pos);
          a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX); a.mov_rr(R::RDX, R::R10);
          a.call_fn(jit_wb_val);
        });
      }

      // Cold 4-probe insert/update -> shared slow_sp!
      add_cold({s4}, resume_pos, [&, val_isk, val_kv, val_disp, val_is_prim, key_val, ic_ptr, slow_sp, resume_pos]() {
        if (is_str(key_val)) {
          a.mov32_rm(R::RDI, R::RAX, (int32_t)offsetof(Tab, hcap));
          a.sub_ri(R::RDI, 1);
          a.mov_ri32(R::RCX, as_str(key_val)->hash);
          a.and_rr(R::RCX, R::RDI);
          a.mov_ri64(R::R9, key_val);
          a.mov_ri32(R::R10, 4);
          size_t p_lp = a.pos;
          a.mov_rr(R::R11, R::RCX); a.shl_ri(R::R11, 4);
          a.cmp_mr_sib(R::RDX, R::R11, 0, 0, R::R9);
          size_t p_hit = a.jcc_ph(CC::CC_E);
          a.cmp_mr_sib(R::RDX, R::R11, 0, 0, R::R14);
          size_t p_nil = a.jcc_ph(CC::CC_E);
          a.add_ri(R::RCX, 1); a.and_rr(R::RCX, R::RDI);
          a.sub_ri(R::R10, 1);
          size_t p_bk = a.jcc_ph(CC::CC_NE); a.patch(p_bk, p_lp);
          slow_sp->phs.push_back(a.jmp_ph());

          a.patch_here(p_hit);
          if (val_isk) a.mov_ri64(R::R10, val_kv); else a.mov_rm(R::R10, R::RBX, val_disp);
          a.mov_mr_sib(R::RDX, R::R11, 0, 8, R::R10);
          a.mov_ri64(R::R9, (uint64_t)(uintptr_t)ic_ptr);
          a.mov32_mr(R::R9, (int32_t)offsetof(IC, slot), R::RCX);
          size_t wb_j2 = a.jmp_ph();

          a.patch_here(p_nil);
          if (val_isk) a.mov_ri64(R::R10, val_kv); else a.mov_rm(R::R10, R::RBX, val_disp);
          a.cmp_rr(R::R10, R::R14);
          a.jcc_to(CC::CC_E, resume_pos);
          a.mov32_rm(R::RSI, R::RAX, (int32_t)offsetof(Tab, hcount));
          a.add_ri(R::RSI, 1);
          a.shl_ri(R::RSI, 2);
          a.mov32_rm(R::R9, R::RAX, (int32_t)offsetof(Tab, hcap));
          a.mov_rr(R::RDI, R::R9);
          a.add_rr(R::R9, R::RDI);
          a.add_rr(R::R9, R::RDI);
          a.cmp32_rr(R::RSI, R::R9);
          slow_sp->phs.push_back(a.jcc_ph(CC::CC_A));
          a.mov_ri64(R::R9, key_val);
          a.mov_mr_sib(R::RDX, R::R11, 0, 0, R::R9);
          a.mov_mr_sib(R::RDX, R::R11, 0, 8, R::R10);
          a.inc_m32(R::RAX, (int32_t)offsetof(Tab, hcount));
          a.mov_ri64(R::R9, (uint64_t)(uintptr_t)ic_ptr);
          a.mov32_mr(R::R9, (int32_t)offsetof(IC, slot), R::RCX);
          a.patch_here(wb_j2);
          a.cmp32_mi(R::RAX, (int32_t)offsetof(Tab, ver), 1);
          size_t nv2 = a.jcc_ph(CC::CC_NE);
          a.mov_ri64(R::R9, 1ULL << (as_str(key_val)->hash & 63));
          a.mov_rm(R::R11, R::RAX, (int32_t)offsetof(Tab, pinned_mask));
          a.test_rr(R::R11, R::R9);
          size_t np2 = a.jcc_ph(CC::CC_E);
          a.mov_mr(R::RBP, -296, R::RAX); a.mov_mr(R::RBP, -304, R::R10);
          a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX); a.mov_ri64(R::RDX, key_val);
          a.call_fn(jit_tab_bump_ver_str);
          a.mov_rm(R::R10, R::RBP, -304); a.mov_rm(R::RAX, R::RBP, -296);
          a.patch_here(np2); a.patch_here(nv2);
          if (!val_is_prim) {
            a.cmp8_mi(R::RAX, (int32_t)offsetof(Tab, gen), 1);
            a.jcc_to(CC::CC_NE, resume_pos);
            a.cmp_rr(R::R10, R::R14);
            a.jcc_to(CC::CC_BE, resume_pos);
            a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX); a.mov_rr(R::RDX, R::R10);
            a.call_fn(jit_wb_val);
          }
        } else {
          slow_sp->phs.push_back(a.jmp_ph());
        }
      });

      // Single shared cold jit_setprop stub per site!
      add_cold({}, resume_pos, [&, slow_sp, val_isk, val_kv, val_disp, key_val, ic_ptr, site_pc, cp, inl_pidx, cur_err]() {
        slow_sp->target_pos = a.pos;
        a.mov_rr(R::RDI, R::R12);
        a.mov_rr(R::RSI, R::R8);
        a.mov_ri64(R::RDX, key_val);
        if (val_isk) a.mov_ri64(R::RCX, val_kv); else a.mov_rm(R::RCX, R::RBX, val_disp);
        a.mov_ri64(R::R8, (uint64_t)(uintptr_t)ic_ptr);
        a.call_fn(jit_setprop);
        jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)site_pc, inl_pidx, false});
        emit_check_err_pool(cur_err);
      });
    };

    // Jump targets inside cp
    std::vector<uint8_t> is_target(ncode + 1, 0);
    for (uint32_t i = 0; i < ncode; i++) {
      uint32_t inst = code[i], op = JOP(inst);
      if (op == 56) { int32_t t = (int32_t)(i + 1) + JGsJ(inst); if (t >= 0 && t <= (int32_t)ncode) is_target[t] = 1; }
      else if (op == 74) { uint32_t t = i + 1 + JGBx(inst) + 1; if (t <= ncode) is_target[t] = 1; }
      else if (op == 73 || op == 77) { int32_t t = (int32_t)(i + 1) - (int32_t)JGBx(inst); if (t >= 0 && t <= (int32_t)ncode) is_target[t] = 1; }
      else if (op == 75) { uint32_t t = i + 1 + JGBx(inst); if (t <= ncode) is_target[t] = 1; }
      else if (op == 6) { if (i + 2 <= ncode) is_target[i + 2] = 1; }
      else if (op >= 57 && op <= 67) {
        if (i + 2 <= ncode) is_target[i + 2] = 1;
        if (i + 1 < ncode && JOP(code[i + 1]) == 56) {
          int32_t t = (int32_t)(i + 2) + JGsJ(code[i + 1]);
          if (t >= 0 && t <= (int32_t)ncode) is_target[t] = 1;
        }
      }
    }

    std::vector<size_t>* pc_off_ptr = &pc_off_pools.emplace_back(ncode + 1, 0);
    std::vector<size_t>& pc_off = *pc_off_ptr;
    struct Fixup { size_t ph; uint32_t target_pc; };
    std::vector<Fixup> fixups;

    // Speculative compile-time value hints, basic-block register types & deferred closures
    enum RegType : uint8_t { RT_UNK = 0, RT_FLT = 1, RT_INT48 = 2, RT_PRIM = 3, RT_TAB_NOMT = 4 };
    bool is_captured[256] = {};
    for (uint32_t pi = 0; pi < cp->np; pi++) {
      Proto* chp = cp->protos[pi];
      for (uint32_t u = 0; u < chp->nup; u++) {
        if (chp->updescs[u].instack && chp->updescs[u].idx < 256) is_captured[chp->updescs[u].idx] = true;
      }
    }
    uint8_t rtype[256] = {};
    auto set_rtype = [&](uint32_t r, uint8_t t) { if (r < 256) rtype[r] = is_captured[r] ? RT_UNK : t; };
    auto clear_tab_nomt = [&]() { for (int r = 0; r < 256; r++) if (rtype[r] == RT_TAB_NOMT) rtype[r] = RT_UNK; };
    auto bstate = std::make_unique<EmitBodyState>();
    Val (&hints)[256] = bstate->hints;
    Val (&const_tab)[256] = bstate->const_tab;
    if (ctx.init_hints) {
      for (int k = 0; k < ctx.n_init_hints && k < 256; k++) hints[k] = ctx.init_hints[k];
    }
    DeferredClos (&deferred)[256] = bstate->deferred;
    if (ctx.init_deferred) {
      for (int k = 0; k < ctx.n_init_deferred && k < 256; k++) deferred[k] = ctx.init_deferred[k];
    }
    int kv_top_reg = -1; // valid when VARARG(C==0) just ran in an inlined vararg callee!
    struct PendingHF { bool active = false; uint32_t call_pc = 0; uint32_t a = 0; Str* key = nullptr; } pending_hf;

    auto alloc_seeded_ics = [&](Proto* tcp) -> IC* {
      uint32_t nic = std::max<uint32_t>(1, tcp->ncode);
      IC* child_ics = (IC*)calloc(nic, sizeof(IC));
      if (tcp->ic && tcp->ncode > 0) {
        for (uint32_t k = 0; k < tcp->ncode; k++) {
          child_ics[k].slot = tcp->ic[k].slot;
          child_ics[k].fb_fn = tcp->ic[k].fb_fn;
          child_ics[k].fb_pcall_fn = tcp->ic[k].fb_pcall_fn;
          // Propagate strictly monomorphic obj call/field & Vec3/Quat ICs to inlined copies!
          if (tcp->ic[k].ret_k == 0xFD) {
            child_ics[k].ret_k = 0xFD;
          } else if (tcp->ic[k].t && tcp->ic[k].ptr && tcp->ic[k].ret_k != 0 && tcp->ic[k].ret_k != 0xFE) {
            child_ics[k].t = tcp->ic[k].t;
            child_ics[k].name = tcp->ic[k].name;
            child_ics[k].ptr = tcp->ic[k].ptr;
            child_ics[k].ret_k = tcp->ic[k].ret_k;
          }
          Val ff = child_ics[k].fb_fn, fp = child_ics[k].fb_pcall_fn;
          if ((VM::is_gc_val(ff) && ((GCHdr*)as_ptr(ff))->gen == 0) ||
              (VM::is_gc_val(fp) && ((GCHdr*)as_ptr(fp))->gen == 0)) {
            young_fb_ics.push_back(&child_ics[k]);
          }
        }
      }
      inline_ics.push_back({child_ics, nic});
      return child_ics;
    };

    // Helper: emit inline call to a known Clos* (already guarded!)
    auto emit_inlined_clos = [&](Clos* target_cl, uint32_t arg_start, int ca, int ret_dst, int cr, PatchPool* err_p, PatchPool* ret_p, uint32_t call_pc, bool via_pcall = false, bool is_tail = false, DeferredClos* arg_def = nullptr) {
      Proto* tcp = target_cl->p;
      inline_budget -= (int)tcp->ncode;
      int32_t pidx = inl_pidx;
      if (!is_tail) {
        pidx = (int32_t)jit_inline_frames.size();
        jit_inline_frames.push_back({cp, (int32_t)call_pc, inl_pidx});
      }
      if (via_pcall) {
        int32_t c_idx = (int32_t)jit_inline_frames.size();
        jit_inline_frames.push_back({nullptr, -1, pidx});
        pidx = c_idx;
      }
      int child_ro = std::max<int>((int)cur_reg_end, (int)(ro + (int)arg_start + ca));
      if ((uint32_t)child_ro > total_maxstack) total_maxstack = (uint32_t)child_ro;
      int np = tcp->numparams;
      int cn = ca < np ? ca : np;
      std::unique_ptr<Val[]> child_hints(new Val[256]());
      std::unique_ptr<DeferredClos[]> child_def;
      if (arg_def) child_def.reset(new DeferredClos[256]());
      for (int k = 0; k < cn; k++) {
        if (arg_def && arg_def[k].chp != nullptr) {
          child_def[k] = arg_def[k];
          a.mov_mr(R::RBX, (child_ro + k) * 8, R::R14);
        } else {
          a.mov_rm(R::RAX, R::RBX, reg_disp(arg_start + k));
          a.mov_mr(R::RBX, (child_ro + k) * 8, R::RAX);
        }
        if (arg_start + k < 256) child_hints[k] = hints[arg_start + k];
      }
      for (int k = cn; k < np; k++) {
        a.mov_mr(R::RBX, (child_ro + k) * 8, R::R14);
      }
      int nv = (tcp->flag && ca > np) ? (ca - np) : 0;
      Val v_hints[16] = {};
      for (int k = 0; k < nv && k < 16; k++) {
        if (arg_start + np + k < 256) v_hints[k] = hints[arg_start + np + k];
      }
      IC* child_ics = alloc_seeded_ics(tcp);
      ctx.inline_stack->push_back(tcp);
      auto cctx = std::make_unique<InlineCtx>(InlineCtx{
        tcp, target_cl, target_cl, child_ics, child_ro,
        ret_dst, cr,
        (int)(ro + arg_start + np), nv,
        ctx.depth + 1, err_p, ret_p, ctx.inline_stack,
        child_hints.get(), cn, v_hints, pidx, false, {},
        child_def ? child_def.get() : nullptr, child_def ? cn : 0
      });
      self_emit(self_emit, *cctx);
      ctx.inline_stack->pop_back();
    };
    auto emit_inlined_proto_fused = [&](Proto* tcp, const JitUpvBind* ubinds, uint32_t arg_start, int ca, int ret_dst, int cr, PatchPool* err_p, PatchPool* ret_p, uint32_t call_pc, bool via_pcall) {
      inline_budget -= (int)tcp->ncode;
      int32_t pidx = (int32_t)jit_inline_frames.size();
      jit_inline_frames.push_back({cp, (int32_t)call_pc, inl_pidx});
      if (via_pcall) {
        int32_t c_idx = (int32_t)jit_inline_frames.size();
        jit_inline_frames.push_back({nullptr, -1, pidx});
        pidx = c_idx;
      }
      int child_ro = std::max<int>((int)cur_reg_end, (int)(ro + (int)arg_start + ca));
      if ((uint32_t)child_ro > total_maxstack) total_maxstack = (uint32_t)child_ro;
      int np = tcp->numparams;
      int cn = ca < np ? ca : np;
      std::unique_ptr<Val[]> child_hints(new Val[256]());
      for (int k = 0; k < cn; k++) {
        a.mov_rm(R::RAX, R::RBX, reg_disp(arg_start + k));
        a.mov_mr(R::RBX, (child_ro + k) * 8, R::RAX);
        if (arg_start + k < 256) child_hints[k] = hints[arg_start + k];
      }
      for (int k = cn; k < np; k++) a.mov_mr(R::RBX, (child_ro + k) * 8, R::R14);
      int nv = (tcp->flag && ca > np) ? (ca - np) : 0;
      Val v_hints[16] = {};
      for (int k = 0; k < nv && k < 16; k++) {
        if (arg_start + np + k < 256) v_hints[k] = hints[arg_start + np + k];
      }
      IC* child_ics = alloc_seeded_ics(tcp);
      ctx.inline_stack->push_back(tcp);
      auto cctx = std::make_unique<InlineCtx>(InlineCtx{
        tcp, nullptr, nullptr, child_ics, child_ro,
        ret_dst, cr,
        (int)(ro + arg_start + np), nv,
        ctx.depth + 1, err_p, ret_p, ctx.inline_stack,
        child_hints.get(), cn, v_hints, pidx, true, {},
        nullptr, 0
      });
      for (uint32_t u = 0; u < tcp->nup && u < 64; u++) cctx->upv_bind[u] = ubinds[u];
      self_emit(self_emit, *cctx);
      ctx.inline_stack->pop_back();
    };

    // Helper: emit a single specialized NativeId call (already guarded by fn == make_cfn(nid)!)
    auto emit_spec_native = [&](NativeId nid, uint32_t A, uint32_t B, int ca_known, int32_t cr, IC* ic_ptr, bool is_tail, std::vector<size_t>& slow_js, std::vector<size_t>& done_js, uint32_t site_pc, Str* known_mname = nullptr, bool obj_checked = false, bool is_last = false) -> bool {
      auto write_ret1_reg = [&](int rreg) {
        if (is_tail) {
          if (ctx.ret_dst_reg >= 0) {
            if (ctx.known_nret != 0) {
              a.mov_mr(R::RBX, ctx.ret_dst_reg * 8, rreg);
              for (int k = 1; k < ctx.known_nret; k++) a.mov_mr(R::RBX, (ctx.ret_dst_reg + k) * 8, R::R14);
            }
            if (ctx.known_nret < 0) { a.lea_rm(R::RCX, R::RBX, (ctx.ret_dst_reg + 1) * 8); a.mov_mr(R::RBP, -80, R::RCX); }
            cur_ret->phs.push_back(a.jmp_ph());
          } else {
            a.mov_rm(R::RCX, R::RBP, -48);
            a.cmp_ri(R::RCX, 0); size_t z0 = a.jcc_ph(CC::CC_E);
            a.mov_rm(R::R11, R::RBP, -96);
            a.mov_mr(R::R11, 0, rreg);
            a.cmp_ri(R::RCX, 1); size_t z1 = a.jcc_ph(CC::CC_LE);
            a.mov_ri32(R::RDX, 1);
            size_t zlp = a.pos; a.mov_mr_sib(R::R11, R::RDX, 3, 0, R::R14); a.add_ri(R::RDX, 1); a.cmp_rr(R::RDX, R::RCX);
            size_t zbk = a.jcc_ph(CC::CC_L); a.patch(zbk, zlp);
            a.mov_rr(R::RAX, R::RCX); emit_epilogue();
            a.patch_here(z1); a.mov_ri32(R::RAX, 1); emit_epilogue();
            a.patch_here(z0); a.mov_ri32(R::RAX, 0); emit_epilogue();
          }
        } else {
          if (cr != 0) {
            a.mov_mr(R::RBX, reg_disp(A), rreg);
            for (int k = 1; k < cr; k++) a.mov_mr(R::RBX, reg_disp(A + k), R::R14);
          }
          if (cr < 0) { a.lea_rm(R::RCX, R::RBX, reg_disp(A + 1)); a.mov_mr(R::RBP, -80, R::RCX); }
          if (!is_last) done_js.push_back(a.jmp_ph());
        }
      };
      if (nid == NF_MATH_ABS && ca_known == 1) {
        a.mov_rm(R::R8, R::RBX, reg_disp(A + 1));
        if (rtype[A + 1] != RT_FLT) { a.cmp_rr(R::R8, R::R14); slow_js.push_back(a.jcc_ph(CC::CC_AE)); }
        a.btr_ri(R::R8, 63);
        write_ret1_reg(R::R8);
        return true;
      }
      if (nid == NF_MATH_SQRT && ca_known == 1) {
        if (rtype[A + 1] == RT_FLT) {
          a.movsd_xm(0, R::RBX, reg_disp(A + 1));
        } else {
          a.mov_rm(R::R8, R::RBX, reg_disp(A + 1));
          a.cmp_rr(R::R8, R::R14); slow_js.push_back(a.jcc_ph(CC::CC_AE));
          a.movq_xr(0, R::R8);
        }
        a.sqrtsd(0, 0);
        a.ucomisd(0, 0); slow_js.push_back(a.jcc_ph(CC::CC_P));
        a.movq_rx(R::R8, 0);
        write_ret1_reg(R::R8);
        return true;
      }
      if (nid == NF_TOSTRING && ca_known == 1) {
        a.mov_rm(R::RCX, R::RBX, reg_disp(A + 1));
        if (rtype[A + 1] != RT_INT48) {
          a.mov_rr(R::RDX, R::RCX); a.shr_ri(R::RDX, 48); a.cmp32_ri(R::RDX, 0xFFF9); slow_js.push_back(a.jcc_ph(CC::CC_NE));
        }
        a.shl_ri(R::RCX, 16); a.sar_ri(R::RCX, 16);
        a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RCX);
        a.call_fn(jit_tostring_int);
        a.mov_rr(R::R8, R::RAX);
        write_ret1_reg(R::R8);
        return true;
      }
      if (nid == NF_IPAIRS && ca_known == 1 && !is_tail) {
        a.mov_rm(R::R8, R::RBX, reg_disp(A + 1));
        if (cr != 0) {
          a.mov_ri64(R::RCX, make_cfn(NF_IPAIRS_ITER));
          a.mov_mr(R::RBX, reg_disp(A), R::RCX);
          if (cr < 0 || cr >= 2) a.mov_mr(R::RBX, reg_disp(A + 1), R::R8);
          if (cr < 0 || cr >= 3) { a.mov_ri64(R::RCX, make_int(0)); a.mov_mr(R::RBX, reg_disp(A + 2), R::RCX); }
          for (int k = 3; k < cr; k++) a.mov_mr(R::RBX, reg_disp(A + k), R::R14);
          if (cr < 0) {
            a.mov_mr(R::RBX, reg_disp(A + 3), R::R14);
            a.lea_rm(R::RCX, R::RBX, reg_disp(A + 4)); a.mov_mr(R::RBP, -80, R::RCX);
          }
        }
        if (!is_last) done_js.push_back(a.jmp_ph());
        return true;
      }
      if (nid == NF_OBJ_ADDR && ca_known == 1) {
        if (!obj_checked) {
          a.mov_rm(R::R8, R::RBX, reg_disp(A + 1));
          a.mov_rr(R::RDX, R::R8); a.shr_ri(R::RDX, 48); a.cmp32_ri(R::RDX, 0xFFFE); slow_js.push_back(a.jcc_ph(CC::CC_NE));
          a.and_rr(R::R8, R::R15);
          a.mov_rm(R::R8, R::R8, (int32_t)offsetof(ObjBox, o));
        }
        a.mov_ri64(R::RDX, TAG_INT); a.or_rr(R::R8, R::RDX);
        write_ret1_reg(R::R8);
        return true;
      }

      if (nid == NF_V3_NEW && ca_known == 3) {
        std::vector<size_t> nf_v;
        if (rtype[A + 1] != RT_FLT) { a.mov_rm(R::RCX, R::RBX, reg_disp(A + 1)); a.cmp_rr(R::RCX, R::R14); nf_v.push_back(a.jcc_ph(CC::CC_AE)); }
        if (rtype[A + 2] != RT_FLT) { a.mov_rm(R::RDX, R::RBX, reg_disp(A + 2)); a.cmp_rr(R::RDX, R::R14); nf_v.push_back(a.jcc_ph(CC::CC_AE)); }
        if (rtype[A + 3] != RT_FLT) { a.mov_rm(R::R9,  R::RBX, reg_disp(A + 3)); a.cmp_rr(R::R9,  R::R14); nf_v.push_back(a.jcc_ph(CC::CC_AE)); }
        a.mov_rm(R::RAX, R::R12, (int32_t)offsetof(VM, fl_box32)); a.test_rr(R::RAX, R::RAX); nf_v.push_back(a.jcc_ph(CC::CC_E));
        a.mov_rm(R::R8, R::RAX, 0); a.mov_mr(R::R12, (int32_t)offsetof(VM, fl_box32), R::R8);
        a.mov_rm(R::R8, R::R12, (int32_t)offsetof(VM, young_head));
        a.mov_mr(R::RAX, (int32_t)offsetof(GCHdr, next), R::R8);
        a.mov_mr(R::R12, (int32_t)offsetof(VM, young_head), R::RAX);
        a.inc_m32(R::R12, (int32_t)offsetof(VM, young_allocs));
        a.mov32_mi(R::RAX, (int32_t)offsetof(GCHdr, kind), (uint32_t)BOX_VEC3);
        a.mov32_mi(R::RAX, (int32_t)offsetof(GCHdr, extra), 0);
        a.movsd_xm(0, R::RBX, reg_disp(A + 1)); a.cvtsd2ss_xx(0, 0); a.movss_mx(R::RAX, (int32_t)offsetof(Box, v) + 0, 0);
        a.movsd_xm(1, R::RBX, reg_disp(A + 2)); a.cvtsd2ss_xx(1, 1); a.movss_mx(R::RAX, (int32_t)offsetof(Box, v) + 4, 1);
        a.movsd_xm(2, R::RBX, reg_disp(A + 3)); a.cvtsd2ss_xx(2, 2); a.movss_mx(R::RAX, (int32_t)offsetof(Box, v) + 8, 2);
        a.mov_ri64(R::RCX, TAG_BOX); a.or_rr(R::RAX, R::RCX);
        size_t ok_v3 = a.pos;
        int32_t a1disp = reg_disp(A + 1);
        add_cold(std::move(nf_v), ok_v3, [&, a1disp, cur_err]() {
          a.mov_rr(R::RDI, R::R12); a.lea_rm(R::RSI, R::RBX, a1disp);
          a.call_fn(jit_v3_new);
          emit_check_err_pool(cur_err);
        });
        a.mov_rr(R::R8, R::RAX);
        write_ret1_reg(R::R8);
        return true;
      }
      if (nid == NF_Q_NEW && ca_known == 4) {
        std::vector<size_t> nf_q;
        if (rtype[A + 1] != RT_FLT) { a.mov_rm(R::RCX, R::RBX, reg_disp(A + 1)); a.cmp_rr(R::RCX, R::R14); nf_q.push_back(a.jcc_ph(CC::CC_AE)); }
        if (rtype[A + 2] != RT_FLT) { a.mov_rm(R::RDX, R::RBX, reg_disp(A + 2)); a.cmp_rr(R::RDX, R::R14); nf_q.push_back(a.jcc_ph(CC::CC_AE)); }
        if (rtype[A + 3] != RT_FLT) { a.mov_rm(R::R9,  R::RBX, reg_disp(A + 3)); a.cmp_rr(R::R9,  R::R14); nf_q.push_back(a.jcc_ph(CC::CC_AE)); }
        if (rtype[A + 4] != RT_FLT) { a.mov_rm(R::R8,  R::RBX, reg_disp(A + 4)); a.cmp_rr(R::R8,  R::R14); nf_q.push_back(a.jcc_ph(CC::CC_AE)); }
        a.mov_rm(R::RAX, R::R12, (int32_t)offsetof(VM, fl_box32)); a.test_rr(R::RAX, R::RAX); nf_q.push_back(a.jcc_ph(CC::CC_E));
        a.mov_rm(R::R8, R::RAX, 0); a.mov_mr(R::R12, (int32_t)offsetof(VM, fl_box32), R::R8);
        a.mov_rm(R::R8, R::R12, (int32_t)offsetof(VM, young_head));
        a.mov_mr(R::RAX, (int32_t)offsetof(GCHdr, next), R::R8);
        a.mov_mr(R::R12, (int32_t)offsetof(VM, young_head), R::RAX);
        a.inc_m32(R::R12, (int32_t)offsetof(VM, young_allocs));
        a.mov32_mi(R::RAX, (int32_t)offsetof(GCHdr, kind), (uint32_t)BOX_QUAT);
        a.mov32_mi(R::RAX, (int32_t)offsetof(GCHdr, extra), 0);
        a.movsd_xm(0, R::RBX, reg_disp(A + 1)); a.cvtsd2ss_xx(0, 0); a.movss_mx(R::RAX, (int32_t)offsetof(Box, v) + rf.q_off[0] * 4, 0);
        a.movsd_xm(1, R::RBX, reg_disp(A + 2)); a.cvtsd2ss_xx(1, 1); a.movss_mx(R::RAX, (int32_t)offsetof(Box, v) + rf.q_off[1] * 4, 1);
        a.movsd_xm(2, R::RBX, reg_disp(A + 3)); a.cvtsd2ss_xx(2, 2); a.movss_mx(R::RAX, (int32_t)offsetof(Box, v) + rf.q_off[2] * 4, 2);
        a.movsd_xm(3, R::RBX, reg_disp(A + 4)); a.cvtsd2ss_xx(3, 3); a.movss_mx(R::RAX, (int32_t)offsetof(Box, v) + rf.q_off[3] * 4, 3);
        a.mov_ri64(R::RCX, TAG_BOX); a.or_rr(R::RAX, R::RCX);
        size_t ok_q = a.pos;
        int32_t a1disp = reg_disp(A + 1);
        add_cold(std::move(nf_q), ok_q, [&, a1disp, cur_err]() {
          a.mov_rr(R::RDI, R::R12); a.lea_rm(R::RSI, R::RBX, a1disp);
          a.call_fn(jit_q_new);
          emit_check_err_pool(cur_err);
        });
        a.mov_rr(R::R8, R::RAX);
        write_ret1_reg(R::R8);
        return true;
      }
      if ((nid == NF_MATH_MIN || nid == NF_MATH_MAX) && ca_known == 2) {
        bool is_min = (nid == NF_MATH_MIN);
        a.mov_rm(R::R8, R::RBX, reg_disp(A + 1));
        a.mov_rm(R::R9, R::RBX, reg_disp(A + 2));
        if (rtype[A + 1] == RT_INT48 && rtype[A + 2] == RT_INT48) {
          a.mov_rr(R::RCX, R::R8); a.shl_ri(R::RCX, 16); a.sar_ri(R::RCX, 16);
          a.mov_rr(R::RDX, R::R9); a.shl_ri(R::RDX, 16); a.sar_ri(R::RDX, 16);
          a.cmp_rr(R::RCX, R::RDX);
          size_t keep_a = a.jcc_ph(is_min ? CC::CC_LE : CC::CC_GE);
          a.mov_rr(R::R8, R::R9);
          a.patch_here(keep_a);
          write_ret1_reg(R::R8);
          return true;
        }
        size_t nf1 = 0, nf2 = 0;
        if (rtype[A + 1] != RT_FLT) { a.cmp_rr(R::R8, R::R14); nf1 = a.jcc_ph(CC::CC_AE); }
        if (rtype[A + 2] != RT_FLT) { a.cmp_rr(R::R9, R::R14); nf2 = a.jcc_ph(CC::CC_AE); }
        a.movq_xr(0, R::R8); a.movq_xr(1, R::R9);
        if (is_min) a.ucomisd(1, 0); else a.ucomisd(0, 1);
        slow_js.push_back(a.jcc_ph(CC::CC_P));
        size_t keep_a = a.jcc_ph(CC::CC_AE);
        a.mov_rr(R::R8, R::R9);
        a.patch_here(keep_a);
        if (nf1 || nf2) {
          size_t mm_ok = a.pos;
          // Handle mixed (int48, int48), (flt, int48), (int48, flt) in cold stub before slow_js!
          size_t to_slow = a.jmp_ph();
          if (nf1) a.patch_here(nf1);
          if (nf2) a.patch_here(nf2);
          // Load xmm0 from R8 (flt or int48)
          a.cmp_rr(R::R8, R::R14); size_t r8_f = a.jcc_ph(CC::CC_B);
          a.mov_rr(R::RCX, R::R8); a.shr_ri(R::RCX, 48); a.cmp32_ri(R::RCX, 0xFFF9); slow_js.push_back(a.jcc_ph(CC::CC_NE));
          a.mov_rr(R::RCX, R::R8); a.shl_ri(R::RCX, 16); a.sar_ri(R::RCX, 16); a.cvtsi2sd_xr(0, R::RCX);
          size_t r8_ok = a.jmp_ph();
          a.patch_here(r8_f); a.movq_xr(0, R::R8);
          a.patch_here(r8_ok);
          // Load xmm1 from R9 (flt or int48)
          a.cmp_rr(R::R9, R::R14); size_t r9_f = a.jcc_ph(CC::CC_B);
          a.mov_rr(R::RCX, R::R9); a.shr_ri(R::RCX, 48); a.cmp32_ri(R::RCX, 0xFFF9); slow_js.push_back(a.jcc_ph(CC::CC_NE));
          a.mov_rr(R::RCX, R::R9); a.shl_ri(R::RCX, 16); a.sar_ri(R::RCX, 16); a.cvtsi2sd_xr(1, R::RCX);
          size_t r9_ok = a.jmp_ph();
          a.patch_here(r9_f); a.movq_xr(1, R::R9);
          a.patch_here(r9_ok);
          if (is_min) a.ucomisd(1, 0); else a.ucomisd(0, 1);
          slow_js.push_back(a.jcc_ph(CC::CC_P));
          size_t keep_a2 = a.jcc_ph(CC::CC_AE);
          a.mov_rr(R::R8, R::R9);
          a.patch_here(keep_a2);
          a.patch_here(to_slow);
          (void)mm_ok;
        }
        write_ret1_reg(R::R8);
        return true;
      }
      if (nid == NF_TAB_INSERT && ca_known == 2) {
        a.mov_rm(R::RAX, R::RBX, reg_disp(A + 1));
        if (rtype[A + 1] != RT_TAB_NOMT) {
          a.mov_rr(R::RCX, R::RAX); a.shr_ri(R::RCX, 48); a.cmp32_ri(R::RCX, 0xFFFB);
          slow_js.push_back(a.jcc_ph(CC::CC_NE));
        }
        a.and_rr(R::RAX, R::R15);
        if (rtype[A + 1] != RT_TAB_NOMT) {
          a.cmp_mi0(R::RAX, (int32_t)offsetof(Tab, mt));
          slow_js.push_back(a.jcc_ph(CC::CC_NE));
        }
        a.mov_rm(R::R8, R::RBX, reg_disp(A + 2));
        a.cmp_rr(R::R8, R::R14);
        slow_js.push_back(a.jcc_ph(CC::CC_E));
        a.mov32_rm(R::RCX, R::RAX, (int32_t)offsetof(Tab, asize));
        a.cmp32_rm(R::RCX, R::RAX, (int32_t)offsetof(Tab, acap));
        slow_js.push_back(a.jcc_ph(CC::CC_AE));
        a.mov_rm(R::RDX, R::RAX, (int32_t)offsetof(Tab, arr));
        a.test_rr(R::RCX, R::RCX);
        size_t sz_zero = a.jcc_ph(CC::CC_E);
        a.cmp_mr_sib(R::RDX, R::RCX, 3, -8, R::R14);
        slow_js.push_back(a.jcc_ph(CC::CC_E));
        a.patch_here(sz_zero);
        a.cmp_mr_sib(R::RDX, R::RCX, 3, 0, R::R14);
        slow_js.push_back(a.jcc_ph(CC::CC_NE));
        a.mov_mr_sib(R::RDX, R::RCX, 3, 0, R::R8);
        a.add_ri(R::RCX, 1);
        a.mov32_mr(R::RAX, (int32_t)offsetof(Tab, asize), R::RCX);
        bool v_prim = (rtype[A + 2] == RT_FLT || rtype[A + 2] == RT_INT48 || rtype[A + 2] == RT_PRIM);
        if (!v_prim) {
          a.cmp8_mi(R::RAX, (int32_t)offsetof(Tab, gen), 1);
          size_t do_wb = a.jcc_ph(CC::CC_E);
          size_t wb_resume = a.pos;
          add_cold({do_wb}, wb_resume, [&, wb_resume]() {
            a.cmp_rr(R::R8, R::R14);
            a.jcc_to(CC::CC_BE, wb_resume);
            a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX); a.mov_rr(R::RDX, R::R8);
            a.call_fn(jit_wb_val);
          });
        }
        if (is_tail) {
          if (ctx.ret_dst_reg >= 0) {
            for (int k = 0; k < ctx.known_nret; k++) a.mov_mr(R::RBX, (ctx.ret_dst_reg + k) * 8, R::R14);
            if (ctx.known_nret < 0) { a.lea_rm(R::RCX, R::RBX, ctx.ret_dst_reg * 8); a.mov_mr(R::RBP, -80, R::RCX); }
            cur_ret->phs.push_back(a.jmp_ph());
          } else {
            a.mov_rm(R::RCX, R::RBP, -48); a.cmp_ri(R::RCX, 0); size_t z0 = a.jcc_ph(CC::CC_LE);
            a.mov_rm(R::R11, R::RBP, -96);
            a.mov_ri32(R::RDX, 0);
            size_t lp = a.pos; a.mov_mr_sib(R::R11, R::RDX, 3, 0, R::R14); a.add_ri(R::RDX, 1); a.cmp_rr(R::RDX, R::RCX);
            size_t bk = a.jcc_ph(CC::CC_L); a.patch(bk, lp);
            a.mov_rr(R::RAX, R::RCX); emit_epilogue();
            a.patch_here(z0); a.mov_ri32(R::RAX, 0); emit_epilogue();
          }
        } else {
          for (int k = 0; k < cr; k++) a.mov_mr(R::RBX, reg_disp(A + k), R::R14);
          if (cr < 0) { a.lea_rm(R::RCX, R::RBX, reg_disp(A)); a.mov_mr(R::RBP, -80, R::RCX); }
          if (!is_last) done_js.push_back(a.jmp_ph());
        }
        return true;
      }

      // Helper to emit specialized Ret -> Val conversion into R8 from [rbp - 256]
      if (nid == NF_OBJ_CALL && (ca_known < 0 || ca_known >= 2)) {
        a.mov_rr(R::RDI, R::R12);
        a.lea_rm(R::RSI, R::RBX, reg_disp(A + 1));
        if (ca_known >= 0) a.mov_ri32(R::RDX, ca_known);
        else { a.mov_rm(R::RDX, R::RBP, -80); a.sub_rr(R::RDX, R::RSI); a.sar_ri(R::RDX, 3); }
        if (is_tail && ctx.ret_dst_reg < 0) {
          a.mov_rm(R::RCX, R::RBP, -96); a.mov_rm(R::R8, R::RBP, -48);
          a.mov_ri64(R::R9, (uint64_t)(uintptr_t)ic_ptr);
          call_site(jit_obj_call_fast, site_pc); emit_epilogue();
        } else {
          int dreg = is_tail ? ctx.ret_dst_reg : (ro + (int)A);
          int dr = is_tail ? ctx.known_nret : cr;
          a.lea_rm(R::RCX, R::RBX, dreg * 8);
          a.mov_ri32s(R::R8, dr);
          a.mov_ri64(R::R9, (uint64_t)(uintptr_t)ic_ptr);
          call_site(jit_obj_call_fast, site_pc); emit_check_err();
          if (dr < 0) { a.cdqe(); a.lea_sib8(R::RCX, R::RBX, R::RAX, dreg * 8); a.mov_mr(R::RBP, -80, R::RCX); }
          if (is_tail) cur_ret->phs.push_back(a.jmp_ph()); else if (!is_last) done_js.push_back(a.jmp_ph());
        }
        return true;
      }
      if (nid == NF_OBJ_FIELD && ca_known == 2) {
        a.mov_rr(R::RDI, R::R12);
        a.lea_rm(R::RSI, R::RBX, reg_disp(A + 1));
        a.mov_ri32(R::RDX, 2);
        if (is_tail && ctx.ret_dst_reg < 0) {
          a.mov_rm(R::RCX, R::RBP, -96); a.mov_rm(R::R8, R::RBP, -48);
          a.mov_ri64(R::R9, (uint64_t)(uintptr_t)ic_ptr);
          call_site(jit_obj_field_fast, site_pc); emit_epilogue();
        } else {
          int dreg = is_tail ? ctx.ret_dst_reg : (ro + (int)A);
          int dr = is_tail ? ctx.known_nret : cr;
          a.lea_rm(R::RCX, R::RBX, dreg * 8);
          a.mov_ri32s(R::R8, dr);
          a.mov_ri64(R::R9, (uint64_t)(uintptr_t)ic_ptr);
          call_site(jit_obj_field_fast, site_pc); emit_check_err();
          if (dr < 0) { a.cdqe(); a.lea_sib8(R::RCX, R::RBX, R::RAX, dreg * 8); a.mov_mr(R::RBP, -80, R::RCX); }
          if (is_tail) cur_ret->phs.push_back(a.jmp_ph()); else if (!is_last) done_js.push_back(a.jmp_ph());
        }
        return true;
      }
      if (nid == NF_FD_DATA && ca_known == 2) {
        a.mov_rr(R::RDI, R::R12);
        a.lea_rm(R::RSI, R::RBX, reg_disp(A + 1));
        a.mov_ri32(R::RDX, 2);
        if (is_tail && ctx.ret_dst_reg < 0) {
          a.mov_rm(R::RCX, R::RBP, -96); a.mov_rm(R::R8, R::RBP, -48);
          call_site(jit_fd_data_fast, site_pc); emit_epilogue();
        } else {
          int dreg = is_tail ? ctx.ret_dst_reg : (ro + (int)A);
          int dr = is_tail ? ctx.known_nret : cr;
          a.lea_rm(R::RCX, R::RBX, dreg * 8);
          a.mov_ri32s(R::R8, dr);
          call_site(jit_fd_data_fast, site_pc); emit_check_err();
          if (dr < 0) { a.cdqe(); a.lea_sib8(R::RCX, R::RBX, R::RAX, dreg * 8); a.mov_mr(R::RBP, -80, R::RCX); }
          if (is_tail) cur_ret->phs.push_back(a.jmp_ph()); else if (!is_last) done_js.push_back(a.jmp_ph());
        }
        return true;
      }
      return false;
    };

    for (uint32_t i = 0; i < ncode; i++) {
      pc_off[i] = a.pos;
      if (is_target[i]) {
        memset(hints, 0, sizeof(hints));
        memset(const_tab, 0, sizeof(const_tab));
        memset(rtype, 0, sizeof(rtype));
        memset(deferred, 0, sizeof(deferred));
        if (ctx.init_deferred) {
          for (int k = 0; k < ctx.n_init_deferred && k < 256; k++) {
            if (ctx.init_deferred[k].chp) deferred[k] = ctx.init_deferred[k];
          }
        }
        kv_top_reg = -1;
      }
      uint32_t inst = code[i];
      uint32_t op = JOP(inst);
      uint32_t A = JGA(inst), B = JGB(inst), C = JGC(inst);
      bool Kbit = JGK(inst) != 0;
      if (op != 68 && op != 69 && op != 70 && op != 78) kv_top_reg = -1;

      auto emit_materialize_def = [&](const DeferredClos& dc, int32_t dest_disp) {
        if (!dc.chp) return;
        JitUpvBind* uarr = dc.chp->nup ? (JitUpvBind*)bump(dc.chp->nup * sizeof(JitUpvBind)) : nullptr;
        if (uarr) memcpy(uarr, dc.ubinds, dc.chp->nup * sizeof(JitUpvBind));
        a.mov_rr(R::RDI, R::R12);
        a.mov_ri64(R::RSI, (uint64_t)(uintptr_t)dc.chp);
        a.mov_rr(R::RDX, R::RBX);
        a.mov_rr(R::RCX, R::R13);
        a.mov_ri64(R::R8, (uint64_t)(uintptr_t)uarr);
        a.call_fn(jit_closure_ubind);
        a.mov_mr(R::RBX, dest_disp, R::RAX);
      };

      switch (op) {
        case 0: // MOVE
          if (deferred[B].chp) {
            deferred[A] = deferred[B];
            a.mov_mr(R::RBX, reg_disp(A), R::R14);
            set_rtype(A, RT_UNK);
          } else {
            deferred[A].chp = nullptr;
            a.mov_rm(R::RAX, R::RBX, reg_disp(B));
            a.mov_mr(R::RBX, reg_disp(A), R::RAX);
            set_rtype(A, rtype[B]);
          }
          hints[A] = hints[B];
          break;
        case 1: // LOADI
          a.mov_ri64(R::RAX, make_int(JGsBx(inst)));
          a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          hints[A] = 0; deferred[A].chp = nullptr; set_rtype(A, RT_INT48);
          break;
        case 2: // LOADF
          a.mov_ri64(R::RAX, make_flt((double)JGsBx(inst)));
          a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          hints[A] = 0; deferred[A].chp = nullptr; set_rtype(A, RT_FLT);
          break;
        case 3: { // LOADK
          Val kv = K[JGBx(inst)];
          a.mov_ri64(R::RAX, kv);
          a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          hints[A] = kv; deferred[A].chp = nullptr;
          set_rtype(A, is_flt(kv) ? RT_FLT : (is_int48(kv) ? RT_INT48 : (!VM::is_gc_val(kv) ? RT_PRIM : RT_UNK)));
          break;
        }
        case 4: { // LOADKX
          uint32_t ax = code[i + 1] >> 7;
          Val kv = K[ax];
          a.mov_ri64(R::RAX, kv);
          a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          hints[A] = kv; deferred[A].chp = nullptr;
          set_rtype(A, is_flt(kv) ? RT_FLT : (is_int48(kv) ? RT_INT48 : (!VM::is_gc_val(kv) ? RT_PRIM : RT_UNK)));
          pc_off[++i] = a.pos;
          break;
        }
        case 5: // LOADFALSE
          a.mov_ri64(R::RAX, V_FALSE);
          a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          hints[A] = 0; deferred[A].chp = nullptr; set_rtype(A, RT_PRIM);
          break;
        case 6: // LFALSESKIP
          a.mov_ri64(R::RAX, V_FALSE);
          a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          hints[A] = 0; deferred[A].chp = nullptr; set_rtype(A, RT_PRIM);
          fixups.push_back({a.jmp_ph(), i + 2});
          break;
        case 7: // LOADTRUE
          a.mov_ri64(R::RAX, V_TRUE);
          a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          hints[A] = 0; deferred[A].chp = nullptr; set_rtype(A, RT_PRIM);
          break;
        case 8: // LOADNIL
          for (uint32_t k = 0; k <= B; k++) { a.mov_mr(R::RBX, reg_disp(A + k), R::R14); hints[A + k] = 0; deferred[A + k].chp = nullptr; set_rtype(A + k, RT_PRIM); }
          break;
        case 9: // GETUPVAL
          if (ctx.has_upv_bind && ctx.upv_bind[B].kind == 2) {
            a.mov_rm(R::RAX, R::RBX, (int32_t)ctx.upv_bind[B].idx * 8);
          } else {
            emit_load_upv_ptr(R::RAX, B);
            a.mov_rm(R::RAX, R::RAX, (int32_t)offsetof(Upval, loc));
            a.mov_rm(R::RAX, R::RAX, 0);
          }
          a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          hints[A] = 0; const_tab[A] = 0; deferred[A].chp = nullptr; rtype[A] = RT_UNK;
          if (tier2 && ctx.hint_cl && B < ctx.hint_cl->nup) {
            Val hv = *ctx.hint_cl->upvs[B]->loc;
            if (is_tab(hv) || is_cfn(hv) || is_clos(hv)) {
              hints[A] = hv;
              if (is_tab(hv) && as_tab(hv)->gen >= 1) const_tab[A] = hv;
            }
          }
          break;
        case 10: { // SETUPVAL
          if (rtype[A] == RT_TAB_NOMT) clear_tab_nomt();
          if (ctx.has_upv_bind && ctx.upv_bind[B].kind == 2) {
            a.mov_rm(R::RCX, R::RBX, reg_disp(A));
            a.mov_mr(R::RBX, (int32_t)ctx.upv_bind[B].idx * 8, R::RCX);
          } else {
            emit_load_upv_ptr(R::RAX, B);
            a.mov_rm(R::RDX, R::RAX, (int32_t)offsetof(Upval, loc));
            a.mov_rm(R::RCX, R::RBX, reg_disp(A));
            a.mov_mr(R::RDX, 0, R::RCX);
            bool v_prim = (rtype[A] == RT_FLT || rtype[A] == RT_INT48 || rtype[A] == RT_PRIM);
            if (!v_prim) {
              a.cmp8_mi(R::RAX, (int32_t)offsetof(Upval, gen), 1);
              size_t do_wb = a.jcc_ph(CC::CC_E);
              size_t wb_res = a.pos;
              add_cold({do_wb}, wb_res, [&, wb_res]() {
                a.cmp_rr(R::RCX, R::R14);
                a.jcc_to(CC::CC_BE, wb_res);
                a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX); a.mov_rr(R::RDX, R::RCX);
                a.call_fn(jit_wb_val);
              });
            }
          }
          break;
        }
        case 11: { // GETTABUP (with Tier-2 Tab::ver version-guarded constant folding & GETTABUP+GETFIELD fusion!)
          if (ctx.has_upv_bind && ctx.upv_bind[B].kind == 2) {
            a.mov_rm(R::RAX, R::RBX, (int32_t)ctx.upv_bind[B].idx * 8);
          } else {
            emit_load_upv_ptr(R::RAX, B);
            a.mov_rm(R::RAX, R::RAX, (int32_t)offsetof(Upval, loc));
            a.mov_rm(R::RAX, R::RAX, 0);
          }
          bool folded_gtu = false;
          if (tier2 && ctx.hint_cl && B < ctx.hint_cl->nup && is_str(K[C])) {
            Val uv = *ctx.hint_cl->upvs[B]->loc;
            if (is_tab(uv) && !as_tab(uv)->mt && as_tab(uv)->gen >= 1 && as_tab(uv)->ver <= 1) {
              Tab* t1 = as_tab(uv);
              Val v1 = tab_get_str(t1, K[C]);
              // Fused GETTABUP A, B, K[C] + GETFIELD A2, A, K[C2] (e.g. math.abs, Vector3f.new, table.insert, M.fn)!
              if (is_tab(v1) && !as_tab(v1)->mt && !as_tab(v1)->is_env &&
                  as_tab(v1)->gen >= 1 && as_tab(v1)->ver <= 1 &&
                  i + 1 < ncode && !is_target[i + 1] && JOP(code[i + 1]) == 14 && JGB(code[i + 1]) == A) {
                uint32_t ni = code[i + 1];
                uint32_t A2 = JGA(ni), C2 = JGC(ni);
                if (is_str(K[C2]) && (A2 == A || is_reg_dead_after(code, ncode, i + 2, A))) {
                  Tab* t2 = as_tab(v1);
                  Val v2 = tab_get_str(t2, K[C2]);
                  if (is_cfn(v2) || (is_clos(v2) && as_clos(v2)->gen >= 1)) {
                    pin_tab_key(t1, K[C]);
                    pin_tab_key(t2, K[C2]);
                    add_jit_dep(p, t1); add_jit_dep(p, t2);
                    if (VM::is_gc_val(v2)) add_jit_dep(p, (GCHdr*)as_ptr(v2));
                    a.mov_ri64(R::RCX, uv); a.cmp_rr(R::RAX, R::RCX); size_t m1 = a.jcc_ph(CC::CC_NE);
                    a.mov_ri64(R::RDX, (uint64_t)(uintptr_t)t1);
                    a.cmp32_mi(R::RDX, (int32_t)offsetof(Tab, ver), 1); size_t m2 = a.jcc_ph(CC::CC_NE);
                    a.mov_ri64(R::RDX, (uint64_t)(uintptr_t)t2);
                    a.cmp32_mi(R::RDX, (int32_t)offsetof(Tab, ver), 1); size_t m3 = a.jcc_ph(CC::CC_NE);
                    a.mov_ri64(R::RCX, v2);
                    a.mov_mr(R::RBX, reg_disp(A2), R::RCX);
                    size_t resume = a.pos;
                    int32_t da = reg_disp(A), da2 = reg_disp(A2);
                    Val k1 = K[C], k2 = K[C2];
                    IC *ic1 = &ctx.site_ics[i], *ic2 = &ctx.site_ics[i + 1];
                    uint32_t spc1 = i, spc2 = i + 1;
                    add_cold({m1, m2, m3}, resume, [&, da, da2, k1, k2, ic1, ic2, spc1, spc2, cp, inl_pidx, cur_err, t1, t2, p]() {
                      a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX);
                      a.mov_ri64(R::RDX, k1); a.mov_ri64(R::RCX, (uint64_t)(uintptr_t)ic1);
                      a.call_fn(jit_getprop);
                      jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc1, inl_pidx, false});
                      emit_check_err_pool(cur_err);
                      if (da != da2) a.mov_mr(R::RBX, da, R::RAX);
                      a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX);
                      a.mov_ri64(R::RDX, k2); a.mov_ri64(R::RCX, (uint64_t)(uintptr_t)ic2);
                      a.call_fn(jit_getprop);
                      jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc2, inl_pidx, false});
                      emit_check_err_pool(cur_err);
                      a.mov_mr(R::RBX, da2, R::RAX);
                      a.mov_ri64(R::RDI, (uint64_t)(uintptr_t)p);
                      a.mov_ri64(R::RSI, (uint64_t)(uintptr_t)t1);
                      a.mov_ri64(R::RDX, (uint64_t)(uintptr_t)t2);
                      a.call_fn(jit_ver_deopt);
                    });
                    pc_off[++i] = a.pos;
                    hints[A] = 0; const_tab[A] = 0; deferred[A].chp = nullptr; rtype[A] = RT_UNK;
                    hints[A2] = v2; const_tab[A2] = 0; deferred[A2].chp = nullptr; rtype[A2] = RT_UNK;
                    folded_gtu = true;
                  }
                }
              }
              if (!folded_gtu && (is_cfn(v1) || (is_clos(v1) && as_clos(v1)->gen >= 1))) {
                pin_tab_key(t1, K[C]);
                add_jit_dep(p, t1);
                if (VM::is_gc_val(v1)) add_jit_dep(p, (GCHdr*)as_ptr(v1));
                a.mov_ri64(R::RCX, uv); a.cmp_rr(R::RAX, R::RCX); size_t m1 = a.jcc_ph(CC::CC_NE);
                a.mov_ri64(R::RDX, (uint64_t)(uintptr_t)t1);
                a.cmp32_mi(R::RDX, (int32_t)offsetof(Tab, ver), 1); size_t m2 = a.jcc_ph(CC::CC_NE);
                a.mov_ri64(R::RCX, v1);
                a.mov_mr(R::RBX, reg_disp(A), R::RCX);
                size_t resume = a.pos;
                int32_t da = reg_disp(A); Val k1 = K[C]; IC* ic1 = &ctx.site_ics[i]; uint32_t spc1 = i;
                add_cold({m1, m2}, resume, [&, da, k1, ic1, spc1, cp, inl_pidx, cur_err, t1, p]() {
                  a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX);
                  a.mov_ri64(R::RDX, k1); a.mov_ri64(R::RCX, (uint64_t)(uintptr_t)ic1);
                  a.call_fn(jit_getprop);
                  jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc1, inl_pidx, false});
                  emit_check_err_pool(cur_err);
                  a.mov_mr(R::RBX, da, R::RAX);
                  a.mov_ri64(R::RDI, (uint64_t)(uintptr_t)p);
                  a.mov_ri64(R::RSI, (uint64_t)(uintptr_t)t1);
                  a.xor_rr(R::RDX, R::RDX);
                  a.call_fn(jit_ver_deopt);
                });
                hints[A] = v1; const_tab[A] = 0; deferred[A].chp = nullptr; rtype[A] = RT_UNK;
                folded_gtu = true;
              }
            }
          }
          if (!folded_gtu && rf.host_g && is_str(K[C]) &&
              !stdlib_globals.count(as_str(K[C])) && as_str(K[C])->len <= LUAI_MAXSHORTLEN) {
            IC* ic1 = &ctx.site_ics[i];
            cache_host_g_ic(as_str(K[C]), ic1);
            a.mov_rr(R::R8, R::RAX);
            std::vector<size_t> slow_hg;
            std::vector<size_t> done_hg;
            a.mov_ri64(R::RCX, make_ptr(TAG_TAB, G));
            a.cmp_rr(R::RAX, R::RCX); slow_hg.push_back(a.jcc_ph(CC::CC_NE));
            a.mov_ri64(R::RDX, (uint64_t)(uintptr_t)G);
            a.cmp_mi0(R::RDX, (int32_t)offsetof(Tab, mt)); slow_hg.push_back(a.jcc_ph(CC::CC_NE));
            a.mov_ri64(R::RDX, (uint64_t)(uintptr_t)rf.host_g);
            a.cmp_mi0(R::RDX, (int32_t)offsetof(Table, metatable)); slow_hg.push_back(a.jcc_ph(CC::CC_NE));
            a.mov_ri64(R::RSI, (uint64_t)(uintptr_t)ic1);
            a.mov_rm(R::RCX, R::RSI, (int32_t)offsetof(IC, hg_node));
            a.test_rr(R::RCX, R::RCX); slow_hg.push_back(a.jcc_ph(CC::CC_E));
            a.mov_rm(R::R9, R::RDX, (int32_t)offsetof(Table, node));
            a.cmp_rm(R::R9, R::RSI, (int32_t)offsetof(IC, hg_base)); slow_hg.push_back(a.jcc_ph(CC::CC_NE));
            a.movzx8_rm(R::R9, R::RDX, (int32_t)offsetof(Table, lsizenode));
            a.movzx8_rm(R::R10, R::RSI, (int32_t)offsetof(IC, hg_lsz));
            a.cmp32_rr(R::R9, R::R10); slow_hg.push_back(a.jcc_ph(CC::CC_NE));
            a.cmp8_mi(R::RCX, (int32_t)offsetof(Node, u.key_tt), (uint8_t)ctb(LUA_VSHRSTR)); slow_hg.push_back(a.jcc_ph(CC::CC_NE));
            a.mov_rm(R::R9, R::RCX, (int32_t)offsetof(Node, u.key_val));
            a.cmp_rm(R::R9, R::RSI, (int32_t)offsetof(IC, hg_key)); slow_hg.push_back(a.jcc_ph(CC::CC_NE));
            a.movzx8_rm(R::R9, R::RCX, (int32_t)offsetof(Node, i_val.tt_));
            a.mov_rm(R::R10, R::RCX, (int32_t)offsetof(Node, i_val.value_));
            a.cmp32_ri(R::R9, LUA_VNUMFLT); size_t not_flt = a.jcc_ph(CC::CC_NE);
            a.movq_xr(0, R::R10); a.ucomisd(0, 0); size_t is_nan = a.jcc_ph(CC::CC_P);
            a.mov_mr(R::RBX, reg_disp(A), R::R10); done_hg.push_back(a.jmp_ph());
            a.patch_here(is_nan);
            a.mov_ri64(R::R10, 0x7FF8000000000000ULL); a.mov_mr(R::RBX, reg_disp(A), R::R10); done_hg.push_back(a.jmp_ph());
            a.patch_here(not_flt);
            a.cmp32_ri(R::R9, LUA_VNUMINT); size_t not_int = a.jcc_ph(CC::CC_NE);
            a.mov_rr(R::R11, R::R10); a.shl_ri(R::R11, 16); a.sar_ri(R::R11, 16);
            a.cmp_rr(R::R11, R::R10); slow_hg.push_back(a.jcc_ph(CC::CC_NE));
            a.and_rr(R::R10, R::R15); a.mov_ri64(R::R11, TAG_INT); a.or_rr(R::R10, R::R11);
            a.mov_mr(R::RBX, reg_disp(A), R::R10); done_hg.push_back(a.jmp_ph());
            a.patch_here(not_int);
            a.cmp32_ri(R::R9, LUA_VTRUE); size_t not_true = a.jcc_ph(CC::CC_NE);
            a.mov_ri64(R::R10, V_TRUE); a.mov_mr(R::RBX, reg_disp(A), R::R10); done_hg.push_back(a.jmp_ph());
            a.patch_here(not_true);
            a.cmp32_ri(R::R9, LUA_VFALSE); size_t not_false = a.jcc_ph(CC::CC_NE);
            a.mov_ri64(R::R10, V_FALSE); a.mov_mr(R::RBX, reg_disp(A), R::R10); done_hg.push_back(a.jmp_ph());
            a.patch_here(not_false);
            a.cmp32_ri(R::R9, ctb(LUA_VCCL)); slow_hg.push_back(a.jcc_ph(CC::CC_NE));
            a.mov_ri64(R::R11, (uint64_t)(uintptr_t)&vm_trampoline);
            a.cmp_rm(R::R11, R::R10, (int32_t)offsetof(CClosure, f)); slow_hg.push_back(a.jcc_ph(CC::CC_NE));
            a.cmp8_mi(R::R10, (int32_t)offsetof(CClosure, nupvalues), 1); slow_hg.push_back(a.jcc_ph(CC::CC_B));
            a.cmp8_mi(R::R10, (int32_t)(offsetof(CClosure, upvalue) + offsetof(TValue, tt_)), (uint8_t)ctb(LUA_VUSERDATA));
            slow_hg.push_back(a.jcc_ph(CC::CC_NE));
            a.mov_rm(R::R10, R::R10, (int32_t)(offsetof(CClosure, upvalue) + offsetof(TValue, value_)));
            constexpr int32_t kPinOff = (int32_t)udatamemoffset(0);
            a.cmp_rm(R::R12, R::R10, kPinOff + (int32_t)offsetof(ClosPin, vm)); slow_hg.push_back(a.jcc_ph(CC::CC_NE));
            a.mov_rm(R::R10, R::R10, kPinOff + (int32_t)offsetof(ClosPin, cl));
            a.test_rr(R::R10, R::R10); slow_hg.push_back(a.jcc_ph(CC::CC_E));
            a.mov_ri64(R::R11, TAG_CLOS); a.or_rr(R::R10, R::R11);
            a.mov_mr(R::RBX, reg_disp(A), R::R10);
            for (size_t d : done_hg) a.patch_here(d);
            size_t resume = a.pos;
            int32_t da = reg_disp(A); Val k1 = K[C]; uint32_t spc1 = i;
            add_cold(std::move(slow_hg), resume, [&, da, k1, ic1, spc1, cp, inl_pidx, cur_err]() {
              a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::R8);
              a.mov_ri64(R::RDX, k1); a.mov_ri64(R::RCX, (uint64_t)(uintptr_t)ic1);
              a.call_fn(jit_getprop);
              jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc1, inl_pidx, false});
              emit_check_err_pool(cur_err);
              a.mov_mr(R::RBX, da, R::RAX);
            });
            hints[A] = 0; const_tab[A] = 0; deferred[A].chp = nullptr; rtype[A] = RT_UNK;
            if (tier2) {
              Val cur_v;
              if (read_host_g_ic(ic1, cur_v) && (is_clos(cur_v) || is_cfn(cur_v) || is_tab(cur_v))) {
                hints[A] = cur_v;
              }
            }
            folded_gtu = true;
          }
          if (!folded_gtu) {
            emit_getfield_ic(A, K[C], &ctx.site_ics[i], false, i);
            hints[A] = 0; const_tab[A] = 0; deferred[A].chp = nullptr; rtype[A] = RT_UNK;
            if (tier2 && ctx.hint_cl && B < ctx.hint_cl->nup && is_str(K[C])) {
              Val uv = *ctx.hint_cl->upvs[B]->loc;
              if (is_tab(uv)) {
                Val hv = tab_get_str(as_tab(uv), K[C]);
                if (is_tab(hv) || is_cfn(hv) || is_clos(hv)) {
                  hints[A] = hv;
                  if (is_tab(hv) && as_tab(hv)->gen >= 1) const_tab[A] = hv;
                }
              }
            }
          }
          break;
        }
        case 12: { // GETTABLE (inline array + hash int48/str + cold Vec3/Quat fast paths + single shared cold jit_getprop!)
          a.mov_rm(R::RAX, R::RBX, reg_disp(B));
          a.mov_rm(R::R8, R::RBX, reg_disp(C));
          PatchPool* slow_gt = &patch_pools.emplace_back();
          size_t not_tab_gt = 0;
          if (rtype[B] != RT_TAB_NOMT) {
            a.mov_rr(R::RCX, R::RAX); a.shr_ri(R::RCX, 48); a.cmp32_ri(R::RCX, 0xFFFB);
            not_tab_gt = a.jcc_ph(CC::CC_NE);
          }
          size_t s2 = 0;
          if (rtype[C] != RT_INT48) {
            a.mov_rr(R::RCX, R::R8); a.shr_ri(R::RCX, 48); a.cmp32_ri(R::RCX, 0xFFF9);
            s2 = a.jcc_ph(CC::CC_NE);
          }
          a.and_rr(R::RAX, R::R15);
          a.mov_rr(R::RCX, R::R8); a.shl_ri(R::RCX, 16); a.sar_ri(R::RCX, 16); a.sub_ri(R::RCX, 1);
          a.mov32_rm(R::RDX, R::RAX, (int32_t)offsetof(Tab, acap));
          a.cmp_rr(R::RCX, R::RDX);
          size_t s3 = a.jcc_ph(CC::CC_AE);
          a.mov_rm(R::RDX, R::RAX, (int32_t)offsetof(Tab, arr));
          a.mov_rm_sib(R::RDX, R::RDX, R::RCX, 3, 0);
          if (rtype[B] != RT_TAB_NOMT) {
            a.cmp_rr(R::RDX, R::R14);
            size_t ok = a.jcc_ph(CC::CC_NE);
            a.cmp_mi0(R::RAX, (int32_t)offsetof(Tab, mt));
            slow_gt->phs.push_back(a.jcc_ph(CC::CC_NE));
            a.patch_here(ok);
          }
          a.mov_mr(R::RBX, reg_disp(A), R::RDX);
          size_t resume = a.pos;
          int32_t da = reg_disp(A), db = reg_disp(B), dc = reg_disp(C);
          add_cold({s3}, resume, [&, da, slow_gt, resume]() {
            a.mov_rr(R::RCX, R::R8); a.shl_ri(R::RCX, 16); a.sar_ri(R::RCX, 16);
            a.mov_rr(R::RDX, R::RCX); a.shr_ri(R::RDX, 33); a.xor_rr(R::RCX, R::RDX);
            a.mov_ri64(R::RDX, 0xff51afd7ed558ccdULL); a.imul_rr(R::RCX, R::RDX);
            a.mov_rr(R::RDX, R::RCX); a.shr_ri(R::RDX, 33); a.xor_rr(R::RCX, R::RDX);
            a.mov32_rm(R::RDI, R::RAX, (int32_t)offsetof(Tab, hcap)); a.sub_ri(R::RDI, 1);
            a.and_rr(R::RCX, R::RDI);
            a.mov_rm(R::RDX, R::RAX, (int32_t)offsetof(Tab, entries));
            a.mov_ri32(R::R10, 3);
            size_t lp = a.pos;
            a.mov_rr(R::R11, R::RCX); a.shl_ri(R::R11, 4);
            a.cmp_mr_sib(R::RDX, R::R11, 0, 0, R::R8);
            size_t hit = a.jcc_ph(CC::CC_E);
            a.cmp_mr_sib(R::RDX, R::R11, 0, 0, R::R14);
            size_t empty = a.jcc_ph(CC::CC_E);
            a.add_ri(R::RCX, 1); a.and_rr(R::RCX, R::RDI);
            a.sub_ri(R::R10, 1);
            size_t bk = a.jcc_ph(CC::CC_NE); a.patch(bk, lp);
            slow_gt->phs.push_back(a.jmp_ph());
            a.patch_here(hit);
            a.mov_rm_sib(R::R9, R::RDX, R::R11, 0, 8);
            a.cmp_rr(R::R9, R::R14); size_t nn = a.jcc_ph(CC::CC_NE);
            a.cmp_mi0(R::RAX, (int32_t)offsetof(Tab, mt)); slow_gt->phs.push_back(a.jcc_ph(CC::CC_NE));
            a.patch_here(nn);
            a.mov_mr(R::RBX, da, R::R9); a.jmp_to(resume);
            a.patch_here(empty);
            a.cmp_mi0(R::RAX, (int32_t)offsetof(Tab, mt)); slow_gt->phs.push_back(a.jcc_ph(CC::CC_NE));
            a.mov_mr(R::RBX, da, R::R14);
          });
          if (s2) {
            add_cold({s2}, resume, [&, da, slow_gt, resume]() {
              a.cmp32_ri(R::RCX, 0xFFFA); slow_gt->phs.push_back(a.jcc_ph(CC::CC_NE));
              a.and_rr(R::RAX, R::R15);
              a.mov_rr(R::R9, R::R8); a.and_rr(R::R9, R::R15);
              a.mov32_rm(R::RCX, R::R9, (int32_t)offsetof(Str, hash));
              a.mov32_rm(R::RDI, R::RAX, (int32_t)offsetof(Tab, hcap)); a.sub_ri(R::RDI, 1);
              a.and_rr(R::RCX, R::RDI);
              a.mov_rm(R::RDX, R::RAX, (int32_t)offsetof(Tab, entries));
              a.mov_ri32(R::R10, 3);
              size_t lp = a.pos;
              a.mov_rr(R::R11, R::RCX); a.shl_ri(R::R11, 4);
              a.cmp_mr_sib(R::RDX, R::R11, 0, 0, R::R8);
              size_t hit = a.jcc_ph(CC::CC_E);
              a.cmp_mr_sib(R::RDX, R::R11, 0, 0, R::R14);
              size_t empty = a.jcc_ph(CC::CC_E);
              a.add_ri(R::RCX, 1); a.and_rr(R::RCX, R::RDI);
              a.sub_ri(R::R10, 1);
              size_t bk = a.jcc_ph(CC::CC_NE); a.patch(bk, lp);
              slow_gt->phs.push_back(a.jmp_ph());
              a.patch_here(hit);
              a.mov_rm_sib(R::R9, R::RDX, R::R11, 0, 8);
              a.cmp_rr(R::R9, R::R14); size_t nn = a.jcc_ph(CC::CC_NE);
              a.cmp_mi0(R::RAX, (int32_t)offsetof(Tab, mt)); slow_gt->phs.push_back(a.jcc_ph(CC::CC_NE));
              a.cmp8_mi(R::RAX, (int32_t)offsetof(Tab, is_env), 0); slow_gt->phs.push_back(a.jcc_ph(CC::CC_NE));
              a.patch_here(nn);
              a.mov_mr(R::RBX, da, R::R9); a.jmp_to(resume);
              a.patch_here(empty);
              a.cmp_mi0(R::RAX, (int32_t)offsetof(Tab, mt)); slow_gt->phs.push_back(a.jcc_ph(CC::CC_NE));
              a.cmp8_mi(R::RAX, (int32_t)offsetof(Tab, is_env), 0); slow_gt->phs.push_back(a.jcc_ph(CC::CC_NE));
              a.mov_mr(R::RBX, da, R::R14);
            });
          }
          if (not_tab_gt) {
            add_cold({not_tab_gt}, resume, [&, da, slow_gt, resume]() {
              a.cmp32_ri(R::RCX, 0xFFFF); slow_gt->phs.push_back(a.jcc_ph(CC::CC_NE));
              a.mov_rr(R::RDX, R::R8); a.shr_ri(R::RDX, 48); a.cmp32_ri(R::RDX, 0xFFFA);
              slow_gt->phs.push_back(a.jcc_ph(CC::CC_NE));
              a.and_rr(R::RAX, R::R15);
              a.cmp8_mi(R::RAX, (int32_t)offsetof(GCHdr, extra), 0);
              slow_gt->phs.push_back(a.jcc_ph(CC::CC_NE));
              a.movzx8_rm(R::RCX, R::RAX, (int32_t)offsetof(Box, kind));
              a.cmp32_ri(R::RCX, BOX_VEC3); size_t is_v3 = a.jcc_ph(CC::CC_E);
              a.cmp32_ri(R::RCX, BOX_QUAT); slow_gt->phs.push_back(a.jcc_ph(CC::CC_NE));
              a.mov_ri64(R::RDX, make_ptr(TAG_STR, S_w)); a.cmp_rr(R::R8, R::RDX); size_t qw = a.jcc_ph(CC::CC_E);
              a.mov_ri64(R::RDX, make_ptr(TAG_STR, S_x)); a.cmp_rr(R::R8, R::RDX); size_t qx = a.jcc_ph(CC::CC_E);
              a.mov_ri64(R::RDX, make_ptr(TAG_STR, S_y)); a.cmp_rr(R::R8, R::RDX); size_t qy = a.jcc_ph(CC::CC_E);
              a.mov_ri64(R::RDX, make_ptr(TAG_STR, S_z)); a.cmp_rr(R::R8, R::RDX); slow_gt->phs.push_back(a.jcc_ph(CC::CC_NE));
              a.cvtss2sd_xm(0, R::RAX, (int32_t)offsetof(Box, v) + rf.q_off[3] * 4); size_t gq_d = a.jmp_ph();
              a.patch_here(qw); a.cvtss2sd_xm(0, R::RAX, (int32_t)offsetof(Box, v) + rf.q_off[0] * 4); size_t gq_d2 = a.jmp_ph();
              a.patch_here(qx); a.cvtss2sd_xm(0, R::RAX, (int32_t)offsetof(Box, v) + rf.q_off[1] * 4); size_t gq_d3 = a.jmp_ph();
              a.patch_here(qy); a.cvtss2sd_xm(0, R::RAX, (int32_t)offsetof(Box, v) + rf.q_off[2] * 4); size_t gq_d4 = a.jmp_ph();
              a.patch_here(is_v3);
              a.mov_ri64(R::RDX, make_ptr(TAG_STR, S_x)); a.cmp_rr(R::R8, R::RDX); size_t vx = a.jcc_ph(CC::CC_E);
              a.mov_ri64(R::RDX, make_ptr(TAG_STR, S_y)); a.cmp_rr(R::R8, R::RDX); size_t vy = a.jcc_ph(CC::CC_E);
              a.mov_ri64(R::RDX, make_ptr(TAG_STR, S_z)); a.cmp_rr(R::R8, R::RDX); slow_gt->phs.push_back(a.jcc_ph(CC::CC_NE));
              a.cvtss2sd_xm(0, R::RAX, (int32_t)offsetof(Box, v) + 8); size_t gv_d = a.jmp_ph();
              a.patch_here(vx); a.cvtss2sd_xm(0, R::RAX, (int32_t)offsetof(Box, v) + 0); size_t gv_d2 = a.jmp_ph();
              a.patch_here(vy); a.cvtss2sd_xm(0, R::RAX, (int32_t)offsetof(Box, v) + 4);
              a.patch_here(gq_d); a.patch_here(gq_d2); a.patch_here(gq_d3); a.patch_here(gq_d4);
              a.patch_here(gv_d); a.patch_here(gv_d2);
              a.ucomisd(0, 0); size_t vnan = a.jcc_ph(CC::CC_P);
              a.movsd_mx(R::RBX, da, 0); a.jmp_to(resume);
              a.patch_here(vnan);
              a.mov_ri64(R::RCX, 0x7FF8000000000000ULL); a.mov_mr(R::RBX, da, R::RCX);
            });
          }
          add_cold({}, resume, [&, slow_gt, da, db, dc, i, cp, inl_pidx, cur_err]() {
            slow_gt->target_pos = a.pos;
            a.mov_rr(R::RDI, R::R12); a.mov_rm(R::RSI, R::RBX, db); a.mov_rm(R::RDX, R::RBX, dc); a.mov_ri32(R::RCX, 0);
            a.call_fn(jit_getprop);
            jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)i, inl_pidx, false});
            emit_check_err_pool(cur_err);
            a.mov_mr(R::RBX, da, R::RAX);
          });
          hints[A] = 0; deferred[A].chp = nullptr; rtype[A] = RT_UNK;
          break;
        }
        case 13: { // GETI
          a.mov_rm(R::RAX, R::RBX, reg_disp(B));
          if (C >= 1) {
            std::vector<size_t> slow_gi;
            if (rtype[B] != RT_TAB_NOMT) {
              a.mov_rr(R::RCX, R::RAX); a.shr_ri(R::RCX, 48); a.cmp32_ri(R::RCX, 0xFFFB);
              slow_gi.push_back(a.jcc_ph(CC::CC_NE));
            }
            a.and_rr(R::RAX, R::R15);
            a.mov32_rm(R::RCX, R::RAX, (int32_t)offsetof(Tab, acap));
            a.cmp32_ri(R::RCX, (int32_t)(C - 1));
            slow_gi.push_back(a.jcc_ph(CC::CC_BE));
            a.mov_rm(R::RDX, R::RAX, (int32_t)offsetof(Tab, arr));
            a.mov_rm(R::RDX, R::RDX, (int32_t)(C - 1) * 8);
            if (rtype[B] != RT_TAB_NOMT) {
              a.cmp_rr(R::RDX, R::R14);
              size_t ok = a.jcc_ph(CC::CC_NE);
              a.cmp_mi0(R::RAX, (int32_t)offsetof(Tab, mt));
              slow_gi.push_back(a.jcc_ph(CC::CC_NE));
              a.patch_here(ok);
            }
            a.mov_mr(R::RBX, reg_disp(A), R::RDX);
            size_t resume = a.pos;
            int32_t da = reg_disp(A), db = reg_disp(B);
            uint32_t ci = C;
            add_cold(std::move(slow_gi), resume, [&, da, db, ci, i, cp, inl_pidx, cur_err]() {
              a.mov_rr(R::RDI, R::R12); a.mov_rm(R::RSI, R::RBX, db); a.mov_ri32(R::RDX, ci);
              a.call_fn(jit_geti_slow);
              jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)i, inl_pidx, false});
              emit_check_err_pool(cur_err);
              a.mov_mr(R::RBX, da, R::RAX);
            });
          } else {
            a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX); a.mov_ri32(R::RDX, C);
            call_site(jit_geti_slow, i); emit_check_err();
            a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          }
          hints[A] = 0; deferred[A].chp = nullptr; rtype[A] = RT_UNK;
          break;
        }
        case 14: { // GETFIELD (with Tier-2 Tab::ver version-guarded constant folding for constant tables!)
          Val th = hints[B];
          a.mov_rm(R::RAX, R::RBX, reg_disp(B));
          bool folded_gf = false;
          if (tier2 && is_tab(th) && const_tab[B] == th && !as_tab(th)->mt && !as_tab(th)->is_env &&
              as_tab(th)->gen >= 1 && as_tab(th)->ver <= 1 && is_str(K[C])) {
            Tab* t1 = as_tab(th);
            Val v1 = tab_get_str(t1, K[C]);
            if (is_cfn(v1) || (is_clos(v1) && as_clos(v1)->gen >= 1)) {
              pin_tab_key(t1, K[C]);
              add_jit_dep(p, t1);
              if (VM::is_gc_val(v1)) add_jit_dep(p, (GCHdr*)as_ptr(v1));
              a.mov_ri64(R::RCX, th); a.cmp_rr(R::RAX, R::RCX); size_t m1 = a.jcc_ph(CC::CC_NE);
              a.mov_ri64(R::RDX, (uint64_t)(uintptr_t)t1);
              a.cmp32_mi(R::RDX, (int32_t)offsetof(Tab, ver), 1); size_t m2 = a.jcc_ph(CC::CC_NE);
              a.mov_ri64(R::RCX, v1);
              a.mov_mr(R::RBX, reg_disp(A), R::RCX);
              size_t resume = a.pos;
              int32_t da = reg_disp(A); Val k1 = K[C]; IC* ic1 = &ctx.site_ics[i]; uint32_t spc1 = i;
              add_cold({m1, m2}, resume, [&, da, k1, ic1, spc1, cp, inl_pidx, cur_err, t1, p]() {
                a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX);
                a.mov_ri64(R::RDX, k1); a.mov_ri64(R::RCX, (uint64_t)(uintptr_t)ic1);
                a.call_fn(jit_getprop);
                jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc1, inl_pidx, false});
                emit_check_err_pool(cur_err);
                a.mov_mr(R::RBX, da, R::RAX);
                a.mov_ri64(R::RDI, (uint64_t)(uintptr_t)p);
                a.mov_ri64(R::RSI, (uint64_t)(uintptr_t)t1);
                a.xor_rr(R::RDX, R::RDX);
                a.call_fn(jit_ver_deopt);
              });
              hints[A] = v1; const_tab[A] = 0; deferred[A].chp = nullptr; rtype[A] = RT_UNK;
              folded_gf = true;
            }
          }
          if (!folded_gf) {
            bool fused_hf = false;
            if (!pending_hf.active && is_str(K[C])) {
              uint32_t found_call = 0;
              for (uint32_t k = i + 1; k < ncode && k <= i + 14; k++) {
                if (is_target[k]) break;
                uint32_t ni = code[k];
                uint32_t nop = JOP(ni);
                if (nop == 68 && JGA(ni) == A && JGB(ni) >= 1) { found_call = k; break; }
                if (nop == 46 || nop == 47 || nop == 48) continue;
                bool pure = (nop <= 14) || (nop >= 21 && nop <= 45) || (nop >= 49 && nop <= 53);
                if (!pure) break;
                if (JGA(ni) == A) break;
                if (nop == 4 && A >= JGA(ni) && A <= JGA(ni) + JGB(ni)) break;
                if (nop == 0 || nop == 12 || nop == 13 || nop == 14 || nop == 49 || nop == 50 || nop == 51 || nop == 52) {
                  if (JGB(ni) == A) break;
                }
                if (nop == 12 && JGC(ni) == A) break;
                if (nop >= 34 && nop <= 45 && (JGB(ni) == A || JGC(ni) == A)) break;
                if (nop == 53 && A >= JGA(ni) && A < JGA(ni) + JGB(ni)) break;
              }
              if (found_call == i + 1) {
                uint32_t ci_ = code[i + 1];
                int ca_ = (int)JGB(ci_) - 1;
                int cr_ = (int)JGC(ci_) - 1;
                a.mov_rr(R::RCX, R::RAX); a.shr_ri(R::RCX, 48); a.cmp32_ri(R::RCX, 0xFFFB);
                size_t not_bh1 = a.jcc_ph(CC::CC_NE);
                a.mov_rr(R::RDX, R::RAX); a.and_rr(R::RDX, R::R15);
                a.mov32_rm(R::RSI, R::RDX, (int32_t)offsetof(Tab, host_ref));
                a.test_rr(R::RSI, R::RSI);
                size_t not_bh2 = a.jcc_ph(CC::CC_E);
                emit_sync_top();
                a.mov_ri32s(R::RCX, cr_); a.prep_arg7(R::RCX);
                a.mov_rr(R::RDI, R::R12);
                a.mov_ri64(R::RDX, (uint64_t)(uintptr_t)as_str(K[C]));
                a.lea_rm(R::RCX, R::RBX, reg_disp(A + 1));
                a.mov_ri32(R::R8, ca_);
                a.lea_rm(R::R9, R::RBX, reg_disp(A));
                a.call_fn(jit_call_host_field);
                jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)(i + 1), inl_pidx, false});
                a.done_arg7();
                emit_check_err_pool(cur_err);
                if (cr_ < 0) { a.cdqe(); a.lea_sib8(R::RCX, R::RBX, R::RAX, reg_disp(A)); a.mov_mr(R::RBP, -80, R::RCX); }
                else emit_restore_top();
                fixups.push_back({a.jmp_ph(), i + 2});
                a.patch_here(not_bh1); a.patch_here(not_bh2);
              } else if (found_call > i + 1) {
                a.mov_rr(R::RCX, R::RAX); a.shr_ri(R::RCX, 48); a.cmp32_ri(R::RCX, 0xFFFB);
                size_t not_bh1 = a.jcc_ph(CC::CC_NE);
                a.mov_rr(R::RDX, R::RAX); a.and_rr(R::RDX, R::R15);
                a.mov32_rm(R::RCX, R::RDX, (int32_t)offsetof(Tab, host_ref));
                a.test_rr(R::RCX, R::RCX);
                size_t not_bh2 = a.jcc_ph(CC::CC_E);
                a.mov32_mr(R::RBP, -272, R::RCX);
                size_t skip_gf = a.jmp_ph();
                a.patch_here(not_bh1); a.patch_here(not_bh2);
                a.mov_ri32s(R::RCX, -1); a.mov32_mr(R::RBP, -272, R::RCX);
                emit_getfield_ic(A, K[C], &ctx.site_ics[i], true, i, rtype[B] == RT_TAB_NOMT);
                a.patch_here(skip_gf);
                pending_hf = {true, found_call, A, as_str(K[C])};
                fused_hf = true;
              }
            }
            if (!fused_hf) emit_getfield_ic(A, K[C], &ctx.site_ics[i], true, i, rtype[B] == RT_TAB_NOMT);
            hints[A] = 0; const_tab[A] = 0; deferred[A].chp = nullptr; rtype[A] = RT_UNK;
            if (tier2 && is_tab(th) && is_str(K[C])) {
              Val hv = tab_get_str(as_tab(th), K[C]);
              if (is_tab(hv) || is_cfn(hv) || is_clos(hv)) hints[A] = hv;
            }
          }
          break;
        }
        case 15: { // SETTABUP
          if (!Kbit && rtype[C] == RT_TAB_NOMT) clear_tab_nomt();
          if (ctx.has_upv_bind && ctx.upv_bind[A].kind == 2) {
            a.mov_rm(R::RAX, R::RBX, (int32_t)ctx.upv_bind[A].idx * 8);
          } else {
            emit_load_upv_ptr(R::RAX, A);
            a.mov_rm(R::RAX, R::RAX, (int32_t)offsetof(Upval, loc));
            a.mov_rm(R::RAX, R::RAX, 0);
          }
          if (rf.host_g && is_str(K[B]) &&
              !stdlib_globals.count(as_str(K[B])) && as_str(K[B])->len <= LUAI_MAXSHORTLEN) {
            IC* ic1 = &ctx.site_ics[i];
            cache_host_g_ic(as_str(K[B]), ic1);
            a.mov_rr(R::R8, R::RAX);
            std::vector<size_t> slow_hg;
            std::vector<size_t> done_hg;
            a.mov_ri64(R::RCX, make_ptr(TAG_TAB, G));
            a.cmp_rr(R::RAX, R::RCX); slow_hg.push_back(a.jcc_ph(CC::CC_NE));
            a.mov_ri64(R::RDX, (uint64_t)(uintptr_t)G);
            a.cmp_mi0(R::RDX, (int32_t)offsetof(Tab, mt)); slow_hg.push_back(a.jcc_ph(CC::CC_NE));
            a.mov_ri64(R::RDX, (uint64_t)(uintptr_t)rf.host_g);
            a.cmp_mi0(R::RDX, (int32_t)offsetof(Table, metatable)); slow_hg.push_back(a.jcc_ph(CC::CC_NE));
            a.mov_ri64(R::RSI, (uint64_t)(uintptr_t)ic1);
            a.mov_rm(R::RCX, R::RSI, (int32_t)offsetof(IC, hg_node));
            a.test_rr(R::RCX, R::RCX); slow_hg.push_back(a.jcc_ph(CC::CC_E));
            a.mov_rm(R::R9, R::RDX, (int32_t)offsetof(Table, node));
            a.cmp_rm(R::R9, R::RSI, (int32_t)offsetof(IC, hg_base)); slow_hg.push_back(a.jcc_ph(CC::CC_NE));
            a.movzx8_rm(R::R9, R::RDX, (int32_t)offsetof(Table, lsizenode));
            a.movzx8_rm(R::R10, R::RSI, (int32_t)offsetof(IC, hg_lsz));
            a.cmp32_rr(R::R9, R::R10); slow_hg.push_back(a.jcc_ph(CC::CC_NE));
            a.cmp8_mi(R::RCX, (int32_t)offsetof(Node, u.key_tt), (uint8_t)ctb(LUA_VSHRSTR)); slow_hg.push_back(a.jcc_ph(CC::CC_NE));
            a.mov_rm(R::R9, R::RCX, (int32_t)offsetof(Node, u.key_val));
            a.cmp_rm(R::R9, R::RSI, (int32_t)offsetof(IC, hg_key)); slow_hg.push_back(a.jcc_ph(CC::CC_NE));
            emit_load_rk(R::R10, inst, C);
            a.cmp_rr(R::R10, R::R14); size_t not_flt = a.jcc_ph(CC::CC_AE);
            a.mov_mr(R::RCX, (int32_t)offsetof(Node, i_val.value_), R::R10);
            a.mov8_mi(R::RCX, (int32_t)offsetof(Node, i_val.tt_), LUA_VNUMFLT);
            done_hg.push_back(a.jmp_ph());
            a.patch_here(not_flt);
            a.mov_rr(R::R11, R::R10); a.shr_ri(R::R11, 48); a.cmp32_ri(R::R11, 0xFFF9); size_t not_int = a.jcc_ph(CC::CC_NE);
            a.mov_rr(R::R11, R::R10); a.shl_ri(R::R11, 16); a.sar_ri(R::R11, 16);
            a.mov_mr(R::RCX, (int32_t)offsetof(Node, i_val.value_), R::R11);
            a.mov8_mi(R::RCX, (int32_t)offsetof(Node, i_val.tt_), LUA_VNUMINT);
            done_hg.push_back(a.jmp_ph());
            a.patch_here(not_int);
            a.mov_ri64(R::R11, V_TRUE); a.cmp_rr(R::R10, R::R11); size_t not_true = a.jcc_ph(CC::CC_NE);
            a.mov8_mi(R::RCX, (int32_t)offsetof(Node, i_val.tt_), LUA_VTRUE);
            done_hg.push_back(a.jmp_ph());
            a.patch_here(not_true);
            a.mov_ri64(R::R11, V_FALSE); a.cmp_rr(R::R10, R::R11); slow_hg.push_back(a.jcc_ph(CC::CC_NE));
            a.mov8_mi(R::RCX, (int32_t)offsetof(Node, i_val.tt_), LUA_VFALSE);
            for (size_t d : done_hg) a.patch_here(d);
            size_t resume = a.pos;
            bool val_isk = Kbit != 0; Val val_kv = val_isk ? K[C] : 0; int32_t val_disp = val_isk ? 0 : reg_disp(C);
            Val k1 = K[B]; uint32_t spc1 = i;
            add_cold(std::move(slow_hg), resume, [&, val_isk, val_kv, val_disp, k1, ic1, spc1, cp, inl_pidx, cur_err]() {
              a.mov_ri64(R::R9, (uint64_t)(uintptr_t)ic1);
              a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::R8); a.mov_ri64(R::RDX, k1);
              if (val_isk) a.mov_ri64(R::RCX, val_kv); else a.mov_rm(R::RCX, R::RBX, val_disp);
              a.mov_rr(R::R8, R::R9);
              a.call_fn(jit_setprop);
              jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc1, inl_pidx, false});
              emit_check_err_pool(cur_err);
            });
            break;
          }
          bool vp = Kbit ? !VM::is_gc_val(K[C]) : (rtype[C] == RT_FLT || rtype[C] == RT_INT48 || rtype[C] == RT_PRIM);
          emit_setfield_ic(inst, C, K[B], &ctx.site_ics[i], i, false, vp);
          break;
        }
        case 16: { // SETTABLE (inline array + hash int48/str fast paths + single shared cold jit_setprop!)
          if (!Kbit && rtype[C] == RT_TAB_NOMT) clear_tab_nomt();
          bool vp = Kbit ? !VM::is_gc_val(K[C]) : (rtype[C] == RT_FLT || rtype[C] == RT_INT48 || rtype[C] == RT_PRIM);
          a.mov_rm(R::RAX, R::RBX, reg_disp(A));
          a.mov_rm(R::R8, R::RBX, reg_disp(B));
          PatchPool* slow_st = &patch_pools.emplace_back();
          if (rtype[A] != RT_TAB_NOMT) {
            a.mov_rr(R::RCX, R::RAX); a.shr_ri(R::RCX, 48); a.cmp32_ri(R::RCX, 0xFFFB);
            slow_st->phs.push_back(a.jcc_ph(CC::CC_NE));
          }
          size_t s2 = 0;
          if (rtype[B] != RT_INT48) {
            a.mov_rr(R::RCX, R::R8); a.shr_ri(R::RCX, 48); a.cmp32_ri(R::RCX, 0xFFF9);
            s2 = a.jcc_ph(CC::CC_NE);
          }
          a.and_rr(R::RAX, R::R15);
          a.mov_rr(R::RCX, R::R8); a.shl_ri(R::RCX, 16); a.sar_ri(R::RCX, 16); a.sub_ri(R::RCX, 1);
          a.mov32_rm(R::RDX, R::RAX, (int32_t)offsetof(Tab, acap));
          a.cmp_rr(R::RCX, R::RDX);
          size_t s3 = a.jcc_ph(CC::CC_AE);
          a.mov_rm(R::RDX, R::RAX, (int32_t)offsetof(Tab, arr));
          if (rtype[A] != RT_TAB_NOMT) {
            a.cmp8_mi(R::RAX, (int32_t)offsetof(Tab, is_env), 0);
            slow_st->phs.push_back(a.jcc_ph(CC::CC_NE));
            a.mov_rm_sib(R::R9, R::RDX, R::RCX, 3, 0);
            a.cmp_rr(R::R9, R::R14);
            size_t has_old = a.jcc_ph(CC::CC_NE);
            a.cmp_mi0(R::RAX, (int32_t)offsetof(Tab, mt));
            slow_st->phs.push_back(a.jcc_ph(CC::CC_NE));
            a.patch_here(has_old);
          }
          emit_load_rk(R::R10, inst, C);
          a.mov_mr_sib(R::RDX, R::RCX, 3, 0, R::R10);
          a.cmp_rr(R::R10, R::R14);
          size_t skip_as = a.jcc_ph(CC::CC_E);
          a.add_ri(R::RCX, 1);
          a.cmp32_rm(R::RCX, R::RAX, (int32_t)offsetof(Tab, asize));
          size_t skip_as2 = a.jcc_ph(CC::CC_BE);
          a.mov32_mr(R::RAX, (int32_t)offsetof(Tab, asize), R::RCX);
          a.patch_here(skip_as); a.patch_here(skip_as2);
          size_t do_wb = 0;
          if (!vp) {
            a.cmp8_mi(R::RAX, (int32_t)offsetof(Tab, gen), 1);
            do_wb = a.jcc_ph(CC::CC_E);
          }
          size_t resume = a.pos;
          if (do_wb) {
            add_cold({do_wb}, resume, [&, resume]() {
              a.cmp_rr(R::R10, R::R14);
              a.jcc_to(CC::CC_BE, resume);
              a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX); a.mov_rr(R::RDX, R::R10);
              a.call_fn(jit_wb_val);
            });
          }
          int32_t da = reg_disp(A), db = reg_disp(B), dc = Kbit ? 0 : reg_disp(C);
          Val kv = Kbit ? K[C] : 0;
          bool isk = Kbit;
          add_cold({s3}, resume, [&, dc, kv, isk, vp, slow_st, resume]() {
            a.cmp_mi0(R::RAX, (int32_t)offsetof(Tab, mt)); slow_st->phs.push_back(a.jcc_ph(CC::CC_NE));
            a.cmp8_mi(R::RAX, (int32_t)offsetof(Tab, is_env), 0); slow_st->phs.push_back(a.jcc_ph(CC::CC_NE));
            a.mov_rr(R::RCX, R::R8); a.shl_ri(R::RCX, 16); a.sar_ri(R::RCX, 16);
            a.mov_rr(R::RDX, R::RCX); a.shr_ri(R::RDX, 33); a.xor_rr(R::RCX, R::RDX);
            a.mov_ri64(R::RDX, 0xff51afd7ed558ccdULL); a.imul_rr(R::RCX, R::RDX);
            a.mov_rr(R::RDX, R::RCX); a.shr_ri(R::RDX, 33); a.xor_rr(R::RCX, R::RDX);
            a.mov32_rm(R::RDI, R::RAX, (int32_t)offsetof(Tab, hcap)); a.sub_ri(R::RDI, 1);
            a.and_rr(R::RCX, R::RDI);
            a.mov_rm(R::RDX, R::RAX, (int32_t)offsetof(Tab, entries));
            a.mov_ri32(R::R10, 3);
            size_t lp = a.pos;
            a.mov_rr(R::R11, R::RCX); a.shl_ri(R::R11, 4);
            a.cmp_mr_sib(R::RDX, R::R11, 0, 0, R::R8);
            size_t hit = a.jcc_ph(CC::CC_E);
            a.cmp_mr_sib(R::RDX, R::R11, 0, 0, R::R14);
            size_t empty = a.jcc_ph(CC::CC_E);
            a.add_ri(R::RCX, 1); a.and_rr(R::RCX, R::RDI);
            a.sub_ri(R::R10, 1);
            size_t bk = a.jcc_ph(CC::CC_NE); a.patch(bk, lp);
            slow_st->phs.push_back(a.jmp_ph());
            a.patch_here(hit);
            if (isk) a.mov_ri64(R::R10, kv); else a.mov_rm(R::R10, R::RBX, dc);
            a.mov_mr_sib(R::RDX, R::R11, 0, 8, R::R10);
            size_t wb_j = a.jmp_ph();
            a.patch_here(empty);
            if (isk) a.mov_ri64(R::R10, kv); else a.mov_rm(R::R10, R::RBX, dc);
            a.cmp_rr(R::R10, R::R14); a.jcc_to(CC::CC_E, resume);
            a.mov_rr(R::R9, R::R8); a.shl_ri(R::R9, 16); a.sar_ri(R::R9, 16); a.sub_ri(R::R9, 1);
            a.mov32_rm(R::RSI, R::RAX, (int32_t)offsetof(Tab, acap)); a.shl_ri(R::RSI, 1);
            a.cmp_ri(R::RSI, 16); size_t ge16 = a.jcc_ph(CC::CC_AE); a.mov_ri32(R::RSI, 16); a.patch_here(ge16);
            a.cmp_rr(R::R9, R::RSI); slow_st->phs.push_back(a.jcc_ph(CC::CC_B));
            a.mov32_rm(R::RSI, R::RAX, (int32_t)offsetof(Tab, hcount)); a.add_ri(R::RSI, 1); a.shl_ri(R::RSI, 2);
            a.mov32_rm(R::R9, R::RAX, (int32_t)offsetof(Tab, hcap)); a.mov_rr(R::RDI, R::R9); a.add_rr(R::R9, R::RDI); a.add_rr(R::R9, R::RDI);
            a.cmp32_rr(R::RSI, R::R9); slow_st->phs.push_back(a.jcc_ph(CC::CC_A));
            a.mov_mr_sib(R::RDX, R::R11, 0, 0, R::R8);
            a.mov_mr_sib(R::RDX, R::R11, 0, 8, R::R10);
            a.inc_m32(R::RAX, (int32_t)offsetof(Tab, hcount));
            a.patch_here(wb_j);
            if (!vp) {
              a.cmp8_mi(R::RAX, (int32_t)offsetof(Tab, gen), 1); a.jcc_to(CC::CC_NE, resume);
              a.cmp_rr(R::R10, R::R14); a.jcc_to(CC::CC_BE, resume);
              a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX); a.mov_rr(R::RDX, R::R10);
              a.call_fn(jit_wb_val);
            }
          });
          if (s2) {
            add_cold({s2}, resume, [&, dc, kv, isk, vp, slow_st, resume]() {
              a.cmp32_ri(R::RCX, 0xFFFA); slow_st->phs.push_back(a.jcc_ph(CC::CC_NE));
              a.and_rr(R::RAX, R::R15);
              a.cmp_mi0(R::RAX, (int32_t)offsetof(Tab, mt)); slow_st->phs.push_back(a.jcc_ph(CC::CC_NE));
              a.cmp8_mi(R::RAX, (int32_t)offsetof(Tab, is_env), 0); slow_st->phs.push_back(a.jcc_ph(CC::CC_NE));
              a.mov_rr(R::R9, R::R8); a.and_rr(R::R9, R::R15);
              a.mov32_rm(R::RCX, R::R9, (int32_t)offsetof(Str, hash));
              a.mov32_rm(R::RDI, R::RAX, (int32_t)offsetof(Tab, hcap)); a.sub_ri(R::RDI, 1);
              a.and_rr(R::RCX, R::RDI);
              a.mov_rm(R::RDX, R::RAX, (int32_t)offsetof(Tab, entries));
              a.mov_ri32(R::R10, 3);
              size_t lp = a.pos;
              a.mov_rr(R::R11, R::RCX); a.shl_ri(R::R11, 4);
              a.cmp_mr_sib(R::RDX, R::R11, 0, 0, R::R8);
              size_t hit = a.jcc_ph(CC::CC_E);
              a.cmp_mr_sib(R::RDX, R::R11, 0, 0, R::R14);
              size_t empty = a.jcc_ph(CC::CC_E);
              a.add_ri(R::RCX, 1); a.and_rr(R::RCX, R::RDI);
              a.sub_ri(R::R10, 1);
              size_t bk = a.jcc_ph(CC::CC_NE); a.patch(bk, lp);
              slow_st->phs.push_back(a.jmp_ph());
              a.patch_here(hit);
              if (isk) a.mov_ri64(R::R10, kv); else a.mov_rm(R::R10, R::RBX, dc);
              a.mov_mr_sib(R::RDX, R::R11, 0, 8, R::R10);
              size_t wb_j = a.jmp_ph();
              a.patch_here(empty);
              if (isk) a.mov_ri64(R::R10, kv); else a.mov_rm(R::R10, R::RBX, dc);
              a.cmp_rr(R::R10, R::R14); a.jcc_to(CC::CC_E, resume);
              a.mov32_rm(R::RSI, R::RAX, (int32_t)offsetof(Tab, hcount)); a.add_ri(R::RSI, 1); a.shl_ri(R::RSI, 2);
              a.mov32_rm(R::R9, R::RAX, (int32_t)offsetof(Tab, hcap)); a.mov_rr(R::RDI, R::R9); a.add_rr(R::R9, R::RDI); a.add_rr(R::R9, R::RDI);
              a.cmp32_rr(R::RSI, R::R9); slow_st->phs.push_back(a.jcc_ph(CC::CC_A));
              a.cmp8_mi(R::RAX, (int32_t)offsetof(Tab, gen), 1); slow_st->phs.push_back(a.jcc_ph(CC::CC_E));
              a.mov_mr_sib(R::RDX, R::R11, 0, 0, R::R8);
              a.mov_mr_sib(R::RDX, R::R11, 0, 8, R::R10);
              a.inc_m32(R::RAX, (int32_t)offsetof(Tab, hcount));
              a.patch_here(wb_j);
              a.cmp32_mi(R::RAX, (int32_t)offsetof(Tab, ver), 1); size_t nv = a.jcc_ph(CC::CC_NE);
              a.mov_rr(R::RDX, R::R8); a.and_rr(R::RDX, R::R15);
              a.mov32_rm(R::RCX, R::RDX, (int32_t)offsetof(Str, hash));
              a.mov_rm(R::R11, R::RAX, (int32_t)offsetof(Tab, pinned_mask));
              a.bt_rr(R::R11, R::RCX); size_t np = a.jcc_ph(CC::CC_AE);
              a.mov_mr(R::RBP, -296, R::RAX); a.mov_mr(R::RBP, -304, R::R10);
              a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX); a.mov_rr(R::RDX, R::R8);
              a.call_fn(jit_tab_bump_ver_str);
              a.mov_rm(R::R10, R::RBP, -304); a.mov_rm(R::RAX, R::RBP, -296);
              a.patch_here(np); a.patch_here(nv);
              if (!vp) {
                a.cmp8_mi(R::RAX, (int32_t)offsetof(Tab, gen), 1); a.jcc_to(CC::CC_NE, resume);
                a.cmp_rr(R::R10, R::R14); a.jcc_to(CC::CC_BE, resume);
                a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX); a.mov_rr(R::RDX, R::R10);
                a.call_fn(jit_wb_val);
              }
            });
          }
          add_cold({}, resume, [&, slow_st, da, db, dc, kv, isk, i, cp, inl_pidx, cur_err]() {
            slow_st->target_pos = a.pos;
            a.mov_rr(R::RDI, R::R12); a.mov_rm(R::RSI, R::RBX, da); a.mov_rm(R::RDX, R::RBX, db);
            if (isk) a.mov_ri64(R::RCX, kv); else a.mov_rm(R::RCX, R::RBX, dc);
            a.mov_ri32(R::R8, 0); a.call_fn(jit_setprop);
            jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)i, inl_pidx, false});
            emit_check_err_pool(cur_err);
          });
          break;
        }
        case 17: { // SETI (inline array fast path!)
          if (!Kbit && rtype[C] == RT_TAB_NOMT) clear_tab_nomt();
          if (B >= 1) {
            bool vp = Kbit ? !VM::is_gc_val(K[C]) : (rtype[C] == RT_FLT || rtype[C] == RT_INT48 || rtype[C] == RT_PRIM);
            a.mov_rm(R::RAX, R::RBX, reg_disp(A));
            std::vector<size_t> slow_si;
            if (rtype[A] != RT_TAB_NOMT) {
              a.mov_rr(R::RCX, R::RAX); a.shr_ri(R::RCX, 48); a.cmp32_ri(R::RCX, 0xFFFB);
              slow_si.push_back(a.jcc_ph(CC::CC_NE));
            }
            a.and_rr(R::RAX, R::R15);
            a.mov32_rm(R::RCX, R::RAX, (int32_t)offsetof(Tab, acap));
            a.cmp32_ri(R::RCX, (int32_t)(B - 1));
            slow_si.push_back(a.jcc_ph(CC::CC_BE));
            a.mov_rm(R::RDX, R::RAX, (int32_t)offsetof(Tab, arr));
            if (rtype[A] != RT_TAB_NOMT) {
              a.cmp8_mi(R::RAX, (int32_t)offsetof(Tab, is_env), 0);
              slow_si.push_back(a.jcc_ph(CC::CC_NE));
              a.mov_rm(R::R9, R::RDX, (int32_t)(B - 1) * 8);
              a.cmp_rr(R::R9, R::R14);
              size_t has_old = a.jcc_ph(CC::CC_NE);
              a.cmp_mi0(R::RAX, (int32_t)offsetof(Tab, mt));
              slow_si.push_back(a.jcc_ph(CC::CC_NE));
              a.patch_here(has_old);
            }
            emit_load_rk(R::R10, inst, C);
            a.mov_mr(R::RDX, (int32_t)(B - 1) * 8, R::R10);
            a.cmp_rr(R::R10, R::R14);
            size_t skip_as = a.jcc_ph(CC::CC_E);
            a.cmp32_mi(R::RAX, (int32_t)offsetof(Tab, asize), (int32_t)B);
            size_t skip_as2 = a.jcc_ph(CC::CC_AE);
            a.mov32_mi(R::RAX, (int32_t)offsetof(Tab, asize), B);
            a.patch_here(skip_as); a.patch_here(skip_as2);
            size_t do_wb = 0;
            if (!vp) {
              a.cmp8_mi(R::RAX, (int32_t)offsetof(Tab, gen), 1);
              do_wb = a.jcc_ph(CC::CC_E);
            }
            size_t resume = a.pos;
            if (do_wb) {
              add_cold({do_wb}, resume, [&, resume]() {
                a.cmp_rr(R::R10, R::R14);
                a.jcc_to(CC::CC_BE, resume);
                a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX); a.mov_rr(R::RDX, R::R10);
                a.call_fn(jit_wb_val);
              });
            }
            int32_t da = reg_disp(A), dc = Kbit ? 0 : reg_disp(C);
            Val kv = Kbit ? K[C] : 0;
            bool isk = Kbit; uint32_t bi = B;
            add_cold(std::move(slow_si), resume, [&, da, bi, dc, kv, isk, i, cp, inl_pidx, cur_err]() {
              a.mov_rr(R::RDI, R::R12);
              a.mov_rm(R::RSI, R::RBX, da);
              a.mov_ri32(R::RDX, bi);
              if (isk) a.mov_ri64(R::RCX, kv); else a.mov_rm(R::RCX, R::RBX, dc);
              a.call_fn(jit_seti_slow);
              jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)i, inl_pidx, false});
              emit_check_err_pool(cur_err);
            });
          } else {
            a.mov_rr(R::RDI, R::R12);
            a.mov_rm(R::RSI, R::RBX, reg_disp(A));
            a.mov_ri32(R::RDX, B);
            emit_load_rk(R::RCX, inst, C);
            call_site(jit_seti_slow, i); emit_check_err();
          }
          break;
        }
        case 18: { // SETFIELD
          if (!Kbit && rtype[C] == RT_TAB_NOMT) clear_tab_nomt();
          bool vp = Kbit ? !VM::is_gc_val(K[C]) : (rtype[C] == RT_FLT || rtype[C] == RT_INT48 || rtype[C] == RT_PRIM);
          a.mov_rm(R::RAX, R::RBX, reg_disp(A));
          emit_setfield_ic(inst, C, K[B], &ctx.site_ics[i], i, rtype[A] == RT_TAB_NOMT, vp);
          break;
        }
        case 19: { // NEWTABLE (Lua 5.4.3 iABC + inline fl_tab pop for ALL small tables & literal SETFIELD fusion!)
          uint32_t vb = B;
          uint32_t vc = C;
          uint32_t ex = code[i + 1];
          if (Kbit) vc += (ex >> 7) * 256u;
          uint32_t hcap = vb ? (1u << (vb - 1)) : 0;
          pc_off[++i] = a.pos;

          struct LitF { Val k; bool isk; uint32_t c; uint32_t slot; };
          LitF lf[6]; int nlf = 0; bool used[8] = {};
          if (vc <= 8 && hcap <= 8) {
            uint32_t j = i + 1;
            while (j < ncode && nlf < 6 && !is_target[j] && JOP(code[j]) == 18 && JGA(code[j]) == A) {
              uint32_t sj = code[j];
              Val kv = K[JGB(sj)];
              if (!is_str(kv)) break;
              if (!JGK(sj) && JGC(sj) == A) break;
              bool dup = false;
              for (int m = 0; m < nlf; m++) if (lf[m].k == kv) dup = true;
              if (dup) break;
              uint32_t sl = as_str(kv)->hash & 7;
              if (used[sl]) break;
              used[sl] = true;
              lf[nlf++] = {kv, JGK(sj) != 0, JGC(sj), sl};
              j++;
            }
            // Inline free-list pop from vm->fl_tab for ALL small tables (even nlf == 0)!
            a.mov_rm(R::RAX, R::R12, (int32_t)offsetof(VM, fl_tab));
            a.test_rr(R::RAX, R::RAX);
            size_t empty_fl = a.jcc_ph(CC::CC_E);
            a.mov_rm(R::RCX, R::RAX, 0);
            a.mov_mr(R::R12, (int32_t)offsetof(VM, fl_tab), R::RCX);
            a.mov_rm(R::RCX, R::R12, (int32_t)offsetof(VM, young_head));
            a.mov_mr(R::RAX, (int32_t)offsetof(GCHdr, next), R::RCX);
            a.mov_mr(R::R12, (int32_t)offsetof(VM, young_head), R::RAX);
            a.inc_m32(R::R12, (int32_t)offsetof(VM, young_allocs));
            a.mov32_mi(R::RAX, (int32_t)offsetof(GCHdr, kind), (uint32_t)GC_TAB);
            a.lea_rm(R::RCX, R::RAX, (int32_t)offsetof(Tab, small_arr));
            a.mov_mr(R::RAX, (int32_t)offsetof(Tab, arr), R::RCX);
            a.mov32_mi(R::RAX, (int32_t)offsetof(Tab, acap), 8);
            a.mov32_mi(R::RAX, (int32_t)offsetof(Tab, asize), 0);
            a.lea_rm(R::RCX, R::RAX, (int32_t)offsetof(Tab, small));
            a.mov_mr(R::RAX, (int32_t)offsetof(Tab, entries), R::RCX);
            a.mov32_mi(R::RAX, (int32_t)offsetof(Tab, hcap), 8);
            a.mov32_mi(R::RAX, (int32_t)offsetof(Tab, hcount), 0);
            a.mov64_mi0(R::RAX, (int32_t)offsetof(Tab, mt));
            a.mov8_mi(R::RAX, (int32_t)offsetof(Tab, is_env), 0);
            a.mov8_mi(R::RAX, (int32_t)offsetof(Tab, flags), 0);
            a.mov8_mi(R::RAX, (int32_t)offsetof(Tab, host_ns), 0);
            a.mov32_mi(R::RAX, (int32_t)offsetof(Tab, ver), 0);
            a.mov64_mi0(R::RAX, (int32_t)offsetof(Tab, pinned_mask));
            a.mov32_mi(R::RAX, (int32_t)offsetof(Tab, host_ref), 0);
            a.mov64_mi0(R::RAX, (int32_t)offsetof(Tab, host_ptr));
            a.movq_xr(0, R::R14);
            a.punpcklqdq(0, 0);
            a.movups_mx(R::RAX, (int32_t)offsetof(Tab, small_arr) + 0, 0);
            a.movups_mx(R::RAX, (int32_t)offsetof(Tab, small_arr) + 16, 0);
            a.movups_mx(R::RAX, (int32_t)offsetof(Tab, small_arr) + 32, 0);
            a.movups_mx(R::RAX, (int32_t)offsetof(Tab, small_arr) + 48, 0);
            for (int k = 0; k < 8; k++) a.mov_mr(R::RAX, (int32_t)offsetof(Tab, small) + k * 16, R::R14);
            size_t got_tab = a.pos;
            add_cold({empty_fl}, got_tab, [&]() {
              a.mov_rr(R::RDI, R::R12);
              a.call_fn(jit_alloc_tab8);
            });
            if (nlf > 0) {
              a.mov_ri32(R::R8, 0);
              for (int m = 0; m < nlf; m++) {
                int32_t off = (int32_t)offsetof(Tab, small) + (int32_t)lf[m].slot * 16;
                if (lf[m].isk) {
                  if (K[lf[m].c] == V_NIL) continue;
                  a.mov_ri64(R::RCX, lf[m].k);
                  a.mov_mr(R::RAX, off, R::RCX);
                  a.mov_ri64(R::RCX, K[lf[m].c]);
                  a.mov_mr(R::RAX, off + 8, R::RCX);
                  a.add_ri(R::R8, 1);
                } else {
                  a.mov_rm(R::RCX, R::RBX, reg_disp(lf[m].c));
                  a.cmp_rr(R::RCX, R::R14);
                  size_t is_nil_f = a.jcc_ph(CC::CC_E);
                  a.mov_ri64(R::RDX, lf[m].k);
                  a.mov_mr(R::RAX, off, R::RDX);
                  a.mov_mr(R::RAX, off + 8, R::RCX);
                  a.add_ri(R::R8, 1);
                  a.patch_here(is_nil_f);
                }
              }
              a.mov32_mr(R::RAX, (int32_t)offsetof(Tab, hcount), R::R8);
              for (int m = 0; m < nlf; m++) pc_off[++i] = a.pos;
            }
            a.mov_ri64(R::RCX, TAG_TAB);
            a.or_rr(R::RAX, R::RCX);
            a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          } else {
            a.mov_rr(R::RDI, R::R12);
            a.mov_ri32(R::RSI, vc);
            a.mov_ri32(R::RDX, hcap);
            a.call_fn(jit_newtable);
            a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          }
          hints[A] = 0; deferred[A].chp = nullptr; set_rtype(A, RT_TAB_NOMT);
          break;
        }
        case 20: { // SELF (with Tier-2 OP_SELF + arg-load + OP_CALL/TAILCALL fusion!)
          Val key = K[C];
          Str* ks = is_str(key) ? as_str(key) : nullptr;
          NativeId known_obj_nf = NF_NONE;
          if (ks == S_call) known_obj_nf = NF_OBJ_CALL;
          else if (ks == S_get_field) known_obj_nf = NF_OBJ_FIELD;
          else if (ks == S_get_address) known_obj_nf = NF_OBJ_ADDR;
          else if (ks == S_get_type_definition) known_obj_nf = NF_OBJ_TD;

          a.mov_rm(R::RAX, R::RBX, reg_disp(B));
          a.mov_mr(R::RBX, reg_disp(A + 1), R::RAX);
          hints[A + 1] = hints[B]; deferred[A + 1].chp = nullptr; set_rtype(A + 1, rtype[B]);
          a.mov_rr(R::RCX, R::RAX); a.shr_ri(R::RCX, 48); a.cmp32_ri(R::RCX, 0xFFFE);
          size_t not_obj = a.jcc_ph(CC::CC_NE);
          if (known_obj_nf != NF_NONE) {
            a.mov_ri64(R::RAX, make_cfn(known_obj_nf));
            a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          } else {
            a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX);
            a.mov_ri64(R::RDX, key); a.mov_ri64(R::RCX, (uint64_t)(uintptr_t)&ctx.site_ics[i]);
            call_site(jit_self_slow, i); emit_check_err();
            a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          }
          size_t done = a.jmp_ph();
          a.patch_here(not_obj);
          size_t done_fd = 0;
          if (ks == S_get_data) {
            a.cmp32_ri(R::RCX, 0xFFFF);
            size_t not_box = a.jcc_ph(CC::CC_NE);
            a.mov_rr(R::RDX, R::RAX); a.and_rr(R::RDX, R::R15);
            a.movzx8_rm(R::R8, R::RDX, (int32_t)offsetof(Box, kind));
            a.cmp32_ri(R::R8, BOX_FIELD);
            size_t not_fd = a.jcc_ph(CC::CC_NE);
            a.mov_ri64(R::R8, make_cfn(NF_FD_DATA));
            a.mov_mr(R::RBX, reg_disp(A), R::R8);
            done_fd = a.jmp_ph();
            a.patch_here(not_box); a.patch_here(not_fd);
          }
          emit_getfield_ic(A, key, &ctx.site_ics[i], false, i);
          a.patch_here(done);
          if (done_fd) a.patch_here(done_fd);
          hints[A] = (known_obj_nf != NF_NONE) ? make_cfn(known_obj_nf) : (ks == S_get_data ? make_cfn(NF_FD_DATA) : 0);
          deferred[A].chp = nullptr; rtype[A] = RT_UNK;
          break;
        }
        case 21: { // ADDI
          int32_t sc = JGsC(inst);
          if (rtype[B] == RT_FLT) {
            a.movsd_xm(0, R::RBX, reg_disp(B));
            a.mov_ri64(R::RCX, make_flt((double)sc)); a.movq_xr(1, R::RCX);
            a.addsd(0, 1); a.ucomisd(0, 0); size_t nan_j = a.jcc_ph(CC::CC_P);
            a.movsd_mx(R::RBX, reg_disp(A), 0);
            size_t resume = a.pos; int32_t da = reg_disp(A);
            add_cold({nan_j}, resume, [&, da]() {
              a.mov_ri64(R::RAX, 0x7FF8000000000000ULL);
              a.mov_mr(R::RBX, da, R::RAX);
            });
            hints[A] = 0; deferred[A].chp = nullptr; set_rtype(A, RT_FLT); pc_off[++i] = a.pos;
            break;
          }
          a.mov_rm(R::RAX, R::RBX, reg_disp(B));
          size_t not_int = 0;
          if (rtype[B] != RT_INT48) {
            a.mov_rr(R::RCX, R::RAX); a.shr_ri(R::RCX, 48); a.cmp32_ri(R::RCX, 0xFFF9);
            not_int = a.jcc_ph(CC::CC_NE);
          }
          a.shl_ri(R::RAX, 16); a.sar_ri(R::RAX, 16);
          a.add_ri(R::RAX, sc);
          a.mov_rr(R::RCX, R::RAX); a.sar_ri(R::RCX, 47); a.add_ri(R::RCX, 1); a.cmp_ri(R::RCX, 1);
          size_t ovf = a.jcc_ph(CC::CC_A);
          a.and_rr(R::RAX, R::R15);
          a.mov_ri64(R::RCX, TAG_INT); a.or_rr(R::RAX, R::RCX);
          a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          size_t resume = a.pos;
          uint32_t mm_i = (i + 1 < ncode) ? code[i + 1] : 0;
          uint32_t flip_f = (mm_i && JGK(mm_i)) ? 0x100u : 0u;
          bool is_sub = (mm_i && JGC(mm_i) == 7);
          uint32_t mm_op = (is_sub ? 23u : 21u) | flip_f;
          int32_t mm_imm = is_sub ? JGsB(mm_i) : sc;
          int32_t da = reg_disp(A), db = reg_disp(B);
          uint32_t spc = i;
          if (not_int) {
            add_cold({not_int}, resume, [&, da, db, sc, mm_op, mm_imm, spc, cp, inl_pidx, cur_err, resume]() {
              a.cmp_rr(R::RAX, R::R14); size_t not_flt = a.jcc_ph(CC::CC_AE);
              a.movq_xr(0, R::RAX); a.mov_ri64(R::RCX, make_flt((double)sc)); a.movq_xr(1, R::RCX);
              a.addsd(0, 1); a.ucomisd(0, 0); size_t nan1 = a.jcc_ph(CC::CC_P);
              a.movsd_mx(R::RBX, da, 0);
              a.jmp_to(resume);
              a.patch_here(not_flt); a.patch_here(nan1);
              a.mov_rr(R::RDI, R::R12); a.mov_ri32(R::RSI, mm_op);
              a.mov_rm(R::RDX, R::RBX, db); a.mov_ri64(R::RCX, make_int(mm_imm));
              a.call_fn(jit_arith_slow);
              jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc, inl_pidx, false});
              emit_check_err_pool(cur_err);
              a.mov_mr(R::RBX, da, R::RAX);
            });
          }
          add_cold({ovf}, resume, [&, da, db, mm_op, mm_imm, spc, cp, inl_pidx, cur_err]() {
            a.mov_rr(R::RDI, R::R12); a.mov_ri32(R::RSI, mm_op);
            a.mov_rm(R::RDX, R::RBX, db); a.mov_ri64(R::RCX, make_int(mm_imm));
            a.call_fn(jit_arith_slow);
            jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc, inl_pidx, false});
            emit_check_err_pool(cur_err);
            a.mov_mr(R::RBX, da, R::RAX);
          });
          hints[A] = 0; deferred[A].chp = nullptr; rtype[A] = RT_UNK; pc_off[++i] = a.pos;
          break;
        }
        case 22: case 23: case 24: case 27:
        case 34: case 35: case 36: case 39: {
          bool is_k = (op < 30);
          uint32_t base_op = is_k ? (op + 12) : op;
          Val kv_orig = is_k ? K[C] : 0;
          bool k_is_num = is_k && (is_flt(kv_orig) || is_int48(kv_orig));
          Val kv_flt = is_k ? (is_flt(kv_orig) ? kv_orig : (is_int48(kv_orig) ? make_flt((double)as_int48(kv_orig)) : 0)) : 0;
          bool b_is_flt = (rtype[B] == RT_FLT);
          bool c_is_flt = is_k ? k_is_num : (rtype[C] == RT_FLT);
          std::vector<size_t> nf_entries;
          if (b_is_flt) {
            a.movsd_xm(0, R::RBX, reg_disp(B));
          } else {
            a.mov_rm(R::RAX, R::RBX, reg_disp(B));
            a.cmp_rr(R::RAX, R::R14); nf_entries.push_back(a.jcc_ph(CC::CC_AE));
            a.movq_xr(0, R::RAX);
          }
          if (is_k) {
            if (k_is_num) {
              a.mov_ri64(R::RCX, kv_flt);
              a.movq_xr(1, R::RCX);
            } else {
              a.mov_ri64(R::RCX, kv_orig);
              nf_entries.push_back(a.jmp_ph());
            }
          } else if (c_is_flt) {
            a.movsd_xm(1, R::RBX, reg_disp(C));
          } else {
            a.mov_rm(R::RCX, R::RBX, reg_disp(C));
            a.cmp_rr(R::RCX, R::R14); nf_entries.push_back(a.jcc_ph(CC::CC_AE));
            a.movq_xr(1, R::RCX);
          }
          if (base_op == 34) a.addsd(0, 1);
          else if (base_op == 35) a.subsd(0, 1);
          else if (base_op == 36) a.mulsd(0, 1);
          else a.divsd(0, 1);
          a.ucomisd(0, 0); size_t nan_j = a.jcc_ph(CC::CC_P);
          a.movsd_mx(R::RBX, reg_disp(A), 0);
          size_t resume = a.pos;
          uint32_t flip_f = (is_k && i + 1 < ncode && JGK(code[i + 1])) ? 0x100u : 0u;
          int32_t da = reg_disp(A), db = reg_disp(B), dc = is_k ? 0 : reg_disp(C);
          uint32_t spc = i;
          if (!nf_entries.empty()) {
            add_cold(std::move(nf_entries), resume, [&, base_op, is_k, flip_f, da, db, dc, kv_orig, spc, cp, inl_pidx, cur_err, resume]() {
              // Reload operands cleanly (RAX = B, RCX = C or kv_orig)
              a.mov_rm(R::RAX, R::RBX, db);
              if (is_k) a.mov_ri64(R::RCX, kv_orig); else a.mov_rm(R::RCX, R::RBX, dc);
              std::vector<size_t> slow_j;
              // 1. int48 op int48 (non-DIV) — overflow MUST go to jit_arith_slow (BOX_BIGINT), NOT float!
              if (base_op != 39 && (!is_k || is_int48(kv_orig))) {
                a.mov_rr(R::RDX, R::RAX); a.shr_ri(R::RDX, 48); a.cmp32_ri(R::RDX, 0xFFF9); size_t ni1 = a.jcc_ph(CC::CC_NE);
                size_t ni2 = 0;
                if (!is_k) { a.mov_rr(R::RDX, R::RCX); a.shr_ri(R::RDX, 48); a.cmp32_ri(R::RDX, 0xFFF9); ni2 = a.jcc_ph(CC::CC_NE); }
                a.mov_rr(R::R8, R::RAX); a.shl_ri(R::R8, 16); a.sar_ri(R::R8, 16);
                a.mov_rr(R::R9, R::RCX); a.shl_ri(R::R9, 16); a.sar_ri(R::R9, 16);
                if (base_op == 34) a.add_rr(R::R8, R::R9);
                else if (base_op == 35) a.sub_rr(R::R8, R::R9);
                else a.imul_rr(R::R8, R::R9);
                a.mov_rr(R::RDX, R::R8); a.sar_ri(R::RDX, 47); a.add_ri(R::RDX, 1); a.cmp_ri(R::RDX, 1);
                slow_j.push_back(a.jcc_ph(CC::CC_A));
                a.and_rr(R::R8, R::R15);
                a.mov_ri64(R::RDX, TAG_INT); a.or_rr(R::R8, R::RDX);
                a.mov_mr(R::RBX, da, R::R8);
                a.jmp_to(resume);
                a.patch_here(ni1); if (ni2) a.patch_here(ni2);
              }
              // 2. Mixed flt/int48 (or int48/int48 for DIV!) -> float
              a.cmp_rr(R::RAX, R::R14); size_t a_f = a.jcc_ph(CC::CC_B);
              a.mov_rr(R::RDX, R::RAX); a.shr_ri(R::RDX, 48); a.cmp32_ri(R::RDX, 0xFFF9); slow_j.push_back(a.jcc_ph(CC::CC_NE));
              a.mov_rr(R::RDX, R::RAX); a.shl_ri(R::RDX, 16); a.sar_ri(R::RDX, 16); a.cvtsi2sd_xr(0, R::RDX);
              size_t a_ok = a.jmp_ph();
              a.patch_here(a_f); a.movq_xr(0, R::RAX);
              a.patch_here(a_ok);
              a.cmp_rr(R::RCX, R::R14); size_t c_f = a.jcc_ph(CC::CC_B);
              a.mov_rr(R::RDX, R::RCX); a.shr_ri(R::RDX, 48); a.cmp32_ri(R::RDX, 0xFFF9); slow_j.push_back(a.jcc_ph(CC::CC_NE));
              a.mov_rr(R::RDX, R::RCX); a.shl_ri(R::RDX, 16); a.sar_ri(R::RDX, 16); a.cvtsi2sd_xr(1, R::RDX);
              size_t c_ok = a.jmp_ph();
              a.patch_here(c_f); a.movq_xr(1, R::RCX);
              a.patch_here(c_ok);
              if (base_op == 34) a.addsd(0, 1);
              else if (base_op == 35) a.subsd(0, 1);
              else if (base_op == 36) a.mulsd(0, 1);
              else a.divsd(0, 1);
              a.ucomisd(0, 0); size_t m_nan = a.jcc_ph(CC::CC_P);
              a.movsd_mx(R::RBX, da, 0); a.jmp_to(resume);
              a.patch_here(m_nan);
              a.mov_ri64(R::RAX, 0x7FF8000000000000ULL); a.mov_mr(R::RBX, da, R::RAX); a.jmp_to(resume);

              for (size_t sj : slow_j) a.patch_here(sj);
              a.mov_rr(R::RDI, R::R12); a.mov_ri32(R::RSI, base_op | flip_f);
              a.mov_rm(R::RDX, R::RBX, db);
              if (is_k) a.mov_ri64(R::RCX, kv_orig); else a.mov_rm(R::RCX, R::RBX, dc);
              a.call_fn(jit_arith_slow);
              jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc, inl_pidx, false});
              emit_check_err_pool(cur_err);
              a.mov_mr(R::RBX, da, R::RAX);
            });
          }
          add_cold({nan_j}, resume, [&, da]() {
            a.mov_ri64(R::RAX, 0x7FF8000000000000ULL);
            a.mov_mr(R::RBX, da, R::RAX);
          });
          bool b_num = (rtype[B] == RT_FLT || rtype[B] == RT_INT48);
          bool c_num = is_k ? k_is_num : (rtype[C] == RT_FLT || rtype[C] == RT_INT48);
          bool res_flt = (b_num && c_num && (base_op == 39 || rtype[B] == RT_FLT || (is_k ? is_flt(kv_orig) : rtype[C] == RT_FLT)));
          hints[A] = 0; deferred[A].chp = nullptr; set_rtype(A, res_flt ? RT_FLT : RT_UNK); pc_off[++i] = a.pos;
          break;
        }
        case 26: { // POWK
          bool is_sq = (is_int(K[C]) && as_int(K[C]) == 2) || (is_flt(K[C]) && as_flt(K[C]) == 2.0);
          if (is_sq) {
            size_t nf = 0;
            if (rtype[B] == RT_FLT) {
              a.movsd_xm(0, R::RBX, reg_disp(B));
            } else {
              a.mov_rm(R::RAX, R::RBX, reg_disp(B));
              a.cmp_rr(R::RAX, R::R14); nf = a.jcc_ph(CC::CC_AE);
              a.movq_xr(0, R::RAX);
            }
            a.mulsd(0, 0);
            a.ucomisd(0, 0); size_t nan_j = a.jcc_ph(CC::CC_P);
            a.movsd_mx(R::RBX, reg_disp(A), 0);
            size_t resume = a.pos;
            int32_t da = reg_disp(A), db = reg_disp(B); Val kv = K[C]; uint32_t spc = i;
            std::vector<size_t> pe = {nan_j}; if (nf) pe.push_back(nf);
            add_cold(std::move(pe), resume, [&, da, db, kv, spc, cp, inl_pidx, cur_err]() {
              a.mov_rr(R::RDI, R::R12); a.mov_ri32(R::RSI, 26);
              a.mov_rm(R::RDX, R::RBX, db); a.mov_ri64(R::RCX, kv);
              a.call_fn(jit_arith_slow);
              jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc, inl_pidx, false});
              emit_check_err_pool(cur_err);
              a.mov_mr(R::RBX, da, R::RAX);
            });
          } else {
            a.mov_rr(R::RDI, R::R12); a.mov_ri32(R::RSI, 26);
            a.mov_rm(R::RDX, R::RBX, reg_disp(B)); a.mov_ri64(R::RCX, K[C]);
            call_site(jit_arith_slow, i); emit_check_err();
            a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          }
          hints[A] = 0; deferred[A].chp = nullptr;
          set_rtype(A, (rtype[B] == RT_FLT && (is_flt(K[C]) || is_int48(K[C]))) ? RT_FLT : RT_UNK);
          pc_off[++i] = a.pos;
          break;
        }
        case 25: case 28: case 29: case 30: case 31: {
          uint32_t flip_f = (i + 1 < ncode && JGK(code[i + 1])) ? 0x100u : 0u;
          a.mov_rr(R::RDI, R::R12); a.mov_ri32(R::RSI, op | flip_f);
          a.mov_rm(R::RDX, R::RBX, reg_disp(B)); a.mov_ri64(R::RCX, K[C]);
          call_site(jit_arith_slow, i); emit_check_err();
          a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          hints[A] = 0; deferred[A].chp = nullptr; rtype[A] = RT_UNK; pc_off[++i] = a.pos;
          break;
        }
        case 32: {
          a.mov_rr(R::RDI, R::R12); a.mov_ri32(R::RSI, 32u);
          a.mov_ri64(R::RDX, make_int(JGsC(inst))); a.mov_rm(R::RCX, R::RBX, reg_disp(B));
          call_site(jit_arith_slow, i); emit_check_err();
          a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          hints[A] = 0; deferred[A].chp = nullptr; rtype[A] = RT_UNK; pc_off[++i] = a.pos;
          break;
        }
        case 33: {
          uint32_t flip_f = (i + 1 < ncode && JGK(code[i + 1])) ? 0x100u : 0u;
          bool is_shl_mm = (i + 1 < ncode && JGC(code[i + 1]) == 16);
          a.mov_rr(R::RDI, R::R12);
          a.mov_ri32(R::RSI, (is_shl_mm ? 44u : 33u) | flip_f);
          a.mov_rm(R::RDX, R::RBX, reg_disp(B));
          a.mov_ri64(R::RCX, make_int(is_shl_mm ? -JGsC(inst) : JGsC(inst)));
          call_site(jit_arith_slow, i); emit_check_err();
          a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          hints[A] = 0; deferred[A].chp = nullptr; rtype[A] = RT_UNK; pc_off[++i] = a.pos;
          break;
        }
        case 37: case 38: case 40: case 41: case 42: case 43: case 44: case 45:
          a.mov_rr(R::RDI, R::R12); a.mov_ri32(R::RSI, op);
          a.mov_rm(R::RDX, R::RBX, reg_disp(B)); a.mov_rm(R::RCX, R::RBX, reg_disp(C));
          call_site(jit_arith_slow, i); emit_check_err();
          a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          hints[A] = 0; deferred[A].chp = nullptr; rtype[A] = RT_UNK; pc_off[++i] = a.pos;
          break;
        case 46: case 47: case 48: break;
        case 49: { // UNM
          a.mov_rm(R::RAX, R::RBX, reg_disp(B));
          size_t nf = 0;
          if (rtype[B] != RT_FLT) { a.cmp_rr(R::RAX, R::R14); nf = a.jcc_ph(CC::CC_AE); }
          a.movq_xr(0, R::RAX); a.ucomisd(0, 0); size_t is_nan = a.jcc_ph(CC::CC_P);
          a.btc_ri(R::RAX, 63);
          a.patch_here(is_nan);
          a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          size_t resume = a.pos;
          int32_t da = reg_disp(A); uint32_t spc = i;
          if (nf) {
            add_cold({nf}, resume, [&, da, spc, cp, inl_pidx, cur_err]() {
              a.mov_rr(R::RDI, R::R12); a.mov_ri32(R::RSI, 49); a.mov_rr(R::RDX, R::RAX); a.mov_rr(R::RCX, R::R14);
              a.call_fn(jit_arith_slow);
              jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc, inl_pidx, false});
              emit_check_err_pool(cur_err);
              a.mov_mr(R::RBX, da, R::RAX);
            });
          }
          hints[A] = 0; deferred[A].chp = nullptr; set_rtype(A, (rtype[B] == RT_FLT) ? RT_FLT : RT_UNK);
          break;
        }
        case 50:
          a.mov_rr(R::RDI, R::R12); a.mov_ri32(R::RSI, 50); a.mov_rm(R::RDX, R::RBX, reg_disp(B)); a.mov_rr(R::RCX, R::R14);
          call_site(jit_arith_slow, i); emit_check_err();
          a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          hints[A] = 0; deferred[A].chp = nullptr; rtype[A] = RT_UNK;
          break;
        case 51: { // NOT
          a.mov_rm(R::RAX, R::RBX, reg_disp(B));
          a.sub_rr(R::RAX, R::R14); a.cmp_ri(R::RAX, 1);
          size_t is_f = a.jcc_ph(CC::CC_BE);
          a.mov_ri64(R::RAX, V_FALSE); size_t d1 = a.jmp_ph();
          a.patch_here(is_f); a.mov_ri64(R::RAX, V_TRUE);
          a.patch_here(d1); a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          hints[A] = 0; deferred[A].chp = nullptr; set_rtype(A, RT_PRIM);
          break;
        }
        case 52: { // LEN (inline dense Tab & Str fast paths!)
          a.mov_rm(R::RAX, R::RBX, reg_disp(B));
          a.mov_rr(R::RCX, R::RAX); a.shr_ri(R::RCX, 48);
          a.cmp32_ri(R::RCX, 0xFFFB); size_t not_tab = a.jcc_ph(CC::CC_NE);
          a.and_rr(R::RAX, R::R15);
          a.cmp_mi0(R::RAX, (int32_t)offsetof(Tab, mt)); size_t has_mt = a.jcc_ph(CC::CC_NE);
          a.mov32_rm(R::RCX, R::RAX, (int32_t)offsetof(Tab, asize));
          a.mov32_rm(R::RDX, R::RAX, (int32_t)offsetof(Tab, acap));
          a.test_rr(R::RCX, R::RCX); size_t is_zero = a.jcc_ph(CC::CC_E);
          a.mov_rm(R::R8, R::RAX, (int32_t)offsetof(Tab, arr));
          a.cmp_mr_sib(R::R8, R::RCX, 3, -8, R::R14); size_t hole = a.jcc_ph(CC::CC_E);
          a.cmp32_rr(R::RCX, R::RDX); size_t eq_cap = a.jcc_ph(CC::CC_E);
          a.cmp_mr_sib(R::R8, R::RCX, 3, 0, R::R14); size_t not_end = a.jcc_ph(CC::CC_NE);
          size_t tab_ok = a.jmp_ph();
          a.patch_here(eq_cap);
          a.cmp32_mi(R::RAX, (int32_t)offsetof(Tab, hcount), 0); size_t has_h1 = a.jcc_ph(CC::CC_NE);
          size_t tab_ok2 = a.jmp_ph();
          a.patch_here(is_zero);
          a.test_rr(R::RDX, R::RDX); size_t z_ok = a.jcc_ph(CC::CC_NE);
          a.cmp32_mi(R::RAX, (int32_t)offsetof(Tab, hcount), 0); size_t has_h2 = a.jcc_ph(CC::CC_NE);
          a.patch_here(z_ok); a.patch_here(tab_ok); a.patch_here(tab_ok2);
          a.mov_ri64(R::RDX, TAG_INT); a.or_rr(R::RCX, R::RDX);
          a.mov_mr(R::RBX, reg_disp(A), R::RCX);
          size_t resume = a.pos;
          int32_t da = reg_disp(A), db = reg_disp(B); uint32_t spc = i;
          add_cold({not_tab}, resume, [&, da, db, spc, cp, inl_pidx, cur_err, resume]() {
            a.cmp32_ri(R::RCX, 0xFFFA); size_t not_s = a.jcc_ph(CC::CC_NE);
            a.and_rr(R::RAX, R::R15);
            a.mov32_rm(R::RCX, R::RAX, (int32_t)offsetof(Str, len));
            a.mov_ri64(R::RDX, TAG_INT); a.or_rr(R::RCX, R::RDX);
            a.mov_mr(R::RBX, da, R::RCX); a.jmp_to(resume);
            a.patch_here(not_s);
            a.mov_rr(R::RDI, R::R12); a.mov_rm(R::RSI, R::RBX, db);
            a.call_fn(jit_len);
            jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc, inl_pidx, false});
            emit_check_err_pool(cur_err);
            a.mov_mr(R::RBX, da, R::RAX);
          });
          add_cold({has_mt, hole, not_end, has_h1, has_h2}, resume, [&, da, db, spc, cp, inl_pidx, cur_err]() {
            a.mov_rr(R::RDI, R::R12); a.mov_rm(R::RSI, R::RBX, db);
            a.call_fn(jit_len);
            jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc, inl_pidx, false});
            emit_check_err_pool(cur_err);
            a.mov_mr(R::RBX, da, R::RAX);
          });
          hints[A] = 0; deferred[A].chp = nullptr; rtype[A] = RT_UNK;
          break;
        }
        case 53:
          a.mov_rr(R::RDI, R::R12); a.lea_rm(R::RSI, R::RBX, ro * 8); a.mov_ri32(R::RDX, A); a.mov_ri32(R::RCX, B);
          call_site(jit_concat, i); emit_check_err();
          hints[A] = 0; deferred[A].chp = nullptr; rtype[A] = RT_UNK;
          break;
        case 54: {
          a.mov_rm(R::RAX, R::R12, (int32_t)offsetof(VM, open_upvs));
          a.test_rr(R::RAX, R::RAX);
          size_t no_u = a.jcc_ph(CC::CC_E);
          a.lea_rm(R::RCX, R::RBX, reg_disp(A));
          a.cmp_rm(R::RCX, R::RAX, (int32_t)offsetof(Upval, loc));
          size_t has_u = a.jcc_ph(CC::CC_BE);
          a.patch_here(no_u);
          a.cmp32_mi(R::R12, (int32_t)offsetof(VM, tbc_top), 0);
          size_t has_t = a.jcc_ph(CC::CC_NE);
          size_t resume = a.pos;
          int32_t da = reg_disp(A); uint32_t spc = i;
          add_cold({has_u, has_t}, resume, [&, da, spc, cp, inl_pidx, cur_err]() {
            emit_sync_top();
            a.mov_rr(R::RDI, R::R12); a.lea_rm(R::RSI, R::RBX, da);
            a.call_fn(jit_close_upvs);
            jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc, inl_pidx, false});
            emit_check_err_pool(cur_err);
          });
          break;
        }
        case 55:
          emit_sync_top();
          a.mov_rr(R::RDI, R::R12); a.lea_rm(R::RSI, R::RBX, reg_disp(A));
          call_site(jit_tbc, i); emit_check_err();
          break;
        case 56: {
          uint32_t target = (uint32_t)((int32_t)(i + 1) + JGsJ(inst));
          if (target <= i) emit_jit_safepoint();
          fixups.push_back({a.jmp_ph(), target});
          break;
        }
        case 57: case 60: { // EQ, EQK
          uint32_t jmp = code[i + 1];
          uint32_t target = (uint32_t)((int32_t)(i + 2) + JGsJ(jmp));
          if (op == 60 && deferred[A].chp && K[B] == V_NIL) {
            if (!Kbit) fixups.push_back({a.jmp_ph(), target});
            pc_off[++i] = a.pos;
            break;
          }
          a.mov_rm(R::RAX, R::RBX, reg_disp(A));
          if (op == 60 && (K[B] == V_NIL || is_bool(K[B]) || is_str(K[B]))) {
            a.mov_ri64(R::RCX, K[B]);
            a.cmp_rr(R::RAX, R::RCX);
            fixups.push_back({a.jcc_ph(Kbit ? CC::CC_E : CC::CC_NE), target});
          } else {
            if (op == 60) a.mov_ri64(R::RCX, K[B]); else a.mov_rm(R::RCX, R::RBX, reg_disp(B));
            a.cmp_rr(R::RAX, R::RCX);
            size_t neq = a.jcc_ph(CC::CC_NE);
            a.cmp_rr(R::RAX, R::R14); size_t not_flt = a.jcc_ph(CC::CC_AE);
            a.movq_xr(0, R::RAX); a.ucomisd(0, 0);
            if (!Kbit) {
              fixups.push_back({a.jcc_ph(CC::CC_P), target});
              a.patch_here(not_flt);
            } else {
              size_t is_nan = a.jcc_ph(CC::CC_P);
              a.patch_here(not_flt);
              fixups.push_back({a.jmp_ph(), target});
              a.patch_here(is_nan);
            }
            size_t resume = a.pos;
            uint32_t spc = i; bool kb = Kbit;
            add_cold({neq}, resume, [&, spc, target, kb, cp, inl_pidx, cur_err, pc_off_ptr]() {
              a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX); a.mov_rr(R::RDX, R::RCX);
              a.call_fn(jit_val_eq);
              jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc, inl_pidx, false});
              emit_check_err_pool(cur_err);
              a.cmp32_ri(R::RAX, kb ? 1 : 0);
              a.jcc_to(CC::CC_E, (*pc_off_ptr)[target]);
            });
          }
          pc_off[++i] = a.pos;
          break;
        }
        case 58: case 59: { // LT, LE (with RT_FLT direct movsd!)
          uint32_t jmp = code[i + 1];
          uint32_t target = (uint32_t)((int32_t)(i + 2) + JGsJ(jmp));
          std::vector<size_t> nf_cmp;
          if (rtype[A] == RT_FLT) {
            a.movsd_xm(0, R::RBX, reg_disp(A));
          } else {
            a.mov_rm(R::RAX, R::RBX, reg_disp(A));
            a.cmp_rr(R::RAX, R::R14); nf_cmp.push_back(a.jcc_ph(CC::CC_AE));
            a.movq_xr(0, R::RAX);
          }
          if (rtype[B] == RT_FLT) {
            a.movsd_xm(1, R::RBX, reg_disp(B));
          } else {
            a.mov_rm(R::RCX, R::RBX, reg_disp(B));
            a.cmp_rr(R::RCX, R::R14); nf_cmp.push_back(a.jcc_ph(CC::CC_AE));
            a.movq_xr(1, R::RCX);
          }
          a.ucomisd(1, 0);
          CC cc = (op == 58) ? (Kbit ? CC::CC_A : CC::CC_BE) : (Kbit ? CC::CC_AE : CC::CC_B);
          fixups.push_back({a.jcc_ph(cc), target});
          size_t resume = a.pos;
          int32_t da = reg_disp(A), db = reg_disp(B);
          uint32_t spc = i, opc = op; bool kb = Kbit;
          if (!nf_cmp.empty()) {
            add_cold(std::move(nf_cmp), resume, [&, da, db, spc, opc, target, kb, cp, inl_pidx, cur_err, pc_off_ptr, resume]() {
              a.mov_rm(R::RAX, R::RBX, da);
              a.mov_rm(R::RCX, R::RBX, db);
              a.mov_rr(R::RDX, R::RAX); a.shr_ri(R::RDX, 48); a.cmp32_ri(R::RDX, 0xFFF9); size_t ni1 = a.jcc_ph(CC::CC_NE);
              a.mov_rr(R::RDX, R::RCX); a.shr_ri(R::RDX, 48); a.cmp32_ri(R::RDX, 0xFFF9); size_t ni2 = a.jcc_ph(CC::CC_NE);
              a.shl_ri(R::RAX, 16); a.sar_ri(R::RAX, 16);
              a.shl_ri(R::RCX, 16); a.sar_ri(R::RCX, 16);
              a.cmp_rr(R::RAX, R::RCX);
              CC icc = (opc == 58) ? (kb ? CC::CC_L : CC::CC_GE) : (kb ? CC::CC_LE : CC::CC_G);
              a.jcc_to(icc, (*pc_off_ptr)[target]);
              a.jmp_to(resume);
              a.patch_here(ni1); a.patch_here(ni2);
              a.mov_rr(R::RDI, R::R12); a.mov_rm(R::RSI, R::RBX, da); a.mov_rm(R::RDX, R::RBX, db);
              a.call_fn(opc == 58 ? jit_val_lt : jit_val_le);
              jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc, inl_pidx, false});
              emit_check_err_pool(cur_err);
              a.cmp32_ri(R::RAX, kb ? 1 : 0);
              a.jcc_to(CC::CC_E, (*pc_off_ptr)[target]);
            });
          }
          pc_off[++i] = a.pos;
          break;
        }
        case 61: case 62: case 63: case 64: case 65: {
          uint32_t jmp = code[i + 1];
          uint32_t target = (uint32_t)((int32_t)(i + 2) + JGsJ(jmp));
          int32_t sb = JGsB(inst);
          a.mov_rm(R::RAX, R::RBX, reg_disp(A));
          a.mov_rr(R::RCX, R::RAX); a.shr_ri(R::RCX, 48); a.cmp32_ri(R::RCX, 0xFFF9);
          size_t ni = a.jcc_ph(CC::CC_NE);
          a.shl_ri(R::RAX, 16); a.sar_ri(R::RAX, 16);
          a.cmp_ri(R::RAX, sb);
          CC icc = (op == 61) ? (Kbit ? CC::CC_E : CC::CC_NE)
                 : (op == 62) ? (Kbit ? CC::CC_L : CC::CC_GE)
                 : (op == 63) ? (Kbit ? CC::CC_LE : CC::CC_G)
                 : (op == 64) ? (Kbit ? CC::CC_G : CC::CC_LE)
                 :              (Kbit ? CC::CC_GE : CC::CC_L);
          fixups.push_back({a.jcc_ph(icc), target});
          size_t resume = a.pos;
          uint32_t spc = i, opf = op | (C ? 0x100u : 0u); bool kb = Kbit;
          add_cold({ni}, resume, [&, spc, opf, sb, target, kb, cp, inl_pidx, cur_err, pc_off_ptr]() {
            a.mov_rr(R::RDI, R::R12); a.mov_ri32(R::RSI, opf); a.mov_rr(R::RDX, R::RAX); a.mov_ri32s(R::RCX, sb);
            a.call_fn(jit_cmpi);
            jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc, inl_pidx, false});
            emit_check_err_pool(cur_err);
            a.cmp32_ri(R::RAX, kb ? 1 : 0);
            a.jcc_to(CC::CC_E, (*pc_off_ptr)[target]);
          });
          pc_off[++i] = a.pos;
          break;
        }
        case 66: { // TEST
          uint32_t jmp = code[i + 1];
          uint32_t target = (uint32_t)((int32_t)(i + 2) + JGsJ(jmp));
          if (deferred[A].chp) {
            if (Kbit) fixups.push_back({a.jmp_ph(), target});
            pc_off[++i] = a.pos;
            break;
          }
          a.mov_rm(R::RAX, R::RBX, reg_disp(A));
          a.sub_rr(R::RAX, R::R14); a.cmp_ri(R::RAX, 1);
          fixups.push_back({a.jcc_ph(Kbit ? CC::CC_A : CC::CC_BE), target});
          pc_off[++i] = a.pos;
          break;
        }
        case 67: { // TESTSET
          uint32_t jmp = code[i + 1];
          uint32_t target = (uint32_t)((int32_t)(i + 2) + JGsJ(jmp));
          a.mov_rm(R::RAX, R::RBX, reg_disp(B));
          a.mov_rr(R::RCX, R::RAX); a.sub_rr(R::RCX, R::R14); a.cmp_ri(R::RCX, 1);
          size_t skip = a.jcc_ph(Kbit ? CC::CC_BE : CC::CC_A);
          a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          fixups.push_back({a.jmp_ph(), target});
          a.patch_here(skip);
          hints[A] = 0; deferred[A].chp = nullptr; rtype[A] = RT_UNK; pc_off[++i] = a.pos;
          break;
        }
        case 68: { // CALL (Tier-2 monomorphic inlining + deferred closure fusion + cold slow paths!)
          int32_t cr = (int32_t)C - 1;
          int ca_known = (B > 0) ? (int)(B - 1) : ((kv_top_reg >= (int)(A + 1)) ? (kv_top_reg - (int)(A + 1)) : -1);
          kv_top_reg = -1;
          IC* site_ic = &ctx.site_ics[i];
          if (pending_hf.active && i == pending_hf.call_pc && A == pending_hf.a) {
            Str* hf_key = pending_hf.key;
            pending_hf.active = false;
            a.mov32_rm(R::RSI, R::RBP, -272);
            a.cmp32_ri(R::RSI, 0);
            size_t not_hf = a.jcc_ph(CC::CC_L);
            emit_sync_top();
            a.mov_ri32s(R::RCX, cr); a.prep_arg7(R::RCX);
            a.mov_rr(R::RDI, R::R12);
            a.mov_ri64(R::RDX, (uint64_t)(uintptr_t)hf_key);
            a.lea_rm(R::RCX, R::RBX, reg_disp(A + 1));
            a.mov_ri32(R::R8, ca_known >= 0 ? ca_known : 0);
            a.lea_rm(R::R9, R::RBX, reg_disp(A));
            a.call_fn(jit_call_host_field);
            jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)i, inl_pidx, false});
            a.done_arg7();
            emit_check_err_pool(cur_err);
            if (cr < 0) { a.cdqe(); a.lea_sib8(R::RCX, R::RBX, R::RAX, reg_disp(A)); a.mov_mr(R::RBP, -80, R::RCX); }
            else emit_restore_top();
            fixups.push_back({a.jmp_ph(), i + 1});
            a.patch_here(not_hf);
          }

          // Direct call to a compile-time deferred closure (0 allocs, 0 guard!)
          if (deferred[A].chp && ca_known >= 0 && can_inline_proto(deferred[A].chp, *ctx.inline_stack, ctx.depth, inline_budget, false, true)) {
            DeferredClos dc = deferred[A];
            deferred[A].chp = nullptr;
            for (int k = 0; k < ca_known; k++) if (A + 1 + k < 256 && deferred[A + 1 + k].chp) {
              emit_materialize_def(deferred[A + 1 + k], reg_disp(A + 1 + k));
              deferred[A + 1 + k].chp = nullptr;
            }
            PatchPool* inl_rets = &patch_pools.emplace_back();
            emit_inlined_proto_fused(dc.chp, dc.ubinds, A + 1, ca_known, ro + (int)A, cr, cur_err, inl_rets, i, false);
            inl_rets->target_pos = a.pos;
            memset(rtype, 0, sizeof(rtype));
            for (int k = 0; k < (cr < 0 ? 4 : cr); k++) if (A + k < 256) { hints[A + k] = 0; deferred[A + k].chp = nullptr; }
            break;
          }

          // Pick speculative target in Tier-2: prefer recorded fb_fn (if mono), else hint_val[A]
          Val spec_fn = 0;
          if (tier2) {
            if (site_ic->fb_fn > 1) spec_fn = site_ic->fb_fn;
            else if (hints[A] > 1 && (is_cfn(hints[A]) || is_clos(hints[A]))) spec_fn = hints[A];
          }

          // Super-fusion: type(x) == "number" / "string" / "table" / "boolean" / "nil"!
          if (tier2 && spec_fn == make_cfn(NF_TYPE) && ca_known == 1 && cr == 1 && !deferred[A + 1].chp &&
              i + 2 < ncode && !is_target[i + 1] && JOP(code[i + 1]) == 60 && JGA(code[i + 1]) == A && JOP(code[i + 2]) == 56) {
            uint32_t eqi = code[i + 1];
            uint32_t eq_target = (uint32_t)((int32_t)(i + 3) + JGsJ(code[i + 2]));
            Val kstr = K[JGB(eqi)];
            if (is_str(kstr) && is_reg_dead_after(code, ncode, i + 3, A) && is_reg_dead_after(code, ncode, eq_target, A)) {
              Str* ks = as_str(kstr);
              if (ks == S_number || ks == S_string || ks == S_table || ks == S_boolean || ks == S_nil) {
                bool eqk_k = JGK(eqi) != 0;
                uint32_t target = eq_target;
                a.mov_rm(R::RAX, R::RBX, reg_disp(A));
                a.mov_ri64(R::RCX, make_cfn(NF_TYPE));
                a.cmp_rr(R::RAX, R::RCX);
                size_t not_type = a.jcc_ph(CC::CC_NE);
                a.mov_rm(R::RCX, R::RBX, reg_disp(A + 1));
                std::vector<size_t> slow_entries = {not_type};
                if (ks == S_number) {
                  a.cmp_rr(R::RCX, R::R14);
                  size_t is_f = a.jcc_ph(CC::CC_B);
                  a.mov_rr(R::RDX, R::RCX); a.shr_ri(R::RDX, 48);
                  a.cmp32_ri(R::RDX, 0xFFF9);
                  size_t is_i = a.jcc_ph(CC::CC_E);
                  a.cmp32_ri(R::RDX, 0xFFFF);
                  slow_entries.push_back(a.jcc_ph(CC::CC_E));
                  if (!eqk_k) fixups.push_back({a.jmp_ph(), target});
                  size_t fall_n = eqk_k ? a.jmp_ph() : 0;
                  a.patch_here(is_f); a.patch_here(is_i);
                  if (eqk_k) fixups.push_back({a.jmp_ph(), target});
                  if (eqk_k) a.patch_here(fall_n);
                } else {
                  uint32_t want_tag = (ks == S_string ? 0xFFFA : (ks == S_table ? 0xFFFB : 0xFFF8));
                  a.mov_rr(R::RDX, R::RCX); a.shr_ri(R::RDX, 48);
                  a.cmp32_ri(R::RDX, 0xFFFF); slow_entries.push_back(a.jcc_ph(CC::CC_E));
                  if (ks == S_nil) {
                    a.cmp_rr(R::RCX, R::R14);
                    fixups.push_back({a.jcc_ph(eqk_k ? CC::CC_E : CC::CC_NE), target});
                  } else if (ks == S_boolean) {
                    a.mov_ri64(R::R8, V_FALSE); a.sub_rr(R::RCX, R::R8); a.cmp_ri(R::RCX, 1);
                    fixups.push_back({a.jcc_ph(eqk_k ? CC::CC_BE : CC::CC_A), target});
                  } else {
                    a.cmp32_ri(R::RDX, want_tag);
                    fixups.push_back({a.jcc_ph(eqk_k ? CC::CC_E : CC::CC_NE), target});
                  }
                }
                size_t resume = a.pos;
                int32_t da = reg_disp(A), da1 = reg_disp(A + 1);
                uint32_t spc = i;
                add_cold(std::move(slow_entries), resume, [&, da, da1, site_ic, kstr, eqk_k, target, spc, cp, inl_pidx, cur_err, pc_off_ptr]() {
                  emit_sync_top();
                  a.mov_ri64(R::RAX, (uint64_t)(uintptr_t)site_ic); a.prep_arg7(R::RAX);
                  a.mov_rr(R::RDI, R::R12); a.mov_rm(R::RSI, R::RBX, da);
                  a.lea_rm(R::RDX, R::RBX, da1); a.mov_ri32(R::RCX, 1);
                  a.lea_rm(R::R8, R::RBX, da); a.mov_ri32(R::R9, 1);
                  a.call_fn(jit_call_slow);
                  jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc, inl_pidx, false});
                  a.done_arg7(); emit_check_err_pool(cur_err); emit_restore_top();
                  a.mov_rm(R::RAX, R::RBX, da);
                  a.mov_ri64(R::RCX, kstr); a.cmp_rr(R::RAX, R::RCX);
                  a.jcc_to(eqk_k ? CC::CC_E : CC::CC_NE, (*pc_off_ptr)[target]);
                });
                pc_off[++i] = a.pos; pc_off[++i] = a.pos;
                hints[A] = 0; deferred[A].chp = nullptr; rtype[A] = RT_UNK;
                break;
              }
            }
          }

          a.mov_rm(R::RAX, R::RBX, reg_disp(A)); // fn
          if (!tier2) {
            a.mov_ri64(R::RSI, (uint64_t)(uintptr_t)site_ic);
            a.cmp_mi0(R::RSI, (int32_t)offsetof(IC, fb_fn));
            size_t do_fb = a.jcc_ph(CC::CC_E);
            size_t fb_res = a.pos;
            bool has_a1 = (B == 0 || B >= 2);
            int32_t da = reg_disp(A), da1 = reg_disp(A + 1);
            add_cold({do_fb}, fb_res, [&, has_a1, da, da1]() {
              a.mov_rr(R::RDI, R::R12);
              a.mov_rr(R::RDX, R::RAX);
              if (has_a1) a.mov_rm(R::RCX, R::RBX, da1); else a.mov_ri32(R::RCX, 0);
              a.call_fn(jit_record_fb);
              a.mov_rm(R::RAX, R::RBX, da);
            });
          }

          auto emit_ca_r9 = [&]() {
            if (ca_known >= 0) a.mov_ri32(R::R9, ca_known);
            else {
              a.mov_rm(R::R9, R::RBP, -80);
              a.lea_rm(R::RDX, R::RBX, reg_disp(A + 1));
              a.sub_rr(R::R9, R::RDX);
              a.sar_ri(R::R9, 3);
            }
          };

          std::vector<size_t> slow_js, done_js;
          bool handled_spec = false;
          // Track which deferred args must be materialized ONLY on slow fallback!
          struct SavedDef { int32_t disp; DeferredClos dc; };
          std::vector<SavedDef> slow_defs;
          auto collect_all_defs = [&]() {
            if (deferred[A].chp) slow_defs.push_back({reg_disp(A), deferred[A]});
            int lim = (ca_known >= 0) ? ca_known : 8;
            for (int k = 0; k < lim && A + 1 + k < 256; k++) {
              if (deferred[A + 1 + k].chp) slow_defs.push_back({reg_disp(A + 1 + k), deferred[A + 1 + k]});
            }
          };

          bool pure_native_kept_rtype = false;
          uint8_t pure_ret0_type = RT_UNK;
          if (tier2 && spec_fn > 1) {
            if (is_clos(spec_fn) && as_clos(spec_fn)->gen >= 1) {
              Clos* tcl = as_clos(spec_fn);
              add_jit_dep(p, tcl);
              a.mov_ri64(R::RCX, spec_fn);
              a.cmp_rr(R::RAX, R::RCX);
              slow_js.push_back(a.jcc_ph(CC::CC_NE));
              bool has_def_arg = false;
              std::unique_ptr<DeferredClos[]> arg_def;
              bool can_pass_defs = (ca_known >= 0 && ca_known <= 16);
              if (can_pass_defs) {
                for (int k = 0; k < ca_known && A + 1 + k < 256; k++) {
                  if (deferred[A + 1 + k].chp) {
                    if ((uint32_t)k < tcl->p->numparams && param_only_called_or_pcalled(tcl->p, (uint32_t)k)) {
                      if (!arg_def) arg_def.reset(new DeferredClos[16]());
                      arg_def[k] = deferred[A + 1 + k];
                      has_def_arg = true;
                    } else {
                      can_pass_defs = false;
                    }
                  }
                }
              }
              if (ca_known >= 0 && tcl->gen >= 1 && can_inline_proto(tcl->p, *ctx.inline_stack, ctx.depth, inline_budget, true, has_def_arg)) {
                collect_all_defs();
                if (!can_pass_defs) {
                  for (int k = 0; k < ca_known && A + 1 + k < 256; k++) {
                    if (deferred[A + 1 + k].chp) { emit_materialize_def(deferred[A + 1 + k], reg_disp(A + 1 + k)); deferred[A + 1 + k].chp = nullptr; }
                  }
                  slow_defs.clear();
                }
                PatchPool* inl_rets = &patch_pools.emplace_back();
                emit_inlined_clos(tcl, A + 1, ca_known, ro + (int)A, cr, cur_err, inl_rets, i, false, false, (can_pass_defs && has_def_arg) ? arg_def.get() : nullptr);
                inl_rets->target_pos = a.pos;
                handled_spec = true;
              } else {
                for (int k = 0; k < (ca_known >= 0 ? ca_known : 8) && A + 1 + k < 256; k++) {
                  if (deferred[A + 1 + k].chp) { emit_materialize_def(deferred[A + 1 + k], reg_disp(A + 1 + k)); deferred[A + 1 + k].chp = nullptr; }
                }
                a.mov_ri64(R::RSI, (uint64_t)(uintptr_t)tcl);
                a.mov_rm(R::R10, R::RSI, (int32_t)offsetof(Clos, p));
                a.mov_rm(R::R10, R::R10, (int32_t)offsetof(Proto, jit_fn));
                a.test_rr(R::R10, R::R10);
                slow_js.push_back(a.jcc_ph(CC::CC_E));
                a.mov_rr(R::RDI, R::R12);
                emit_ca_r9();
                a.lea_rm(R::RDX, R::RBX, reg_disp(A + 1));
                a.lea_rm(R::RCX, R::RBX, reg_disp(A));
                a.mov_ri32s(R::R8, cr);
                a.call_r(R::R10); rec_site(i);
                emit_check_err();
                if (cr < 0) {
                  a.cdqe(); a.lea_sib8(R::RCX, R::RBX, R::RAX, reg_disp(A)); a.mov_mr(R::RBP, -80, R::RCX);
                  maxstack_phs.push_back(a.lea_rm_disp32_ph(R::RCX, R::RBX)); a.mov_mr(R::R12, (int32_t)offsetof(VM, top), R::RCX);
                } else emit_restore_top();
                handled_spec = true;
              }
            } else if (is_cfn(spec_fn)) {
              NativeId snid = (NativeId)as_cfn(spec_fn);
              if (snid == NF_PCALL && (ca_known < 0 || ca_known >= 1)) {
                a.mov_ri64(R::RCX, spec_fn);
                a.cmp_rr(R::RAX, R::RCX);
                slow_js.push_back(a.jcc_ph(CC::CC_NE));
                int32_t inner_cr = cr < 0 ? -1 : (cr > 0 ? cr - 1 : 0);
                if (ca_known >= 1 && deferred[A + 1].chp && can_inline_proto(deferred[A + 1].chp, *ctx.inline_stack, ctx.depth, inline_budget, false, true)) {
                  collect_all_defs();
                  for (int k = 1; k < ca_known && A + 1 + k < 256; k++) {
                    if (deferred[A + 1 + k].chp) { emit_materialize_def(deferred[A + 1 + k], reg_disp(A + 1 + k)); deferred[A + 1 + k].chp = nullptr; }
                  }
                  DeferredClos dc = deferred[A + 1];
                  PatchPool* p_errs = &patch_pools.emplace_back();
                  PatchPool* p_rets = &patch_pools.emplace_back();
                  emit_inlined_proto_fused(dc.chp, dc.ubinds, A + 2, ca_known - 1, ro + (int)(A + 1), inner_cr, p_errs, p_rets, i, true);
                  p_rets->target_pos = a.pos;
                  if (cr != 0) { a.mov_ri64(R::RCX, V_TRUE); a.mov_mr(R::RBX, reg_disp(A), R::RCX); }
                  size_t ok_done = a.pos;
                  int32_t da = reg_disp(A), da1 = reg_disp(A + 1), da2 = reg_disp(A + 2);
                  add_cold({}, ok_done, [&, p_errs, cr, da, da1, da2]() {
                    p_errs->target_pos = a.pos;
                    a.mov8_mi(R::R12, (int32_t)offsetof(VM, err), 0);
                    a.mov_rm(R::RDX, R::R12, (int32_t)offsetof(VM, err_val));
                    a.mov_mr(R::R12, (int32_t)offsetof(VM, err_val), R::R14);
                    if (cr != 0) {
                      a.mov_ri64(R::RCX, V_FALSE); a.mov_mr(R::RBX, da, R::RCX);
                      if (cr < 0 || cr >= 2) a.mov_mr(R::RBX, da1, R::RDX);
                      for (int k = 2; k < cr; k++) a.mov_mr(R::RBX, da + k * 8, R::R14);
                    }
                    if (cr < 0) { a.lea_rm(R::RCX, R::RBX, da2); a.mov_mr(R::RBP, -80, R::RCX); }
                  });
                  handled_spec = true;
                } else {
                  for (int k = 0; k < (ca_known >= 0 ? ca_known : 8) && A + 1 + k < 256; k++) {
                    if (deferred[A + 1 + k].chp) { emit_materialize_def(deferred[A + 1 + k], reg_disp(A + 1 + k)); deferred[A + 1 + k].chp = nullptr; }
                  }
                  Val pfn = is_clos(hints[A + 1]) ? hints[A + 1] : ((site_ic->fb_pcall_fn > 1) ? site_ic->fb_pcall_fn : 0);
                  if (pfn > 1 && is_clos(pfn) && as_clos(pfn)->gen >= 1 && ca_known >= 1 && can_inline_proto(as_clos(pfn)->p, *ctx.inline_stack, ctx.depth, inline_budget, true)) {
                    Clos* pcl = as_clos(pfn);
                    add_jit_dep(p, pcl);
                    a.mov_rm(R::RAX, R::RBX, reg_disp(A + 1));
                    a.mov_ri64(R::RCX, pfn);
                    a.cmp_rr(R::RAX, R::RCX);
                    slow_js.push_back(a.jcc_ph(CC::CC_NE));
                    PatchPool* p_errs = &patch_pools.emplace_back();
                    PatchPool* p_rets = &patch_pools.emplace_back();
                    emit_inlined_clos(pcl, A + 2, ca_known - 1, ro + (int)(A + 1), inner_cr, p_errs, p_rets, i, true);
                    p_rets->target_pos = a.pos;
                    if (cr != 0) { a.mov_ri64(R::RCX, V_TRUE); a.mov_mr(R::RBX, reg_disp(A), R::RCX); }
                    size_t ok_done = a.pos;
                    int32_t da = reg_disp(A), da1 = reg_disp(A + 1), da2 = reg_disp(A + 2);
                    add_cold({}, ok_done, [&, p_errs, cr, da, da1, da2]() {
                      p_errs->target_pos = a.pos;
                      a.mov8_mi(R::R12, (int32_t)offsetof(VM, err), 0);
                      a.mov_rm(R::RDX, R::R12, (int32_t)offsetof(VM, err_val));
                      a.mov_mr(R::R12, (int32_t)offsetof(VM, err_val), R::R14);
                      if (cr != 0) {
                        a.mov_ri64(R::RCX, V_FALSE); a.mov_mr(R::RBX, da, R::RCX);
                        if (cr < 0 || cr >= 2) a.mov_mr(R::RBX, da1, R::RDX);
                        for (int k = 2; k < cr; k++) a.mov_mr(R::RBX, da + k * 8, R::R14);
                      }
                      if (cr < 0) { a.lea_rm(R::RCX, R::RBX, da2); a.mov_mr(R::RBP, -80, R::RCX); }
                    });
                    handled_spec = true;
                  } else {
                    if (ca_known < 0) { emit_ca_r9(); a.cmp32_ri(R::R9, 1); slow_js.push_back(a.jcc_ph(CC::CC_L)); }
                    a.mov_rm(R::RAX, R::RBX, reg_disp(A + 1));
                    a.mov_rr(R::RCX, R::RAX); a.shr_ri(R::RCX, 48);
                    a.cmp32_ri(R::RCX, 0xFFFD); size_t is_p_cfn = a.jcc_ph(CC::CC_E);
                    a.cmp32_ri(R::RCX, 0xFFFC);
                    slow_js.push_back(a.jcc_ph(CC::CC_NE));
                    a.and_rr(R::RAX, R::R15);
                    a.mov_rm(R::R10, R::RAX, (int32_t)offsetof(Clos, p));
                    a.mov_rm(R::R10, R::R10, (int32_t)offsetof(Proto, jit_fn));
                    a.test_rr(R::R10, R::R10); slow_js.push_back(a.jcc_ph(CC::CC_E));
                    a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX);
                    if (ca_known < 0) a.sub_ri(R::R9, 1); else a.mov_ri32(R::R9, ca_known - 1);
                    a.lea_rm(R::RDX, R::RBX, reg_disp(A + 2));
                    a.lea_rm(R::RCX, R::RBX, reg_disp(A + 1));
                    a.mov_ri32s(R::R8, inner_cr);
                    a.call_r(R::R10);
                    { int32_t cidx = (int32_t)jit_inline_frames.size(); jit_inline_frames.push_back({cp, (int32_t)i, inl_pidx}); jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), nullptr, -1, cidx, false}); }
                    a.cmp8_mi(R::R12, (int32_t)offsetof(VM, err), 0);
                    size_t caught = a.jcc_ph(CC::CC_NE);
                    if (cr != 0) { a.mov_ri64(R::RCX, V_TRUE); a.mov_mr(R::RBX, reg_disp(A), R::RCX); }
                    if (cr < 0) {
                      a.cdqe(); a.add_ri(R::RAX, 1); a.lea_sib8(R::RCX, R::RBX, R::RAX, reg_disp(A)); a.mov_mr(R::RBP, -80, R::RCX);
                      maxstack_phs.push_back(a.lea_rm_disp32_ph(R::RCX, R::RBX)); a.mov_mr(R::R12, (int32_t)offsetof(VM, top), R::RCX);
                    } else emit_restore_top();
                    size_t ok_done = a.pos;
                    int32_t da = reg_disp(A), da1 = reg_disp(A + 1), da2 = reg_disp(A + 2);
                    int32_t dtop_p = (ca_known >= 0) ? reg_disp(A + 1 + (uint32_t)ca_known) : 0;
                    uint32_t spc_p = i;
                    add_cold({is_p_cfn}, ok_done, [&, da, da1, da2, dtop_p, ca_known, cr, site_ic, spc_p, cp, inl_pidx]() {
                      if (ca_known >= 0) a.lea_rm(R::RCX, R::RBX, dtop_p);
                      else a.mov_rm(R::RCX, R::RBP, -80);
                      a.mov_mr(R::R12, (int32_t)offsetof(VM, top), R::RCX);
                      a.mov_ri64(R::RCX, (uint64_t)(uintptr_t)site_ic); a.prep_arg7(R::RCX);
                      a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX);
                      if (ca_known >= 0) a.mov_ri32(R::RCX, ca_known - 1);
                      else { a.mov_rm(R::RCX, R::RBP, -80); a.lea_rm(R::RDX, R::RBX, da2); a.sub_rr(R::RCX, R::RDX); a.sar_ri(R::RCX, 3); }
                      a.lea_rm(R::RDX, R::RBX, da2);
                      a.lea_rm(R::R8, R::RBX, da);
                      a.mov_ri32s(R::R9, cr);
                      a.call_fn(jit_pcall_cfn);
                      jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc_p, inl_pidx, false});
                      a.done_arg7();
                      if (cr < 0) {
                        a.cdqe(); a.lea_sib8(R::RCX, R::RBX, R::RAX, da); a.mov_mr(R::RBP, -80, R::RCX);
                        maxstack_phs.push_back(a.lea_rm_disp32_ph(R::RCX, R::RBX)); a.mov_mr(R::R12, (int32_t)offsetof(VM, top), R::RCX);
                      } else emit_restore_top();
                    });
                    add_cold({caught}, ok_done, [&, cr, da, da1, da2]() {
                      a.mov8_mi(R::R12, (int32_t)offsetof(VM, err), 0);
                      a.mov_rm(R::RDX, R::R12, (int32_t)offsetof(VM, err_val));
                      a.mov_mr(R::R12, (int32_t)offsetof(VM, err_val), R::R14);
                      if (cr != 0) {
                        a.mov_ri64(R::RCX, V_FALSE); a.mov_mr(R::RBX, da, R::RCX);
                        if (cr < 0 || cr >= 2) a.mov_mr(R::RBX, da1, R::RDX);
                        for (int k = 2; k < cr; k++) a.mov_mr(R::RBX, da + k * 8, R::R14);
                      }
                      if (cr < 0) {
                        a.lea_rm(R::RCX, R::RBX, da2); a.mov_mr(R::RBP, -80, R::RCX);
                        maxstack_phs.push_back(a.lea_rm_disp32_ph(R::RCX, R::RBX)); a.mov_mr(R::R12, (int32_t)offsetof(VM, top), R::RCX);
                      } else emit_restore_top();
                    });
                    handled_spec = true;
                  }
                }
              } else {
                bool mat_any = false;
                for (int k = 0; k < (ca_known >= 0 ? ca_known : 8) && A + 1 + k < 256; k++) {
                  if (deferred[A + 1 + k].chp) { emit_materialize_def(deferred[A + 1 + k], reg_disp(A + 1 + k)); deferred[A + 1 + k].chp = nullptr; mat_any = true; }
                }
                if (mat_any) a.mov_rm(R::RAX, R::RBX, reg_disp(A));
                a.mov_ri64(R::RCX, spec_fn);
                a.cmp_rr(R::RAX, R::RCX);
                size_t mismatch = a.jcc_ph(CC::CC_NE);
                if (emit_spec_native(snid, A, B, ca_known, cr, site_ic, false, slow_js, done_js, i, nullptr, false, true)) {
                  slow_js.push_back(mismatch);
                  handled_spec = true;
                } else {
                  a.patch_here(mismatch);
                }
              }
            }
          }

          if (!handled_spec) {
            bool mat_any = false;
            for (int k = 0; k < (ca_known >= 0 ? ca_known : 8) && A + 1 + k < 256; k++) {
              if (deferred[A + 1 + k].chp) { emit_materialize_def(deferred[A + 1 + k], reg_disp(A + 1 + k)); deferred[A + 1 + k].chp = nullptr; mat_any = true; }
            }
            if (mat_any) a.mov_rm(R::RAX, R::RBX, reg_disp(A));
            a.mov_rr(R::RCX, R::RAX); a.shr_ri(R::RCX, 48); a.cmp32_ri(R::RCX, 0xFFFC);
            size_t not_clos = a.jcc_ph(CC::CC_NE);
            a.and_rr(R::RAX, R::R15);
            a.mov_rm(R::R10, R::RAX, (int32_t)offsetof(Clos, p));
            a.mov_rm(R::R10, R::R10, (int32_t)offsetof(Proto, jit_fn));
            a.test_rr(R::R10, R::R10);
            slow_js.push_back(a.jcc_ph(CC::CC_E));
            a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX);
            emit_ca_r9();
            a.lea_rm(R::RDX, R::RBX, reg_disp(A + 1));
            a.lea_rm(R::RCX, R::RBX, reg_disp(A));
            a.mov_ri32s(R::R8, cr);
            a.call_r(R::R10); rec_site(i);
            emit_check_err();
            if (cr < 0) {
              a.cdqe(); a.lea_sib8(R::RCX, R::RBX, R::RAX, reg_disp(A)); a.mov_mr(R::RBP, -80, R::RCX);
              maxstack_phs.push_back(a.lea_rm_disp32_ph(R::RCX, R::RBX)); a.mov_mr(R::R12, (int32_t)offsetof(VM, top), R::RCX);
            } else emit_restore_top();
            done_js.push_back(a.jmp_ph());
            a.patch_here(not_clos);

            if (ca_known < 0 || ca_known >= 1) {
              a.mov_ri64(R::RCX, make_cfn(NF_PCALL)); a.cmp_rr(R::RAX, R::RCX);
              size_t not_p = a.jcc_ph(CC::CC_NE);
              if (ca_known < 0) { emit_ca_r9(); a.cmp32_ri(R::R9, 1); slow_js.push_back(a.jcc_ph(CC::CC_L)); }
              a.mov_rm(R::RAX, R::RBX, reg_disp(A + 1));
              a.mov_rr(R::RCX, R::RAX); a.shr_ri(R::RCX, 48); a.cmp32_ri(R::RCX, 0xFFFC);
              slow_js.push_back(a.jcc_ph(CC::CC_NE));
              a.and_rr(R::RAX, R::R15);
              a.mov_rm(R::R10, R::RAX, (int32_t)offsetof(Clos, p));
              a.mov_rm(R::R10, R::R10, (int32_t)offsetof(Proto, jit_fn));
              a.test_rr(R::R10, R::R10); slow_js.push_back(a.jcc_ph(CC::CC_E));
              a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX);
              if (ca_known < 0) a.sub_ri(R::R9, 1); else a.mov_ri32(R::R9, ca_known - 1);
              a.lea_rm(R::RDX, R::RBX, reg_disp(A + 2));
              a.lea_rm(R::RCX, R::RBX, reg_disp(A + 1));
              int32_t inner_cr = cr < 0 ? -1 : (cr > 0 ? cr - 1 : 0);
              a.mov_ri32s(R::R8, inner_cr);
              a.call_r(R::R10);
              { int32_t cidx = (int32_t)jit_inline_frames.size(); jit_inline_frames.push_back({cp, (int32_t)i, inl_pidx}); jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), nullptr, -1, cidx, false}); }
              a.cmp8_mi(R::R12, (int32_t)offsetof(VM, err), 0);
              size_t caught = a.jcc_ph(CC::CC_NE);
              if (cr != 0) { a.mov_ri64(R::RCX, V_TRUE); a.mov_mr(R::RBX, reg_disp(A), R::RCX); }
              if (cr < 0) {
                a.cdqe(); a.add_ri(R::RAX, 1); a.lea_sib8(R::RCX, R::RBX, R::RAX, reg_disp(A)); a.mov_mr(R::RBP, -80, R::RCX);
                maxstack_phs.push_back(a.lea_rm_disp32_ph(R::RCX, R::RBX)); a.mov_mr(R::R12, (int32_t)offsetof(VM, top), R::RCX);
              } else emit_restore_top();
              done_js.push_back(a.jmp_ph());
              a.patch_here(caught);
              a.mov8_mi(R::R12, (int32_t)offsetof(VM, err), 0);
              a.mov_rm(R::RDX, R::R12, (int32_t)offsetof(VM, err_val));
              a.mov_mr(R::R12, (int32_t)offsetof(VM, err_val), R::R14);
              if (cr != 0) {
                a.mov_ri64(R::RCX, V_FALSE); a.mov_mr(R::RBX, reg_disp(A), R::RCX);
                if (cr < 0 || cr >= 2) a.mov_mr(R::RBX, reg_disp(A + 1), R::RDX);
                for (int k = 2; k < cr; k++) a.mov_mr(R::RBX, reg_disp(A + k), R::R14);
              }
              if (cr < 0) {
                a.lea_rm(R::RCX, R::RBX, reg_disp(A + 2)); a.mov_mr(R::RBP, -80, R::RCX);
                maxstack_phs.push_back(a.lea_rm_disp32_ph(R::RCX, R::RBX)); a.mov_mr(R::R12, (int32_t)offsetof(VM, top), R::RCX);
              } else emit_restore_top();
              done_js.push_back(a.jmp_ph());
              a.patch_here(not_p);
            }
            if (ca_known == 1) {
              for (NativeId nid : {NF_TYPE, NF_MATH_ABS, NF_MATH_SQRT, NF_TOSTRING, NF_OBJ_ADDR}) {
                a.mov_ri64(R::RCX, make_cfn(nid)); a.cmp_rr(R::RAX, R::RCX);
                size_t sk = a.jcc_ph(CC::CC_NE);
                emit_spec_native(nid, A, B, 1, cr, site_ic, false, slow_js, done_js, i);
                a.patch_here(sk);
              }
            }
            if (ca_known < 0 || ca_known >= 2) {
              a.mov_ri64(R::RCX, make_cfn(NF_OBJ_CALL)); a.cmp_rr(R::RAX, R::RCX);
              size_t sk = a.jcc_ph(CC::CC_NE);
              emit_spec_native(NF_OBJ_CALL, A, B, ca_known, cr, site_ic, false, slow_js, done_js, i);
              a.patch_here(sk);
            }
            slow_js.push_back(a.jmp_ph());
          }

          for (size_t dj : done_js) a.patch_here(dj);
          size_t call_resume = a.pos;

          if (!slow_js.empty()) {
            int32_t da = reg_disp(A), da1 = reg_disp(A + 1);
            int32_t dtop = (ca_known >= 0) ? reg_disp(A + 1 + (uint32_t)ca_known) : 0;
            uint32_t spc = i;
            add_cold(std::move(slow_js), call_resume, [&, da, da1, dtop, ca_known, cr, site_ic, spc, cp, inl_pidx, cur_err, slow_defs]() {
              for (const SavedDef& sd : slow_defs) {
                JitUpvBind* uarr = sd.dc.chp->nup ? (JitUpvBind*)bump(sd.dc.chp->nup * sizeof(JitUpvBind)) : nullptr;
                if (uarr) memcpy(uarr, sd.dc.ubinds, sd.dc.chp->nup * sizeof(JitUpvBind));
                a.mov_rr(R::RDI, R::R12);
                a.mov_ri64(R::RSI, (uint64_t)(uintptr_t)sd.dc.chp);
                a.mov_rr(R::RDX, R::RBX);
                a.mov_rr(R::RCX, R::R13);
                a.mov_ri64(R::R8, (uint64_t)(uintptr_t)uarr);
                a.call_fn(jit_closure_ubind);
                a.mov_mr(R::RBX, sd.disp, R::RAX);
              }
              if (ca_known >= 0) a.lea_rm(R::RAX, R::RBX, dtop);
              else a.mov_rm(R::RAX, R::RBP, -80);
              a.mov_mr(R::R12, (int32_t)offsetof(VM, top), R::RAX);
              a.mov_ri64(R::RAX, (uint64_t)(uintptr_t)site_ic); a.prep_arg7(R::RAX);
              a.mov_rr(R::RDI, R::R12); a.mov_rm(R::RSI, R::RBX, da);
              if (ca_known >= 0) a.mov_ri32(R::RCX, ca_known);
              else { a.mov_rm(R::RCX, R::RBP, -80); a.lea_rm(R::RDX, R::RBX, da1); a.sub_rr(R::RCX, R::RDX); a.sar_ri(R::RCX, 3); }
              a.lea_rm(R::RDX, R::RBX, da1);
              a.lea_rm(R::R8, R::RBX, da);
              a.mov_ri32s(R::R9, cr);
              a.call_fn(jit_call_slow);
              jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc, inl_pidx, false});
              a.done_arg7();
              emit_check_err_pool(cur_err);
              if (cr < 0) {
                a.cdqe(); a.lea_sib8(R::RCX, R::RBX, R::RAX, da); a.mov_mr(R::RBP, -80, R::RCX);
                maxstack_phs.push_back(a.lea_rm_disp32_ph(R::RCX, R::RBX)); a.mov_mr(R::R12, (int32_t)offsetof(VM, top), R::RCX);
              } else emit_restore_top();
            });
          }
          memset(rtype, 0, sizeof(rtype));
          for (int k = 0; k < (cr < 0 ? 4 : cr); k++) if (A + k < 256) { hints[A + k] = 0; const_tab[A + k] = 0; deferred[A + k].chp = nullptr; }
          break;
        }
        case 69: { // TAILCALL
          int ca_known = (B > 0) ? (int)(B - 1) : ((kv_top_reg >= (int)(A + 1)) ? (kv_top_reg - (int)(A + 1)) : -1);
          kv_top_reg = -1;
          IC* site_ic = &ctx.site_ics[i];

          // Direct tailcall to a deferred closure!
          if (deferred[A].chp && ca_known >= 0 && can_inline_proto(deferred[A].chp, *ctx.inline_stack, ctx.depth, inline_budget, false, true)) {
            DeferredClos dc = deferred[A];
            deferred[A].chp = nullptr;
            for (int k = 0; k < ca_known && A + 1 + k < 256; k++) {
              if (deferred[A + 1 + k].chp) { emit_materialize_def(deferred[A + 1 + k], reg_disp(A + 1 + k)); deferred[A + 1 + k].chp = nullptr; }
            }
            if (ctx.ret_dst_reg >= 0) {
              emit_inlined_proto_fused(dc.chp, dc.ubinds, A + 1, ca_known, ctx.ret_dst_reg, ctx.known_nret, cur_err, cur_ret, i, false);
              cur_ret->phs.push_back(a.jmp_ph());
            } else {
              emit_inlined_proto_fused(dc.chp, dc.ubinds, A + 1, ca_known, -1, -2, cur_err, nullptr, i, false);
            }
            break;
          }

          Val spec_fn = 0;
          if (tier2) {
            if (site_ic->fb_fn > 1) spec_fn = site_ic->fb_fn;
            else if (hints[A] > 1 && (is_cfn(hints[A]) || is_clos(hints[A]))) spec_fn = hints[A];
          }

          bool will_inline_tail = false;
          if (tier2 && spec_fn > 1 && ca_known >= 0) {
            if (is_clos(spec_fn) && can_inline_proto(as_clos(spec_fn)->p, *ctx.inline_stack, ctx.depth, inline_budget, true)) will_inline_tail = true;
            if (spec_fn == make_cfn(NF_PCALL) && ca_known >= 1 && deferred[A + 1].chp && can_inline_proto(deferred[A + 1].chp, *ctx.inline_stack, ctx.depth, inline_budget, false, true)) will_inline_tail = true;
          }
          if (ctx.ret_dst_reg < 0 && !will_inline_tail) emit_close_upvs(false, cp, (int32_t)i, inl_pidx);

          a.mov_rm(R::RAX, R::RBX, reg_disp(A));
          if (!tier2) {
            a.mov_ri64(R::RSI, (uint64_t)(uintptr_t)site_ic);
            a.cmp_mi0(R::RSI, (int32_t)offsetof(IC, fb_fn));
            size_t do_fb = a.jcc_ph(CC::CC_E);
            size_t fb_res = a.pos;
            bool has_a1 = (B == 0 || B >= 2);
            int32_t da = reg_disp(A), da1 = reg_disp(A + 1);
            add_cold({do_fb}, fb_res, [&, has_a1, da, da1]() {
              a.mov_rr(R::RDI, R::R12);
              a.mov_rr(R::RDX, R::RAX);
              if (has_a1) a.mov_rm(R::RCX, R::RBX, da1); else a.mov_ri32(R::RCX, 0);
              a.call_fn(jit_record_fb);
              a.mov_rm(R::RAX, R::RBX, da);
            });
          }

          auto emit_ca_r9 = [&]() {
            if (ca_known >= 0) a.mov_ri32(R::R9, ca_known);
            else {
              a.mov_rm(R::R9, R::RBP, -80);
              a.lea_rm(R::RDX, R::RBX, reg_disp(A + 1));
              a.sub_rr(R::R9, R::RDX);
              a.sar_ri(R::R9, 3);
            }
          };

          std::vector<size_t> t_slow, t_done;
          bool handled_spec = false;
          struct SavedDef { int32_t disp; DeferredClos dc; };
          std::vector<SavedDef> slow_defs;
          auto collect_all_defs = [&]() {
            int lim = (ca_known >= 0) ? ca_known : 8;
            for (int k = 0; k < lim && A + 1 + k < 256; k++) {
              if (deferred[A + 1 + k].chp) slow_defs.push_back({reg_disp(A + 1 + k), deferred[A + 1 + k]});
            }
          };

          if (tier2 && spec_fn > 1) {
            if (is_clos(spec_fn) && as_clos(spec_fn)->gen >= 1) {
              Clos* tcl = as_clos(spec_fn);
              bool has_def_arg = false;
              std::unique_ptr<DeferredClos[]> arg_def;
              bool can_pass_defs = (ca_known >= 0 && ca_known <= 16);
              if (can_pass_defs) {
                for (int k = 0; k < ca_known && A + 1 + k < 256; k++) {
                  if (deferred[A + 1 + k].chp) {
                    if ((uint32_t)k < tcl->p->numparams && param_only_called_or_pcalled(tcl->p, (uint32_t)k)) {
                      if (!arg_def) arg_def.reset(new DeferredClos[16]());
                      arg_def[k] = deferred[A + 1 + k];
                      has_def_arg = true;
                    } else can_pass_defs = false;
                  }
                }
              }
              if (ca_known >= 0 && tcl->gen >= 1 && can_inline_proto(tcl->p, *ctx.inline_stack, ctx.depth, inline_budget, true, has_def_arg)) {
                add_jit_dep(p, tcl);
                a.mov_ri64(R::RCX, spec_fn); a.cmp_rr(R::RAX, R::RCX);
                t_slow.push_back(a.jcc_ph(CC::CC_NE));
                collect_all_defs();
                if (!can_pass_defs) {
                  for (int k = 0; k < ca_known && A + 1 + k < 256; k++) {
                    if (deferred[A + 1 + k].chp) { emit_materialize_def(deferred[A + 1 + k], reg_disp(A + 1 + k)); deferred[A + 1 + k].chp = nullptr; }
                  }
                  slow_defs.clear();
                }
                if (ctx.ret_dst_reg >= 0) {
                  emit_inlined_clos(tcl, A + 1, ca_known, ctx.ret_dst_reg, ctx.known_nret, cur_err, cur_ret, i, false, true, (can_pass_defs && has_def_arg) ? arg_def.get() : nullptr);
                  cur_ret->phs.push_back(a.jmp_ph());
                } else {
                  emit_inlined_clos(tcl, A + 1, ca_known, -1, -2, cur_err, nullptr, i, false, true, (can_pass_defs && has_def_arg) ? arg_def.get() : nullptr);
                }
                handled_spec = true;
              }
            } else if (is_cfn(spec_fn)) {
              NativeId snid = (NativeId)as_cfn(spec_fn);
              if (snid == NF_PCALL && (ca_known < 0 || ca_known >= 1)) {
                a.mov_ri64(R::RCX, spec_fn); a.cmp_rr(R::RAX, R::RCX);
                t_slow.push_back(a.jcc_ph(CC::CC_NE));
                if (ca_known >= 1 && deferred[A + 1].chp &&
                    can_inline_proto(deferred[A + 1].chp, *ctx.inline_stack, ctx.depth, inline_budget, false, true)) {
                  collect_all_defs();
                  for (int k = 1; k < ca_known && A + 1 + k < 256; k++) {
                    if (deferred[A + 1 + k].chp) { emit_materialize_def(deferred[A + 1 + k], reg_disp(A + 1 + k)); deferred[A + 1 + k].chp = nullptr; }
                  }
                  DeferredClos dc = deferred[A + 1];
                  if (ctx.ret_dst_reg >= 0) {
                    int32_t tr = ctx.known_nret;
                    int32_t inner_cr = tr < 0 ? -1 : (tr > 0 ? tr - 1 : 0);
                    PatchPool* p_errs = &patch_pools.emplace_back();
                    PatchPool* p_rets = &patch_pools.emplace_back();
                    emit_inlined_proto_fused(dc.chp, dc.ubinds, A + 2, ca_known - 1, ctx.ret_dst_reg + 1, inner_cr, p_errs, p_rets, i, true);
                    p_rets->target_pos = a.pos;
                    if (tr != 0) { a.mov_ri64(R::RCX, V_TRUE); a.mov_mr(R::RBX, ctx.ret_dst_reg * 8, R::RCX); }
                    cur_ret->phs.push_back(a.jmp_ph());
                    int32_t rd = ctx.ret_dst_reg * 8;
                    add_cold({}, 0, [&, p_errs, cur_ret, tr, rd]() {
                      p_errs->target_pos = a.pos;
                      a.mov8_mi(R::R12, (int32_t)offsetof(VM, err), 0);
                      a.mov_rm(R::RDX, R::R12, (int32_t)offsetof(VM, err_val));
                      a.mov_mr(R::R12, (int32_t)offsetof(VM, err_val), R::R14);
                      if (tr != 0) {
                        a.mov_ri64(R::RCX, V_FALSE); a.mov_mr(R::RBX, rd, R::RCX);
                        if (tr < 0 || tr >= 2) a.mov_mr(R::RBX, rd + 8, R::RDX);
                        for (int k = 2; k < tr; k++) a.mov_mr(R::RBX, rd + k * 8, R::R14);
                      }
                      if (tr < 0) { a.lea_rm(R::RCX, R::RBX, rd + 16); a.mov_mr(R::RBP, -80, R::RCX); }
                      cur_ret->phs.push_back(a.jmp_ph());
                    });
                  } else {
                    // Root function tail-calling pcall(function() ... end): inline into scratch regs R[A+1..] and copy to [rbp-96]!
                    PatchPool* p_errs = &patch_pools.emplace_back();
                    PatchPool* p_rets = &patch_pools.emplace_back();
                    emit_inlined_proto_fused(dc.chp, dc.ubinds, A + 2, ca_known - 1, ro + (int)(A + 1), -1, p_errs, p_rets, i, true);
                    p_rets->target_pos = a.pos;
                    emit_close_upvs(false, cp, (int32_t)i, inl_pidx, true, false);
                    a.mov_rm(R::RSI, R::RBP, -80); a.lea_rm(R::RDX, R::RBX, reg_disp(A + 1));
                    a.sub_rr(R::RSI, R::RDX); a.sar_ri(R::RSI, 3); // RSI = inner_got
                    a.mov_rm(R::RCX, R::RBP, -48); // RCX = nret
                    a.cmp_ri(R::RCX, 0); size_t z0 = a.jcc_ph(CC::CC_E);
                    a.mov_rm(R::R11, R::RBP, -96);
                    a.mov_ri64(R::RAX, V_TRUE); a.mov_mr(R::R11, 0, R::RAX);
                    a.cmp_ri(R::RCX, 0); size_t is_m = a.jcc_ph(CC::CC_L);
                    // Fixed nret > 0: copy min(RSI, RCX-1) to dst[1..], nil-fill rest
                    a.mov_rr(R::R8, R::RCX); a.sub_ri(R::R8, 1);
                    a.cmp_rr(R::RSI, R::R8); size_t le1 = a.jcc_ph(CC::CC_GE); a.mov_rr(R::R8, R::RSI); a.patch_here(le1);
                    a.mov_ri32(R::RDX, 0); a.cmp_rr(R::RDX, R::R8); size_t sk1 = a.jcc_ph(CC::CC_GE);
                    size_t lp1 = a.pos; a.mov_rm_sib(R::RAX, R::RBX, R::RDX, 3, reg_disp(A + 1)); a.mov_mr_sib(R::R11, R::RDX, 3, 8, R::RAX);
                    a.add_ri(R::RDX, 1); a.cmp_rr(R::RDX, R::R8); size_t bk1 = a.jcc_ph(CC::CC_L); a.patch(bk1, lp1); a.patch_here(sk1);
                    a.add_ri(R::RDX, 1); a.cmp_rr(R::RDX, R::RCX); size_t sk2 = a.jcc_ph(CC::CC_GE);
                    size_t lp2 = a.pos; a.mov_mr_sib(R::R11, R::RDX, 3, 0, R::R14);
                    a.add_ri(R::RDX, 1); a.cmp_rr(R::RDX, R::RCX); size_t bk2 = a.jcc_ph(CC::CC_L); a.patch(bk2, lp2); a.patch_here(sk2);
                    a.mov_rr(R::RAX, R::RCX); emit_epilogue();
                    a.patch_here(is_m);
                    a.mov_ri32(R::RDX, 0); a.cmp_rr(R::RDX, R::RSI); size_t skm = a.jcc_ph(CC::CC_GE);
                    size_t lpm = a.pos; a.mov_rm_sib(R::RAX, R::RBX, R::RDX, 3, reg_disp(A + 1)); a.mov_mr_sib(R::R11, R::RDX, 3, 8, R::RAX);
                    a.add_ri(R::RDX, 1); a.cmp_rr(R::RDX, R::RSI); size_t bkm = a.jcc_ph(CC::CC_L); a.patch(bkm, lpm); a.patch_here(skm);
                    a.mov_rr(R::RAX, R::RSI); a.add_ri(R::RAX, 1); emit_epilogue();
                    a.patch_here(z0); a.mov_ri32(R::RAX, 0); emit_epilogue();
                    add_cold({}, 0, [&, p_errs]() {
                      p_errs->target_pos = a.pos;
                      a.mov8_mi(R::R12, (int32_t)offsetof(VM, err), 0);
                      a.mov_rm(R::R8, R::R12, (int32_t)offsetof(VM, err_val));
                      a.mov_mr(R::R12, (int32_t)offsetof(VM, err_val), R::R14);
                      // Inline upvalue/TBC close check (NEVER call add_cold inside add_cold!), preserving R8 across call!
                      a.mov_rm(R::RAX, R::R12, (int32_t)offsetof(VM, open_upvs));
                      a.test_rr(R::RAX, R::RAX); size_t nu = a.jcc_ph(CC::CC_E);
                      a.cmp_rm(R::RBX, R::RAX, (int32_t)offsetof(Upval, loc)); size_t hu = a.jcc_ph(CC::CC_BE);
                      a.patch_here(nu); a.cmp32_mi(R::R12, (int32_t)offsetof(VM, tbc_top), 0); size_t skc = a.jcc_ph(CC::CC_E);
                      a.patch_here(hu);
                      a.mov_mr(R::RBP, -296, R::R8);
                      emit_sync_top(); a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RBX); a.call_fn(jit_close_upvs);
                      a.mov_rm(R::R8, R::RBP, -296);
                      a.patch_here(skc);
                      a.mov_rm(R::RCX, R::RBP, -48); a.cmp_ri(R::RCX, 0); size_t ez0 = a.jcc_ph(CC::CC_E);
                      a.mov_rm(R::R11, R::RBP, -96);
                      a.mov_ri64(R::RAX, V_FALSE); a.mov_mr(R::R11, 0, R::RAX);
                      a.cmp_ri(R::RCX, 1); size_t ez1 = a.jcc_ph(CC::CC_E);
                      a.mov_mr(R::R11, 8, R::R8);
                      a.cmp_ri(R::RCX, 0); size_t ezm = a.jcc_ph(CC::CC_L);
                      a.mov_ri32(R::RDX, 2); a.cmp_rr(R::RDX, R::RCX); size_t esn = a.jcc_ph(CC::CC_GE);
                      size_t elp = a.pos; a.mov_mr_sib(R::R11, R::RDX, 3, 0, R::R14);
                      a.add_ri(R::RDX, 1); a.cmp_rr(R::RDX, R::RCX); size_t ebk = a.jcc_ph(CC::CC_L); a.patch(ebk, elp); a.patch_here(esn);
                      a.mov_rr(R::RAX, R::RCX); emit_epilogue();
                      a.patch_here(ezm); a.mov_ri32(R::RAX, 2); emit_epilogue();
                      a.patch_here(ez1); a.mov_ri32(R::RAX, 1); emit_epilogue();
                      a.patch_here(ez0); a.mov_ri32(R::RAX, 0); emit_epilogue();
                    });
                  }
                  handled_spec = true;
                } else {
                  for (int k = 0; k < (ca_known >= 0 ? ca_known : 8) && A + 1 + k < 256; k++) {
                    if (deferred[A + 1 + k].chp) { emit_materialize_def(deferred[A + 1 + k], reg_disp(A + 1 + k)); deferred[A + 1 + k].chp = nullptr; }
                  }
                  if (ca_known < 0) { emit_ca_r9(); a.cmp32_ri(R::R9, 1); t_slow.push_back(a.jcc_ph(CC::CC_L)); }
                  a.cmp32_mi(R::R12, (int32_t)offsetof(VM, call_depth), 120);
                  t_slow.push_back(a.jcc_ph(CC::CC_GE));
                  a.mov_rm(R::RAX, R::RBX, reg_disp(A + 1));
                  a.mov_rr(R::RCX, R::RAX); a.shr_ri(R::RCX, 48);
                  a.cmp32_ri(R::RCX, 0xFFFD); size_t is_tp_cfn = a.jcc_ph(CC::CC_E);
                  a.cmp32_ri(R::RCX, 0xFFFC); t_slow.push_back(a.jcc_ph(CC::CC_NE));
                  a.and_rr(R::RAX, R::R15);
                  a.mov_rm(R::R10, R::RAX, (int32_t)offsetof(Clos, p));
                  a.mov_rm(R::R10, R::R10, (int32_t)offsetof(Proto, jit_fn));
                  a.test_rr(R::R10, R::R10); t_slow.push_back(a.jcc_ph(CC::CC_E));
                  a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX);
                  if (ca_known < 0) a.sub_ri(R::R9, 1); else a.mov_ri32(R::R9, ca_known - 1);
                  a.lea_rm(R::RDX, R::RBX, reg_disp(A + 2));
                  if (ctx.ret_dst_reg >= 0) {
                    int32_t tr = ctx.known_nret;
                    int32_t inner_cr = tr < 0 ? -1 : (tr > 0 ? tr - 1 : 0);
                    a.lea_rm(R::RCX, R::RBX, (ctx.ret_dst_reg + 1) * 8);
                    a.mov_ri32s(R::R8, inner_cr);
                    a.call_r(R::R10);
                    { int32_t cidx = (int32_t)jit_inline_frames.size(); jit_inline_frames.push_back({cp, (int32_t)i, inl_pidx}); jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), nullptr, -1, cidx, true}); }
                    a.cmp8_mi(R::R12, (int32_t)offsetof(VM, err), 0);
                    size_t caught = a.jcc_ph(CC::CC_NE);
                    if (tr != 0) { a.mov_ri64(R::RCX, V_TRUE); a.mov_mr(R::RBX, ctx.ret_dst_reg * 8, R::RCX); }
                    if (tr < 0) { a.cdqe(); a.add_ri(R::RAX, 1); a.lea_sib8(R::RCX, R::RBX, R::RAX, ctx.ret_dst_reg * 8); a.mov_mr(R::RBP, -80, R::RCX); }
                    else emit_restore_top();
                    cur_ret->phs.push_back(a.jmp_ph());
                    int32_t rd = ctx.ret_dst_reg * 8;
                    add_cold({caught}, 0, [&, tr, rd, cur_ret]() {
                      a.mov8_mi(R::R12, (int32_t)offsetof(VM, err), 0);
                      a.mov_rm(R::RDX, R::R12, (int32_t)offsetof(VM, err_val));
                      a.mov_mr(R::R12, (int32_t)offsetof(VM, err_val), R::R14);
                      if (tr != 0) {
                        a.mov_ri64(R::RCX, V_FALSE); a.mov_mr(R::RBX, rd, R::RCX);
                        if (tr < 0 || tr >= 2) a.mov_mr(R::RBX, rd + 8, R::RDX);
                        for (int k = 2; k < tr; k++) a.mov_mr(R::RBX, rd + k * 8, R::R14);
                      }
                      if (tr < 0) { a.lea_rm(R::RCX, R::RBX, rd + 16); a.mov_mr(R::RBP, -80, R::RCX); }
                      else emit_restore_top();
                      cur_ret->phs.push_back(a.jmp_ph());
                    });
                  } else {
                    a.mov_rm(R::RCX, R::RBP, -96); a.add_ri(R::RCX, 8);
                    a.mov_rm(R::R8, R::RBP, -48);
                    a.cmp_ri(R::R8, 0); size_t nr_le0 = a.jcc_ph(CC::CC_LE);
                    a.sub_ri(R::R8, 1);
                    a.patch_here(nr_le0);
                    a.call_r(R::R10);
                    { int32_t cidx = (int32_t)jit_inline_frames.size(); jit_inline_frames.push_back({cp, (int32_t)i, inl_pidx}); jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), nullptr, -1, cidx, true}); }
                    a.cmp8_mi(R::R12, (int32_t)offsetof(VM, err), 0);
                    size_t caught = a.jcc_ph(CC::CC_NE);
                    a.mov_rm(R::RCX, R::RBP, -48);
                    a.cmp_ri(R::RCX, 0); size_t z0 = a.jcc_ph(CC::CC_E);
                    a.mov_rm(R::R11, R::RBP, -96);
                    a.mov_ri64(R::RDX, V_TRUE); a.mov_mr(R::R11, 0, R::RDX);
                    a.cmp_ri(R::RCX, 0); size_t ism = a.jcc_ph(CC::CC_L);
                    a.mov_rr(R::RAX, R::RCX); emit_epilogue();
                    a.patch_here(ism); a.cdqe(); a.add_ri(R::RAX, 1); emit_epilogue();
                    a.patch_here(z0); a.mov_ri32(R::RAX, 0); emit_epilogue();
                    add_cold({caught}, 0, [&]() {
                      a.mov8_mi(R::R12, (int32_t)offsetof(VM, err), 0);
                      a.mov_rm(R::R8, R::R12, (int32_t)offsetof(VM, err_val));
                      a.mov_mr(R::R12, (int32_t)offsetof(VM, err_val), R::R14);
                      a.mov_rm(R::RCX, R::RBP, -48); a.cmp_ri(R::RCX, 0); size_t ez0 = a.jcc_ph(CC::CC_E);
                      a.mov_rm(R::R11, R::RBP, -96);
                      a.mov_ri64(R::RAX, V_FALSE); a.mov_mr(R::R11, 0, R::RAX);
                      a.cmp_ri(R::RCX, 1); size_t ez1 = a.jcc_ph(CC::CC_E);
                      a.mov_mr(R::R11, 8, R::R8);
                      a.cmp_ri(R::RCX, 0); size_t ezm = a.jcc_ph(CC::CC_L);
                      a.mov_ri32(R::RDX, 2); a.cmp_rr(R::RDX, R::RCX); size_t esn = a.jcc_ph(CC::CC_GE);
                      size_t elp = a.pos; a.mov_mr_sib(R::R11, R::RDX, 3, 0, R::R14);
                      a.add_ri(R::RDX, 1); a.cmp_rr(R::RDX, R::RCX); size_t ebk = a.jcc_ph(CC::CC_L); a.patch(ebk, elp); a.patch_here(esn);
                      a.mov_rr(R::RAX, R::RCX); emit_epilogue();
                      a.patch_here(ezm); a.mov_ri32(R::RAX, 2); emit_epilogue();
                      a.patch_here(ez1); a.mov_ri32(R::RAX, 1); emit_epilogue();
                      a.patch_here(ez0); a.mov_ri32(R::RAX, 0); emit_epilogue();
                    });
                  }
                  int32_t da2 = reg_disp(A + 2), dtop_p = (ca_known >= 0) ? reg_disp(A + 1 + (uint32_t)ca_known) : 0;
                  int rdst_reg = ctx.ret_dst_reg, knret = ctx.known_nret;
                  uint32_t spc_p = i;
                  add_cold({is_tp_cfn}, 0, [&, da2, dtop_p, ca_known, rdst_reg, knret, site_ic, spc_p, cp, inl_pidx, cur_ret]() {
                    if (ca_known >= 0) a.lea_rm(R::RCX, R::RBX, dtop_p);
                    else a.mov_rm(R::RCX, R::RBP, -80);
                    a.mov_mr(R::R12, (int32_t)offsetof(VM, top), R::RCX);
                    a.mov_ri64(R::RCX, (uint64_t)(uintptr_t)site_ic); a.prep_arg7(R::RCX);
                    a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX);
                    if (ca_known >= 0) a.mov_ri32(R::RCX, ca_known - 1);
                    else { a.mov_rm(R::RCX, R::RBP, -80); a.lea_rm(R::RDX, R::RBX, da2); a.sub_rr(R::RCX, R::RDX); a.sar_ri(R::RCX, 3); }
                    a.lea_rm(R::RDX, R::RBX, da2);
                    if (rdst_reg >= 0) {
                      a.lea_rm(R::R8, R::RBX, rdst_reg * 8); a.mov_ri32s(R::R9, knret);
                      a.call_fn(jit_pcall_cfn);
                      jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc_p, inl_pidx, true});
                      a.done_arg7();
                      if (knret < 0) { a.cdqe(); a.lea_sib8(R::RCX, R::RBX, R::RAX, rdst_reg * 8); a.mov_mr(R::RBP, -80, R::RCX); }
                      else emit_restore_top();
                      cur_ret->phs.push_back(a.jmp_ph());
                    } else {
                      a.mov_rm(R::R8, R::RBP, -96); a.mov_rm(R::R9, R::RBP, -48);
                      a.call_fn(jit_pcall_cfn);
                      jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc_p, inl_pidx, true});
                      a.done_arg7();
                      emit_epilogue();
                    }
                  });
                  handled_spec = true;
                }
              } else {
                bool mat_any = false;
                for (int k = 0; k < (ca_known >= 0 ? ca_known : 8) && A + 1 + k < 256; k++) {
                  if (deferred[A + 1 + k].chp) { emit_materialize_def(deferred[A + 1 + k], reg_disp(A + 1 + k)); deferred[A + 1 + k].chp = nullptr; mat_any = true; }
                }
                if (mat_any) a.mov_rm(R::RAX, R::RBX, reg_disp(A));
                a.mov_ri64(R::RCX, spec_fn); a.cmp_rr(R::RAX, R::RCX);
                size_t mm = a.jcc_ph(CC::CC_NE);
                if (emit_spec_native(snid, A, B, ca_known, ctx.known_nret, site_ic, true, t_slow, t_done, i, nullptr, false, true)) {
                  t_slow.push_back(mm);
                  handled_spec = true;
                } else a.patch_here(mm);
              }
            }
          }

          if (!handled_spec) {
            bool mat_any = false;
            for (int k = 0; k < (ca_known >= 0 ? ca_known : 8) && A + 1 + k < 256; k++) {
              if (deferred[A + 1 + k].chp) { emit_materialize_def(deferred[A + 1 + k], reg_disp(A + 1 + k)); deferred[A + 1 + k].chp = nullptr; mat_any = true; }
            }
            if (mat_any) a.mov_rm(R::RAX, R::RBX, reg_disp(A));
            a.cmp32_mi(R::R12, (int32_t)offsetof(VM, call_depth), 120);
            t_slow.push_back(a.jcc_ph(CC::CC_GE));
            a.mov_rr(R::RCX, R::RAX); a.shr_ri(R::RCX, 48); a.cmp32_ri(R::RCX, 0xFFFC);
            size_t not_clos = a.jcc_ph(CC::CC_NE);
            a.and_rr(R::RAX, R::R15);
            a.mov_rm(R::R10, R::RAX, (int32_t)offsetof(Clos, p));
            a.mov_rm(R::R10, R::R10, (int32_t)offsetof(Proto, jit_fn));
            a.test_rr(R::R10, R::R10); t_slow.push_back(a.jcc_ph(CC::CC_E));
            a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX);
            emit_ca_r9();
            a.lea_rm(R::RDX, R::RBX, reg_disp(A + 1));
            if (ctx.ret_dst_reg >= 0) {
              a.lea_rm(R::RCX, R::RBX, ctx.ret_dst_reg * 8);
              a.mov_ri32s(R::R8, ctx.known_nret);
              a.call_r(R::R10); rec_site(i, -2, true); emit_check_err();
              if (ctx.known_nret < 0) { a.cdqe(); a.lea_sib8(R::RCX, R::RBX, R::RAX, ctx.ret_dst_reg * 8); a.mov_mr(R::RBP, -80, R::RCX); }
              else emit_restore_top();
              cur_ret->phs.push_back(a.jmp_ph());
            } else {
              a.mov_rm(R::RCX, R::RBP, -96); a.mov_rm(R::R8, R::RBP, -48);
              a.call_r(R::R10); rec_site(i, -2, true); emit_epilogue();
            }
            a.patch_here(not_clos);
            for (NativeId nid : {NF_OBJ_CALL, NF_OBJ_ADDR, NF_OBJ_ELEM, NF_FD_DATA}) {
              a.mov_ri64(R::RCX, make_cfn(nid)); a.cmp_rr(R::RAX, R::RCX);
              size_t sk = a.jcc_ph(CC::CC_NE);
              if (!emit_spec_native(nid, A, B, ca_known, ctx.known_nret, site_ic, true, t_slow, t_done, i)) {}
              a.patch_here(sk);
            }
            t_slow.push_back(a.jmp_ph());
          }

          if (!t_slow.empty()) {
            int32_t da = reg_disp(A), da1 = reg_disp(A + 1);
            int32_t dtop = (ca_known >= 0) ? reg_disp(A + 1 + (uint32_t)ca_known) : 0;
            int rdst_reg = ctx.ret_dst_reg, knret = ctx.known_nret;
            uint32_t spc = i;
            add_cold(std::move(t_slow), 0, [&, da, da1, dtop, ca_known, rdst_reg, knret, site_ic, spc, cp, inl_pidx, cur_err, cur_ret, slow_defs, will_inline_tail]() {
              for (const SavedDef& sd : slow_defs) {
                JitUpvBind* uarr = sd.dc.chp->nup ? (JitUpvBind*)bump(sd.dc.chp->nup * sizeof(JitUpvBind)) : nullptr;
                if (uarr) memcpy(uarr, sd.dc.ubinds, sd.dc.chp->nup * sizeof(JitUpvBind));
                a.mov_rr(R::RDI, R::R12);
                a.mov_ri64(R::RSI, (uint64_t)(uintptr_t)sd.dc.chp);
                a.mov_rr(R::RDX, R::RBX);
                a.mov_rr(R::RCX, R::R13);
                a.mov_ri64(R::R8, (uint64_t)(uintptr_t)uarr);
                a.call_fn(jit_closure_ubind);
                a.mov_mr(R::RBX, sd.disp, R::RAX);
              }
              if (rdst_reg < 0 && will_inline_tail) {
                a.mov_rm(R::RAX, R::R12, (int32_t)offsetof(VM, open_upvs));
                a.test_rr(R::RAX, R::RAX); size_t nu = a.jcc_ph(CC::CC_E);
                a.cmp_rm(R::RBX, R::RAX, (int32_t)offsetof(Upval, loc)); size_t hu = a.jcc_ph(CC::CC_BE);
                a.patch_here(nu); a.cmp32_mi(R::R12, (int32_t)offsetof(VM, tbc_top), 0); size_t skc = a.jcc_ph(CC::CC_E);
                a.patch_here(hu); emit_sync_top(); a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RBX); a.call_fn(jit_close_upvs);
                a.patch_here(skc);
              }
              if (ca_known >= 0) a.lea_rm(R::RAX, R::RBX, dtop);
              else a.mov_rm(R::RAX, R::RBP, -80);
              a.mov_mr(R::R12, (int32_t)offsetof(VM, top), R::RAX);
              a.mov_ri64(R::RAX, (uint64_t)(uintptr_t)site_ic); a.prep_arg7(R::RAX);
              a.mov_rr(R::RDI, R::R12); a.mov_rm(R::RSI, R::RBX, da);
              if (ca_known >= 0) a.mov_ri32(R::RCX, ca_known);
              else { a.mov_rm(R::RCX, R::RBP, -80); a.lea_rm(R::RDX, R::RBX, da1); a.sub_rr(R::RCX, R::RDX); a.sar_ri(R::RCX, 3); }
              a.lea_rm(R::RDX, R::RBX, da1);
              if (rdst_reg >= 0) {
                a.lea_rm(R::R8, R::RBX, rdst_reg * 8);
                a.mov_ri32s(R::R9, knret);
                a.call_fn(jit_tailcall_slow);
                jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc, inl_pidx, true});
                a.done_arg7(); emit_check_err_pool(cur_err);
                if (knret < 0) { a.cdqe(); a.lea_sib8(R::RCX, R::RBX, R::RAX, rdst_reg * 8); a.mov_mr(R::RBP, -80, R::RCX); }
                else emit_restore_top();
                cur_ret->phs.push_back(a.jmp_ph());
              } else {
                a.mov_rm(R::R8, R::RBP, -96); a.mov_rm(R::R9, R::RBP, -48);
                a.call_fn(jit_tailcall_slow);
                jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc, inl_pidx, true});
                a.done_arg7();
                emit_epilogue();
              }
            });
          }
          break;
        }
        case 70: { // RETURN
          int nr_known = (B > 0) ? (int)(B - 1) : ((kv_top_reg >= (int)A) ? (kv_top_reg - (int)A) : -1);
          kv_top_reg = -1;
          if (ctx.ret_dst_reg >= 0) {
            if (nr_known >= 0 && ctx.known_nret >= 0) {
              int m = nr_known < ctx.known_nret ? nr_known : ctx.known_nret;
              for (int k = 0; k < m; k++) { a.mov_rm(R::RAX, R::RBX, reg_disp(A + k)); a.mov_mr(R::RBX, (ctx.ret_dst_reg + k) * 8, R::RAX); }
              for (int k = m; k < ctx.known_nret; k++) a.mov_mr(R::RBX, (ctx.ret_dst_reg + k) * 8, R::R14);
            } else if (nr_known >= 0 && ctx.known_nret < 0) {
              for (int k = 0; k < nr_known; k++) { a.mov_rm(R::RAX, R::RBX, reg_disp(A + k)); a.mov_mr(R::RBX, (ctx.ret_dst_reg + k) * 8, R::RAX); }
              a.lea_rm(R::RCX, R::RBX, (ctx.ret_dst_reg + nr_known) * 8); a.mov_mr(R::RBP, -80, R::RCX);
            } else {
              a.mov_rm(R::RSI, R::RBP, -80); a.lea_rm(R::RDX, R::RBX, reg_disp(A)); a.sub_rr(R::RSI, R::RDX); a.sar_ri(R::RSI, 3);
              if (ctx.known_nret >= 0) {
                a.mov_ri32(R::RCX, ctx.known_nret);
                a.mov_rr(R::R8, R::RSI); a.cmp_rr(R::R8, R::RCX); size_t le1 = a.jcc_ph(CC::CC_LE); a.mov_rr(R::R8, R::RCX); a.patch_here(le1);
                a.mov_ri32(R::RDX, 0); a.cmp_rr(R::RDX, R::R8); size_t sk1 = a.jcc_ph(CC::CC_GE);
                size_t lp1 = a.pos; a.mov_rm_sib(R::RAX, R::RBX, R::RDX, 3, reg_disp(A)); a.mov_mr_sib(R::RBX, R::RDX, 3, ctx.ret_dst_reg * 8, R::RAX);
                a.add_ri(R::RDX, 1); a.cmp_rr(R::RDX, R::R8); size_t bk1 = a.jcc_ph(CC::CC_L); a.patch(bk1, lp1); a.patch_here(sk1);
                a.cmp_rr(R::RDX, R::RCX); size_t sk2 = a.jcc_ph(CC::CC_GE);
                size_t lp2 = a.pos; a.mov_mr_sib(R::RBX, R::RDX, 3, ctx.ret_dst_reg * 8, R::R14);
                a.add_ri(R::RDX, 1); a.cmp_rr(R::RDX, R::RCX); size_t bk2 = a.jcc_ph(CC::CC_L); a.patch(bk2, lp2); a.patch_here(sk2);
              } else {
                a.mov_ri32(R::RDX, 0); a.cmp_rr(R::RDX, R::RSI); size_t sk1 = a.jcc_ph(CC::CC_GE);
                size_t lp1 = a.pos; a.mov_rm_sib(R::RAX, R::RBX, R::RDX, 3, reg_disp(A)); a.mov_mr_sib(R::RBX, R::RDX, 3, ctx.ret_dst_reg * 8, R::RAX);
                a.add_ri(R::RDX, 1); a.cmp_rr(R::RDX, R::RSI); size_t bk1 = a.jcc_ph(CC::CC_L); a.patch(bk1, lp1); a.patch_here(sk1);
                a.lea_sib8(R::RCX, R::RBX, R::RSI, ctx.ret_dst_reg * 8); a.mov_mr(R::RBP, -80, R::RCX);
              }
            }
            cur_ret->phs.push_back(a.jmp_ph());
            break;
          }
          emit_close_upvs(false, cp, (int32_t)i, inl_pidx, true, false);
          if (nr_known >= 0) a.mov_ri32(R::RSI, nr_known);
          else { a.mov_rm(R::RSI, R::RBP, -80); a.lea_rm(R::RDX, R::RBX, reg_disp(A)); a.sub_rr(R::RSI, R::RDX); a.sar_ri(R::RSI, 3); }
          a.mov_rm(R::R11, R::RBP, -96);
          a.mov_rm(R::RCX, R::RBP, -48);
          a.cmp_ri(R::RCX, 0); size_t is_multi = a.jcc_ph(CC::CC_L);
          a.mov_rr(R::R8, R::RSI); a.cmp_rr(R::R8, R::RCX); size_t le1 = a.jcc_ph(CC::CC_LE); a.mov_rr(R::R8, R::RCX); a.patch_here(le1);
          a.mov_ri32(R::RDX, 0); a.cmp_rr(R::RDX, R::R8); size_t skip_c1 = a.jcc_ph(CC::CC_GE);
          size_t lp_c1 = a.pos; a.mov_rm_sib(R::RAX, R::RBX, R::RDX, 3, reg_disp(A)); a.mov_mr_sib(R::R11, R::RDX, 3, 0, R::RAX);
          a.add_ri(R::RDX, 1); a.cmp_rr(R::RDX, R::R8); size_t bk_c1 = a.jcc_ph(CC::CC_L); a.patch(bk_c1, lp_c1); a.patch_here(skip_c1);
          a.cmp_rr(R::RDX, R::RCX); size_t skip_n1 = a.jcc_ph(CC::CC_GE);
          size_t lp_n1 = a.pos; a.mov_mr_sib(R::R11, R::RDX, 3, 0, R::R14);
          a.add_ri(R::RDX, 1); a.cmp_rr(R::RDX, R::RCX); size_t bk_n1 = a.jcc_ph(CC::CC_L); a.patch(bk_n1, lp_n1); a.patch_here(skip_n1);
          a.mov_rr(R::RAX, R::RCX); emit_epilogue();
          a.patch_here(is_multi);
          a.mov_ri32(R::RDX, 0); a.cmp_rr(R::RDX, R::RSI); size_t skip_cm = a.jcc_ph(CC::CC_GE);
          size_t lp_cm = a.pos; a.mov_rm_sib(R::RAX, R::RBX, R::RDX, 3, reg_disp(A)); a.mov_mr_sib(R::R11, R::RDX, 3, 0, R::RAX);
          a.add_ri(R::RDX, 1); a.cmp_rr(R::RDX, R::RSI); size_t bk_cm = a.jcc_ph(CC::CC_L); a.patch(bk_cm, lp_cm); a.patch_here(skip_cm);
          a.mov_rr(R::RAX, R::RSI); emit_epilogue();
          break;
        }
        case 71: { // RETURN0
          if (ctx.ret_dst_reg >= 0) {
            for (int k = 0; k < ctx.known_nret; k++) a.mov_mr(R::RBX, (ctx.ret_dst_reg + k) * 8, R::R14);
            if (ctx.known_nret < 0) { a.lea_rm(R::RCX, R::RBX, ctx.ret_dst_reg * 8); a.mov_mr(R::RBP, -80, R::RCX); }
            cur_ret->phs.push_back(a.jmp_ph());
            break;
          }
          emit_close_upvs(false, cp, (int32_t)i, inl_pidx, true, false);
          a.mov_rm(R::RCX, R::RBP, -48); a.cmp_ri(R::RCX, 0); size_t is_m = a.jcc_ph(CC::CC_LE);
          a.mov_rm(R::R11, R::RBP, -96);
          a.mov_ri32(R::RDX, 0);
          size_t lp = a.pos; a.mov_mr_sib(R::R11, R::RDX, 3, 0, R::R14); a.add_ri(R::RDX, 1); a.cmp_rr(R::RDX, R::RCX);
          size_t bk = a.jcc_ph(CC::CC_L); a.patch(bk, lp);
          a.mov_rr(R::RAX, R::RCX); size_t d1 = a.jmp_ph();
          a.patch_here(is_m); a.mov_ri32(R::RAX, 0); a.patch_here(d1); emit_epilogue();
          break;
        }
        case 72: { // RETURN1
          if (ctx.ret_dst_reg >= 0) {
            if (ctx.known_nret != 0) {
              a.mov_rm(R::RAX, R::RBX, reg_disp(A));
              a.mov_mr(R::RBX, ctx.ret_dst_reg * 8, R::RAX);
              for (int k = 1; k < ctx.known_nret; k++) a.mov_mr(R::RBX, (ctx.ret_dst_reg + k) * 8, R::R14);
            }
            if (ctx.known_nret < 0) { a.lea_rm(R::RCX, R::RBX, (ctx.ret_dst_reg + 1) * 8); a.mov_mr(R::RBP, -80, R::RCX); }
            cur_ret->phs.push_back(a.jmp_ph());
            break;
          }
          a.mov_rm(R::R8, R::RBX, reg_disp(A));
          emit_close_upvs(false, cp, (int32_t)i, inl_pidx, true, true);
          a.mov_rm(R::RCX, R::RBP, -48); a.cmp_ri(R::RCX, 0); size_t is_0 = a.jcc_ph(CC::CC_E);
          a.mov_rm(R::R11, R::RBP, -96);
          a.mov_mr(R::R11, 0, R::R8); a.cmp_ri(R::RCX, 1); size_t is_1 = a.jcc_ph(CC::CC_E); size_t is_m = a.jcc_ph(CC::CC_L);
          a.mov_ri32(R::RDX, 1);
          size_t lp = a.pos; a.mov_mr_sib(R::R11, R::RDX, 3, 0, R::R14); a.add_ri(R::RDX, 1); a.cmp_rr(R::RDX, R::RCX);
          size_t bk = a.jcc_ph(CC::CC_L); a.patch(bk, lp);
          a.mov_rr(R::RAX, R::RCX); size_t d1 = a.jmp_ph();
          a.patch_here(is_1); a.patch_here(is_m); a.mov_ri32(R::RAX, 1); size_t d2 = a.jmp_ph();
          a.patch_here(is_0); a.mov_ri32(R::RAX, 0);
          a.patch_here(d1); a.patch_here(d2); emit_epilogue();
          break;
        }
        case 73: { // FORLOOP
          uint32_t target = (i + 1) - JGBx(inst);
          if (!cp->from_55) {
            a.mov_rm(R::RCX, R::RBX, reg_disp(A + 2)); // step
            a.mov_rr(R::RDX, R::RCX); a.shr_ri(R::RDX, 48); a.cmp32_ri(R::RDX, 0xFFF9);
            size_t is_slow_l = a.jcc_ph(CC::CC_NE);
            a.mov_rm(R::RAX, R::RBX, reg_disp(A + 1)); // cnt
            a.mov_rr(R::RDX, R::RAX); a.shr_ri(R::RDX, 48); a.cmp32_ri(R::RDX, 0xFFF9);
            size_t is_slow_l2 = a.jcc_ph(CC::CC_NE);
            a.mov_rm(R::R10, R::RBX, reg_disp(A));     // idx
            a.mov_rr(R::RDX, R::R10); a.shr_ri(R::RDX, 48); a.cmp32_ri(R::RDX, 0xFFF9);
            size_t is_slow_l3 = a.jcc_ph(CC::CC_NE);
            a.shl_ri(R::RAX, 16); a.sar_ri(R::RAX, 16);
            a.cmp_ri(R::RAX, 0); size_t done_i = a.jcc_ph(CC::CC_LE);
            a.shl_ri(R::RCX, 16); a.sar_ri(R::RCX, 16);
            a.shl_ri(R::R10, 16); a.sar_ri(R::R10, 16);
            a.add_rr(R::R10, R::RCX);
            a.mov_rr(R::RDX, R::R10); a.sar_ri(R::RDX, 47); a.add_ri(R::RDX, 1); a.cmp_ri(R::RDX, 1);
            size_t is_slow_ovf = a.jcc_ph(CC::CC_A);
            a.sub_ri(R::RAX, 1);
            a.mov_ri64(R::R9, TAG_INT);
            a.and_rr(R::RAX, R::R15); a.or_rr(R::RAX, R::R9); a.mov_mr(R::RBX, reg_disp(A + 1), R::RAX);
            a.and_rr(R::R10, R::R15); a.or_rr(R::R10, R::R9);
            a.mov_mr(R::RBX, reg_disp(A), R::R10);
            a.mov_mr(R::RBX, reg_disp(A + 3), R::R10);
            emit_jit_safepoint();
            fixups.push_back({a.jmp_ph(), target});
            a.patch_here(done_i);
            size_t resume = a.pos;
            add_cold({is_slow_l, is_slow_l2, is_slow_l3, is_slow_ovf}, resume, [&, ro, A, target, pc_off_ptr]() {
              a.mov_rr(R::RDI, R::R12); a.lea_rm(R::RSI, R::RBX, ro * 8); a.mov_ri32(R::RDX, A);
              a.call_fn(jit_forloop_54_slow); a.test_rr(R::RAX, R::RAX);
              a.jcc_to(CC::CC_NE, (*pc_off_ptr)[target]);
            });
          } else {
            a.mov_rm(R::RCX, R::RBX, reg_disp(A + 1)); // step
            a.mov_rr(R::RDX, R::RCX); a.shr_ri(R::RDX, 48); a.cmp32_ri(R::RDX, 0xFFF9);
            size_t is_slow_l = a.jcc_ph(CC::CC_NE);
            a.mov_rm(R::RAX, R::RBX, reg_disp(A));     // cnt
            a.mov_rr(R::RDX, R::RAX); a.shr_ri(R::RDX, 48); a.cmp32_ri(R::RDX, 0xFFF9);
            size_t is_slow_l2 = a.jcc_ph(CC::CC_NE);
            a.mov_rm(R::R10, R::RBX, reg_disp(A + 2)); // idx
            a.mov_rr(R::RDX, R::R10); a.shr_ri(R::RDX, 48); a.cmp32_ri(R::RDX, 0xFFF9);
            size_t is_slow_l3 = a.jcc_ph(CC::CC_NE);
            a.shl_ri(R::RAX, 16); a.sar_ri(R::RAX, 16);
            a.cmp_ri(R::RAX, 0); size_t done_i = a.jcc_ph(CC::CC_LE);
            a.shl_ri(R::RCX, 16); a.sar_ri(R::RCX, 16);
            a.shl_ri(R::R10, 16); a.sar_ri(R::R10, 16);
            a.add_rr(R::R10, R::RCX);
            a.mov_rr(R::RDX, R::R10); a.sar_ri(R::RDX, 47); a.add_ri(R::RDX, 1); a.cmp_ri(R::RDX, 1);
            size_t is_slow_ovf = a.jcc_ph(CC::CC_A);
            a.sub_ri(R::RAX, 1);
            a.mov_ri64(R::R9, TAG_INT);
            a.and_rr(R::RAX, R::R15); a.or_rr(R::RAX, R::R9); a.mov_mr(R::RBX, reg_disp(A), R::RAX);
            a.and_rr(R::R10, R::R15); a.or_rr(R::R10, R::R9);
            a.mov_mr(R::RBX, reg_disp(A + 2), R::R10);
            emit_jit_safepoint();
            fixups.push_back({a.jmp_ph(), target});
            a.patch_here(done_i);
            size_t resume = a.pos;
            add_cold({is_slow_l, is_slow_l2, is_slow_l3, is_slow_ovf}, resume, [&, ro, A, target, pc_off_ptr]() {
              a.mov_rr(R::RDI, R::R12); a.lea_rm(R::RSI, R::RBX, ro * 8); a.mov_ri32(R::RDX, A);
              a.call_fn(jit_forloop_55_slow); a.test_rr(R::RAX, R::RAX);
              a.jcc_to(CC::CC_NE, (*pc_off_ptr)[target]);
            });
          }
          memset(rtype, 0, sizeof(rtype));
          break;
        }
        case 74: { // FORPREP
          uint32_t skip_target = i + 1 + JGBx(inst) + 1;
          a.mov_rm(R::R8, R::RBX, reg_disp(A + 2));
          a.mov_ri64(R::RCX, make_int(1));
          a.cmp_rr(R::R8, R::RCX);
          size_t s1 = a.jcc_ph(CC::CC_NE);
          a.mov_rm(R::RCX, R::RBX, reg_disp(A));
          a.mov_rr(R::RAX, R::RCX); a.shr_ri(R::RAX, 48); a.cmp32_ri(R::RAX, 0xFFF9);
          size_t s2 = a.jcc_ph(CC::CC_NE);
          a.mov_rm(R::RDX, R::RBX, reg_disp(A + 1));
          a.mov_rr(R::RAX, R::RDX); a.shr_ri(R::RAX, 48); a.cmp32_ri(R::RAX, 0xFFF9);
          size_t s3 = a.jcc_ph(CC::CC_NE);
          a.mov_rr(R::R9, R::RCX);
          a.shl_ri(R::RCX, 16); a.sar_ri(R::RCX, 16);
          a.shl_ri(R::RDX, 16); a.sar_ri(R::RDX, 16);
          a.cmp_rr(R::RCX, R::RDX);
          fixups.push_back({a.jcc_ph(CC::CC_G), skip_target});
          a.sub_rr(R::RDX, R::RCX);
          a.mov_rr(R::RAX, R::RDX); a.shr_ri(R::RAX, 47); a.test_rr(R::RAX, R::RAX);
          size_t s4 = a.jcc_ph(CC::CC_NE);
          a.mov_ri64(R::RAX, TAG_INT); a.or_rr(R::RDX, R::RAX);
          if (!cp->from_55) {
            a.mov_mr(R::RBX, reg_disp(A + 1), R::RDX);
            a.mov_mr(R::RBX, reg_disp(A + 3), R::R9);
          } else {
            a.mov_mr(R::RBX, reg_disp(A), R::RDX);
            a.mov_mr(R::RBX, reg_disp(A + 1), R::R8);
            a.mov_mr(R::RBX, reg_disp(A + 2), R::R9);
          }
          size_t resume = a.pos;
          uint32_t spc = i;
          add_cold({s1, s2, s3, s4}, resume, [&, ro, A, spc, skip_target, cp, inl_pidx, cur_err, pc_off_ptr]() {
            a.mov_rr(R::RDI, R::R12); a.lea_rm(R::RSI, R::RBX, ro * 8); a.mov_ri32(R::RDX, A);
            a.call_fn(cp->from_55 ? jit_forprep : jit_forprep_54);
            jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc, inl_pidx, false});
            emit_check_err_pool(cur_err);
            a.test_rr(R::RAX, R::RAX);
            a.jcc_to(CC::CC_NE, (*pc_off_ptr)[skip_target]);
          });
          memset(rtype, 0, sizeof(rtype));
          break;
        }
        case 75: { // TFORPREP
          uint32_t target = i + 1 + JGBx(inst);
          int32_t tbc_disp;
          if (!cp->from_55) {
            a.mov_rm(R::RCX, R::RBX, reg_disp(A + 3));
            tbc_disp = reg_disp(A + 3);
          } else {
            a.mov_rm(R::RAX, R::RBX, reg_disp(A + 2));
            a.mov_rm(R::RCX, R::RBX, reg_disp(A + 3));
            a.mov_mr(R::RBX, reg_disp(A + 2), R::RCX);
            a.mov_mr(R::RBX, reg_disp(A + 3), R::RAX);
            tbc_disp = reg_disp(A + 2);
          }
          a.sub_rr(R::RCX, R::R14); a.cmp_ri(R::RCX, 1);
          size_t has_tbc = a.jcc_ph(CC::CC_A);
          fixups.push_back({a.jmp_ph(), target});
          uint32_t spc = i;
          add_cold({has_tbc}, 0, [&, tbc_disp, spc, target, cp, inl_pidx, cur_err, pc_off_ptr]() {
            emit_sync_top();
            a.mov_rr(R::RDI, R::R12); a.lea_rm(R::RSI, R::RBX, tbc_disp);
            a.call_fn(jit_tbc);
            jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc, inl_pidx, false});
            emit_check_err_pool(cur_err);
            a.jmp_to((*pc_off_ptr)[target]);
          });
          memset(rtype, 0, sizeof(rtype));
          break;
        }
        case 76: { // TFORCALL
          uint32_t ctrl_off = cp->from_55 ? (A + 3) : (A + 2);
          uint32_t res_off  = cp->from_55 ? (A + 3) : (A + 4);
          a.mov_rm(R::RAX, R::RBX, reg_disp(A));
          a.mov_ri64(R::RCX, make_cfn(NF_IPAIRS_ITER)); a.cmp_rr(R::RAX, R::RCX);
          size_t s1 = a.jcc_ph(CC::CC_NE);
          a.mov_rm(R::RAX, R::RBX, reg_disp(A + 1));
          a.mov_rr(R::RCX, R::RAX); a.shr_ri(R::RCX, 48); a.cmp32_ri(R::RCX, 0xFFFB);
          size_t s2 = a.jcc_ph(CC::CC_NE);
          a.and_rr(R::RAX, R::R15);
          a.cmp_mi0(R::RAX, (int32_t)offsetof(Tab, mt));
          size_t s_mt = a.jcc_ph(CC::CC_NE);
          a.mov_rm(R::RCX, R::RBX, reg_disp(ctrl_off));
          a.mov_rr(R::RDX, R::RCX); a.shr_ri(R::RDX, 48); a.cmp32_ri(R::RDX, 0xFFF9);
          size_t s_ci = a.jcc_ph(CC::CC_NE);
          a.shl_ri(R::RCX, 16); a.sar_ri(R::RCX, 16);
          a.mov32_rm(R::RDX, R::RAX, (int32_t)offsetof(Tab, acap)); a.cmp_rr(R::RCX, R::RDX);
          size_t ge_acap = a.jcc_ph(CC::CC_AE);
          a.mov_rm(R::RDX, R::RAX, (int32_t)offsetof(Tab, arr));
          a.mov_rm_sib(R::R8, R::RDX, R::RCX, 3, 0);
          a.cmp_rr(R::R8, R::R14); size_t is_end = a.jcc_ph(CC::CC_E);
          a.add_ri(R::RCX, 1);
          a.and_rr(R::RCX, R::R15);
          a.mov_ri64(R::RDX, TAG_INT); a.or_rr(R::RCX, R::RDX);
          a.mov_mr(R::RBX, reg_disp(res_off), R::RCX);
          if (C > 1) a.mov_mr(R::RBX, reg_disp(res_off + 1), R::R8);
          for (uint32_t k = 2; k < C; k++) a.mov_mr(R::RBX, reg_disp(res_off + k), R::R14);
          size_t d1 = a.jmp_ph();
          a.patch_here(ge_acap);
          a.cmp32_mi(R::RAX, (int32_t)offsetof(Tab, hcount), 0);
          size_t s3 = a.jcc_ph(CC::CC_NE);
          a.patch_here(is_end);
          for (uint32_t k = 0; k < C; k++) a.mov_mr(R::RBX, reg_disp(res_off + k), R::R14);
          a.patch_here(d1);
          size_t resume = a.pos;
          uint32_t spc = i;
          PatchPool* slow_tfor = &patch_pools.emplace_back();
          slow_tfor->phs.push_back(s1);
          slow_tfor->phs.push_back(s2);
          slow_tfor->phs.push_back(s_ci);
          slow_tfor->phs.push_back(s3);
          add_cold({s_mt}, resume, [&, ctrl_off, res_off, C, slow_tfor, resume]() {
            a.cmp_mi0(R::RAX, (int32_t)offsetof(Tab, host_ptr));
            slow_tfor->phs.push_back(a.jcc_ph(CC::CC_E));
            a.mov_rm(R::RCX, R::RBX, reg_disp(ctrl_off));
            a.mov_rr(R::RDX, R::RCX); a.shr_ri(R::RDX, 48); a.cmp32_ri(R::RDX, 0xFFF9);
            slow_tfor->phs.push_back(a.jcc_ph(CC::CC_NE));
            a.shl_ri(R::RCX, 16); a.sar_ri(R::RCX, 16);
            a.mov_rr(R::RDI, R::R12); a.mov_rr(R::RSI, R::RAX); a.mov_rr(R::RDX, R::RCX);
            a.lea_rm(R::RCX, R::RBX, reg_disp(res_off)); a.mov_ri32(R::R8, C);
            a.call_fn(jit_ipairs_host);
            a.test_rr(R::RAX, R::RAX);
            slow_tfor->phs.push_back(a.jcc_ph(CC::CC_E));
          });
          add_cold({}, resume, [&, slow_tfor, ro, A, C, spc, cp, inl_pidx, cur_err]() {
            slow_tfor->target_pos = a.pos;
            emit_sync_top();
            a.mov_rr(R::RDI, R::R12); a.lea_rm(R::RSI, R::RBX, ro * 8); a.mov_ri32(R::RDX, A); a.mov_ri32(R::RCX, C);
            a.call_fn(cp->from_55 ? jit_tforcall : jit_tforcall_54);
            jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc, inl_pidx, false});
            emit_check_err_pool(cur_err);
          });
          memset(rtype, 0, sizeof(rtype));
          break;
        }
        case 77: { // TFORLOOP
          uint32_t target = (i + 1) - JGBx(inst);
          if (!cp->from_55) {
            a.mov_rm(R::RAX, R::RBX, reg_disp(A + 4));
            a.cmp_rr(R::RAX, R::R14);
            size_t done_t = a.jcc_ph(CC::CC_E);
            a.mov_mr(R::RBX, reg_disp(A + 2), R::RAX);
            emit_jit_safepoint();
            fixups.push_back({a.jmp_ph(), target});
            a.patch_here(done_t);
          } else {
            a.mov_rm(R::RAX, R::RBX, reg_disp(A + 3));
            a.cmp_rr(R::RAX, R::R14);
            size_t done_t55 = a.jcc_ph(CC::CC_E);
            emit_jit_safepoint();
            fixups.push_back({a.jmp_ph(), target});
            a.patch_here(done_t55);
          }
          break;
        }
        case 78: { // SETLIST (Lua 5.4.3 iABC)
          uint32_t n = B;
          uint32_t last = C;
          if (Kbit) { last += (code[i + 1] >> 7) * 256u; pc_off[++i] = a.pos; }
          a.mov_rr(R::RDI, R::R12); a.lea_rm(R::RSI, R::RBX, ro * 8); a.mov_ri32(R::RDX, A);
          a.mov_ri32(R::RCX, n); a.mov_ri32(R::R8, last); a.mov_rm(R::R9, R::RBP, -80);
          a.call_fn(jit_setlist);
          emit_restore_top();
          break;
        }
        case 79: { // CLOSURE (generalized Tier-2 fusion: pcall + inlined wrappers + TAILCALL + inlined callees!)
          Proto* chp = cp->protos[JGBx(inst)];
          JitUpvBind ubinds[64] = {};
          bool ubinds_ok = (chp->nup <= 64);
          if (ubinds_ok) {
            for (uint32_t u = 0; u < chp->nup; u++) {
              if (chp->updescs[u].instack) {
                ubinds[u] = {2, (uint32_t)(ro + chp->updescs[u].idx), nullptr};
              } else {
                uint32_t pidx_u = chp->updescs[u].idx;
                if (ctx.has_upv_bind) ubinds[u] = ctx.upv_bind[pidx_u];
                else if (ctx.exact_cl) ubinds[u] = {1, 0, ctx.exact_cl->upvs[pidx_u]};
                else ubinds[u] = {0, pidx_u, nullptr};
              }
            }
          }
          if (tier2 && ubinds_ok && can_inline_proto(chp, *ctx.inline_stack, ctx.depth, inline_budget, false, true)) {
            // Look ahead 0..7 harmless arg-setup ops for a CALL/TAILCALL consuming R(A)!
            uint32_t j = i + 1;
            bool ok_scan = true;
            while (j < ncode && j <= i + 8 && !is_target[j]) {
              uint32_t ji = code[j], jop = JOP(ji);
              if (jop == 68 || jop == 69) break;
              uint32_t ja = JGA(ji), jb = JGB(ji), jc = JGC(ji);
              if (ja == A) { ok_scan = false; break; }
              if (jop == 0 || jop == 13 || jop == 14) { if (jb == A) { ok_scan = false; break; } j++; continue; }
              if (jop == 12) { if (jb == A || jc == A) { ok_scan = false; break; } j++; continue; }
              if (jop == 1 || jop == 2 || jop == 3 || jop == 5 || jop == 7 || jop == 9 || jop == 11) { j++; continue; }
              if (jop == 4) { j += 2; continue; }
              if (jop == 8) { if (A >= ja && A <= ja + jb) { ok_scan = false; break; } j++; continue; }
              ok_scan = false; break;
            }
            if (ok_scan && j < ncode && !is_target[j] && (JOP(code[j]) == 68 || JOP(code[j]) == 69)) {
              uint32_t ci = code[j], cop = JOP(ci);
              uint32_t cA = JGA(ci), cB = JGB(ci), cC = JGC(ci);
              int cca = (cB > 0) ? (int)(cB - 1) : -1;
              int ccr = (cop == 69) ? ctx.known_nret : ((int)cC - 1);
              IC* csic = &ctx.site_ics[j];
              bool dead_after = (cop == 69) || (ccr < 0 || (int)A < (int)cA + ccr) || is_reg_dead_after(code, ncode, j + 1, A);
              if (cca >= 1 && A >= cA + 1 && A <= cA + (uint32_t)cca && dead_after) {
                uint32_t arg_idx = A - (cA + 1);
                Val cspec = (csic->fb_fn > 1) ? csic->fb_fn : ((hints[cA] > 1 && (is_cfn(hints[cA]) || is_clos(hints[cA]))) ? hints[cA] : 0);
                bool can_defer = false;
                if (arg_idx == 0 && cspec == make_cfn(NF_PCALL)) {
                  can_defer = true;
                } else if (is_clos(cspec) && cca <= 16) {
                  Clos* tcl = as_clos(cspec);
                  if (can_inline_proto(tcl->p, *ctx.inline_stack, ctx.depth, inline_budget, true, true) &&
                      param_only_called_or_pcalled(tcl->p, arg_idx)) {
                    can_defer = true;
                  }
                }
                if (can_defer) {
                  deferred[A].chp = chp;
                  for (uint32_t u = 0; u < chp->nup; u++) deferred[A].ubinds[u] = ubinds[u];
                  a.mov_mr(R::RBX, reg_disp(A), R::R14);
                  hints[A] = 0; rtype[A] = RT_UNK;
                  break;
                }
              }
            }
          }
          if (ctx.has_upv_bind) {
            auto tmp_dc = std::make_unique<DeferredClos>(); tmp_dc->chp = chp;
            for (uint32_t u = 0; u < chp->nup && u < 64; u++) tmp_dc->ubinds[u] = ubinds[u];
            emit_materialize_def(*tmp_dc, reg_disp(A));
          } else {
            a.mov_rr(R::RDI, R::R12); a.mov_ri64(R::RSI, (uint64_t)(uintptr_t)chp);
            a.lea_rm(R::RDX, R::RBX, ro * 8);
            if (ctx.exact_cl) a.mov_ri64(R::RCX, (uint64_t)(uintptr_t)ctx.exact_cl->upvs);
            else a.mov_rr(R::RCX, R::R13);
            a.call_fn(jit_closure);
            a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          }
          hints[A] = 0; deferred[A].chp = nullptr; rtype[A] = RT_UNK;
          break;
        }
        case 80: { // VARARG
          memset(rtype, 0, sizeof(rtype));
          if (ctx.varg_base_reg >= 0) {
            int nv = ctx.known_nvararg;
            int want = (int)C - 1;
            int cnt = (want < 0) ? nv : (nv < want ? nv : want);
            for (int k = 0; k < cnt; k++) {
              a.mov_rm(R::RAX, R::RBX, (ctx.varg_base_reg + k) * 8);
              a.mov_mr(R::RBX, reg_disp(A + k), R::RAX);
              if (A + k < 256) { hints[A + k] = (ctx.varg_hints && k < 16) ? ctx.varg_hints[k] : 0; deferred[A + k].chp = nullptr; }
            }
            for (int k = cnt; k < want; k++) {
              a.mov_mr(R::RBX, reg_disp(A + k), R::R14);
              if (A + k < 256) { hints[A + k] = 0; deferred[A + k].chp = nullptr; }
            }
            if (want < 0) {
              kv_top_reg = (int)A + nv;
              if ((uint32_t)(ro + kv_top_reg) > total_maxstack) total_maxstack = (uint32_t)(ro + kv_top_reg);
            }
          } else if (C == 0) {
            a.mov_rm(R::RAX, R::RBP, -72);
            a.test_rr(R::RAX, R::RAX);
            size_t has_va = a.jcc_ph(CC::CC_NE);
            a.lea_rm(R::RAX, R::RBX, reg_disp(A));
            a.mov_mr(R::RBP, -80, R::RAX);
            size_t va_res = a.pos;
            uint32_t spc = i;
            add_cold({has_va}, va_res, [&, ro, A, spc, cp, inl_pidx, cur_err]() {
              a.mov_rr(R::RDI, R::R12); a.lea_rm(R::RSI, R::RBX, ro * 8); a.mov_ri32(R::RDX, A);
              a.mov_ri32(R::RCX, 0); a.mov_rm(R::R8, R::RBP, -64); a.mov_rr(R::R9, R::RAX);
              a.call_fn(jit_vararg);
              jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc, inl_pidx, false});
              emit_check_err_pool(cur_err);
              a.mov_mr(R::RBP, -80, R::RAX);
            });
          } else {
            a.mov_rr(R::RDI, R::R12); a.lea_rm(R::RSI, R::RBX, ro * 8); a.mov_ri32(R::RDX, A);
            a.mov_ri32(R::RCX, C); a.mov_rm(R::R8, R::RBP, -64); a.mov_rm(R::R9, R::RBP, -72);
            call_site(jit_vararg, i); emit_check_err();
          }
          break;
        }
        case 81: case 82: break;
        case 83:
          a.mov_rr(R::RDI, R::R12); a.mov_rm(R::RSI, R::RBX, reg_disp(C));
          a.mov_rm(R::RDX, R::RBP, -64); a.mov_rm(R::RCX, R::RBP, -72);
          a.call_fn(jit_getvarg);
          a.mov_mr(R::RBX, reg_disp(A), R::RAX);
          hints[A] = 0; deferred[A].chp = nullptr; rtype[A] = RT_UNK;
          break;
        case 84: {
          a.mov_rm(R::RAX, R::RBX, reg_disp(A)); a.cmp_rr(R::RAX, R::R14);
          size_t bad = a.jcc_ph(CC::CC_NE);
          uint32_t spc = i;
          add_cold({bad}, 0, [&, spc, cp, inl_pidx, cur_err]() {
            a.mov_rr(R::RDI, R::R12);
            a.call_fn(jit_errnnil);
            jit_sites.push_back({(uintptr_t)(jit_mem + a.pos), cp, (int32_t)spc, inl_pidx, false});
            cur_err->phs.push_back(a.jmp_ph());
          });
          break;
        }
        default: break;
      }
    }
    pc_off[ncode] = a.pos;
    for (auto& fx : fixups) a.patch(fx.ph, pc_off[fx.target_pc]);
  };

  std::vector<Proto*> inline_stack = {p};
  auto root_ctx = std::make_unique<InlineCtx>(InlineCtx{p, nullptr, hint_cl, p->ic, 0, -1, -2, -1, -1, 0, root_err_pool, nullptr, &inline_stack, nullptr, 0, nullptr, -1, false, {}, nullptr, 0});
  emit_body(emit_body, *root_ctx);

  // Error exit block
  size_t err_pos = a.pos;
  root_err_pool->target_pos = err_pos;
  emit_close_upvs(true);
  a.mov_ri32(R::RAX, 0);
  emit_epilogue();

  // Emit all out-of-line cold slow-path stubs (keeps hot code 4x-6x smaller in L1i/L2/iTLB!)
  for (auto& st : cold_stubs) {
    for (size_t e : st.entries) a.patch_here(e);
    st.emit();
    if (st.resume_pos != 0) a.jmp_to(st.resume_pos);
  }
  for (auto& pool : patch_pools) {
    for (size_t ph : pool.phs) a.patch(ph, pool.target_pos);
  }

  // Cold tail-jump stubs (preserve exact ABI & return address!)
  #ifdef _WIN32
  size_t win_fb_start = a.pos;
  #endif
  a.patch_here(fb_exec_j);
  #ifndef _WIN32
  a.mov_ri64(R::RAX, (uint64_t)(uintptr_t)jit_fallback_exec);
  a.jmp_r(R::RAX);
  #else
  a.push_r(R::RBP); a.sub_ri(R::RSP, 64);
  a.call_fn(jit_fallback_exec);
  a.add_ri(R::RSP, 64); a.pop_r(R::RBP); a.ret();
  size_t win_ovf_start = a.pos;
  #endif
  a.patch_here(ovf_j);
  #ifndef _WIN32
  a.mov_ri64(R::RAX, (uint64_t)(uintptr_t)jit_stack_ovf_tail);
  a.jmp_r(R::RAX);
  #else
  a.push_r(R::RBP); a.sub_ri(R::RSP, 64);
  a.call_fn(jit_stack_ovf_tail);
  a.add_ri(R::RSP, 64); a.pop_r(R::RBP); a.ret();
  #endif

  for (size_t mph : maxstack_phs) a.patch_imm32(mph, (int32_t)(total_maxstack * 8));

  // Maintain strict ret_ip ordering for find_jit_site() binary search
  if (jit_sites.size() > jit_sites_start + 1) {
    std::sort(jit_sites.begin() + jit_sites_start, jit_sites.end(),
              [](const JitSite& x, const JitSite& y) { return x.ret_ip < y.ret_ip; });
  }

  #ifdef _WIN32
  {
    auto& rfs = jit_rfs.emplace_back();
    rfs[0] = {(DWORD)(entry - jit_mem), (DWORD)win_frame_start, 0};   // UW_LEAF
    rfs[1] = {(DWORD)win_frame_start,   (DWORD)win_fb_start,    32};  // UW_JIT_BODY
    rfs[2] = {(DWORD)win_fb_start,      (DWORD)win_ovf_start,   24};  // UW_TAIL_STUB
    rfs[3] = {(DWORD)win_ovf_start,     (DWORD)a.pos,           24};  // UW_TAIL_STUB
    RtlAddFunctionTable(rfs.data(), 4, (DWORD64)jit_mem);
  }
  #endif

  jit_pos = a.pos;
  #undef JOP
  #undef JGA
  #undef JGK
  #undef JGB
  #undef JGC
  #undef JGBx
  #undef JGsBx
  #undef JGsJ
  #undef JGsC
  #undef JGsB
  return (JitFn)entry;
}

int VM::clos_pin_gc(LS* L) {
  ClosPin* pin = (ClosPin*)lua_touserdata(L, 1);
  if (pin && pin->vm && !pin->vm->closing && pin->cl) {
    if (pin->pure_host_ptr) pin->vm->pure_fn_fast_cache.erase(pin->pure_host_ptr);
    auto it = pin->vm->host_pinned_clos.find(pin->cl);
    if (it != pin->vm->host_pinned_clos.end()) {
      if (--it->second == 0) pin->vm->host_pinned_clos.erase(it);
    }
  }
  return 0;
}

int VM::box_pin_gc(LS* L) {
  BoxPin* pin = (BoxPin*)lua_touserdata(L, 1);
  if (pin && pin->vm && !pin->vm->closing && pin->b) {
    auto it = pin->vm->host_pinned_boxes.find(pin->b);
    if (it != pin->vm->host_pinned_boxes.end()) {
      if (--it->second == 0) pin->vm->host_pinned_boxes.erase(it);
    }
  }
  return 0;
}

int VM::thread_pin_gc(LS* L) {
  ThreadPin* pin = (ThreadPin*)lua_touserdata(L, 1);
  if (pin && pin->vm && !pin->vm->closing && pin->th) {
    if (pin->host_ptr) pin->vm->host_thread_to_vm.erase(pin->host_ptr);
    auto it = pin->vm->host_pinned_threads.find(pin->th);
    if (it != pin->vm->host_pinned_threads.end()) {
      if (--it->second == 0) pin->vm->host_pinned_threads.erase(it);
    }
  }
  return 0;
}

int VM::vm_cfn_trampoline(LS* L) {
  VM* vm = (VM*)lua_touserdata(L, UPV(1));
  NativeId nid = (NativeId)lua_tointegerx(L, UPV(2), 0);
  int nargs = lua_gettop(L);
  Val abuf[16];
  Val* args = nargs <= 16 ? abuf : (Val*)malloc(nargs * sizeof(Val));
  for (int i = 0; i < nargs; i++) args[i] = vm->from_host(L, i + 1);
  size_t rb_save = vm->ret_buf_top;
  Val* rbuf = vm->ret_buf + rb_save;
  if (rb_save + 8192 < VM::RET_BUF_CAP) vm->ret_buf_top = rb_save + 8192;
  vm->depth++;
  vm->err = false; vm->err_val = V_NIL;
  int got = vm->call_native(nid, args, nargs, rbuf, -1, nullptr);
  if (args != abuf) free(args);
  vm->depth--;
  if (vm->err) {
    vm->ret_buf_top = rb_save;
    Val ev = vm->err_val;
    vm->err = false; vm->err_val = V_NIL;
    vm->push_to_host(L, ev);
    return vm->rf.raise_top(L);
  }
  if (!lua_checkstack(L, got + 8)) { vm->ret_buf_top = rb_save; return vm->rf.raise_msg(L, "stack overflow (too many results)"); }
  for (int i = 0; i < got; i++) vm->push_to_host(L, rbuf[i]);
  vm->ret_buf_top = rb_save;
  return got;
}

int VM::vm_box_call_trampoline(LS* L) {
  BoxPin* pin = (BoxPin*)lua_touserdata(L, UPV(1));
  VM* vm = pin->vm;
  Box* b = pin->b;
  int nargs = lua_gettop(L);
  Val abuf[16];
  Val* args = nargs <= 16 ? abuf : (Val*)malloc(nargs * sizeof(Val));
  for (int i = 0; i < nargs; i++) args[i] = vm->from_host(L, i + 1);
  size_t rb_save = vm->ret_buf_top;
  Val* rbuf = vm->ret_buf + rb_save;
  if (rb_save + 8192 < VM::RET_BUF_CAP) vm->ret_buf_top = rb_save + 8192;
  vm->depth++;
  vm->err = false; vm->err_val = V_NIL;
  int got = vm->call_val(make_ptr(TAG_BOX, b), args, nargs, rbuf, -1, nullptr);
  if (args != abuf) free(args);
  vm->depth--;
  if (vm->err) {
    vm->ret_buf_top = rb_save;
    Val ev = vm->err_val;
    vm->err = false; vm->err_val = V_NIL;
    vm->push_to_host(L, ev);
    return vm->rf.raise_top(L);
  }
  if (!lua_checkstack(L, got + 8)) { vm->ret_buf_top = rb_save; return vm->rf.raise_msg(L, "stack overflow (too many results)"); }
  for (int i = 0; i < got; i++) vm->push_to_host(L, rbuf[i]);
  vm->ret_buf_top = rb_save;
  return got;
}

int VM::vm_trampoline(LS* L) {
  ClosPin* pin = (ClosPin*)lua_touserdata(L, UPV(1));
  VM* vm = pin->vm;
  Clos* c = pin->cl;
  int nargs = lua_gettop(L);
  Val abuf[16];
  Val* args = nargs <= 16 ? abuf : (Val*)malloc(nargs * sizeof(Val));
  for (int i = 0; i < nargs; i++) args[i] = vm->from_host(L, i + 1);
  size_t rb_save = vm->ret_buf_top;
  Val* rbuf = vm->ret_buf + rb_save;
  if (rb_save + 8192 < VM::RET_BUF_CAP) vm->ret_buf_top = rb_save + 8192;
  vm->depth++;
  vm->err = false; vm->err_val = V_NIL;
  int got;
  if (c->p->jit_fn) got = vm->call_jit(c, args, nargs, rbuf, -1);
  else if (vm->use_jit && ++c->p->calls == 4 && (c->p->jit_fn = vm->compile_jit(c->p, false, c)))
    got = vm->call_jit(c, args, nargs, rbuf, -1);
  else got = vm->exec_clos(c, args, nargs, rbuf, -1);
  if (args != abuf) free(args);
  vm->depth--;
  if (vm->err) {
    vm->ret_buf_top = rb_save;
    Val ev = vm->err_val;
    vm->err = false; vm->err_val = V_NIL;
    vm->push_to_host(L, ev);
    return vm->rf.raise_top(L);
  }
  if (!lua_checkstack(L, got + 8)) { vm->ret_buf_top = rb_save; return vm->rf.raise_msg(L, "stack overflow (too many results)"); }
  for (int i = 0; i < got; i++) vm->push_to_host(L, rbuf[i]);
  vm->ret_buf_top = rb_save;
  if (vm->depth == 0) {
    if (vm->young_allocs >= vm->young_threshold) vm->gc_minor();
    if (vm->jit_pos >= VM::JIT_CAP - (2ULL << 20)) vm->reset_jit_cache();
  }
  return got;
}

static int dump_writer(LS*, const void* p, size_t sz, void* ud) {
  auto* v = (std::vector<uint8_t>*)ud;
  const uint8_t* b = (const uint8_t*)p;
  v->insert(v->end(), b, b + sz);
  return 0;
}

static int push_vm_chunk_from_host_fn(LS* L, VM* vm, int fn_idx, Val env_val) {
  lua_pushvalue(L, fn_idx);
  std::vector<uint8_t> buf;
  if (lua_dump(L, dump_writer, &buf, 0) != 0) { pop(L, 1); return 0; }
  pop(L, 1);
  Proto* pr = vm->undump(buf.data(), buf.size());
  if (!pr || vm->err) {
    Str* es = vm->val_tostring(vm->err_val);
    vm->err = false; vm->err_val = V_NIL;
    lua_pushnil(L);
    FL_NOGC(L, lua_pushlstring(L, es->data, es->len));
    return -1;
  }
  Clos* cl = vm->alloc_clos(pr);
  vm->init_chunk_upvs(cl, pr, env_val);
  vm->push_to_host(L, make_ptr(TAG_CLOS, cl));
  return 1;
}

} // namespace FastLua
