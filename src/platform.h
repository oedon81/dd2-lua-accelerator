#pragma once
#include <cstdarg>
#include <cstdint>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define BOOST_EXPORT __declspec(dllexport)
static inline int64_t qpc() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
// guarded(fn, arg): runs fn(arg) and returns false if it hit a memory fault (or any exception), like the catch (...)
// around REFramework's own bindings. GCC has no __try, so the exception table is written by hand.
extern "C" int boost_guard(void (*fn)(void*), void* arg);
extern "C" __attribute__((used)) inline long boost_filter(EXCEPTION_POINTERS* e, void*) {
    const DWORD c = e->ExceptionRecord->ExceptionCode;
    return c == EXCEPTION_STACK_OVERFLOW || c == EXCEPTION_BREAKPOINT || c == EXCEPTION_SINGLE_STEP ? EXCEPTION_CONTINUE_SEARCH : EXCEPTION_EXECUTE_HANDLER;
}
asm(R"(
    .text
    .p2align 4
    .globl boost_guard
    .seh_proc boost_guard
boost_guard:
    subq $40, %rsp
    .seh_stackalloc 40
    .seh_endprologue
    movq %rcx, %rax
    movq %rdx, %rcx
.Lboost_try:
    call *%rax
    nop
.Lboost_try_end:
    movl $1, %eax
.Lboost_done:
    addq $40, %rsp
    ret
.Lboost_except:
    xorl %eax, %eax
    jmp .Lboost_done
    .seh_handler __C_specific_handler, @except
    .seh_handlerdata
    .long 1
    .rva .Lboost_try
    .rva .Lboost_try_end
    .rva boost_filter
    .rva .Lboost_except
    .text
    .seh_endproc
)");
static inline bool guarded(void (*fn)(void*), void* arg) { return boost_guard(fn, arg) != 0; }
static inline double qpf() { static double f = 0; if (!f) { LARGE_INTEGER t; QueryPerformanceFrequency(&t); f = (double)t.QuadPart; } return f; }
#else   // only for testing on Linux
#include <time.h>
#define BOOST_EXPORT __attribute__((visibility("default")))
static inline int64_t qpc() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000LL + t.tv_nsec; }
static inline double qpf() { return 1e9; }
#include <setjmp.h>
#include <signal.h>
static thread_local sigjmp_buf* g_guard;
static inline bool guarded(void (*fn)(void*), void* arg) {
    static bool installed = [] { struct sigaction a = {}; a.sa_handler = [](int s) { if (g_guard) siglongjmp(*g_guard, 1); signal(s, SIG_DFL); }; a.sa_flags = SA_NODEFER; sigaction(SIGSEGV, &a, nullptr); return true; }();
    (void)installed;
    sigjmp_buf b; sigjmp_buf* prev = g_guard;
    if (sigsetjmp(b, 0)) { g_guard = prev; return false; }
    g_guard = &b; fn(arg); g_guard = prev; return true;
}
#endif
