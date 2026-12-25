// libs' side of number_line.py: a call of nn::mem::NumberLineAllocator on the memory given over stdin, at the addresses the
// emulator has it at, so that both sides' pointers are the same bytes. Out: the result, the callbacks' calls, the memory.
#include <sys/mman.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "nn/mem/mem_NumberLineAllocator.h"
static u64 g_next, g_left, g_locks; static std::vector<u64> g_frees, g_args;
struct Head { u64 op, a, b, self, next, left, size, base; };
struct Tail { u64 result, next, locks, frees, args; };
static void rd(void* p, size_t n) { auto* c = (char*)p; while (n) { ssize_t r = read(0, c, n); if (r <= 0) _exit(0); c += r; n -= r; } }
static void wr(const void* p, size_t n) { auto* c = (const char*)p; while (n) { ssize_t r = write(1, c, n); if (r <= 0) _exit(1); c += r; n -= r; } }
static Head h;
static void reply(u64 result) {
    Tail t{result, g_next, g_locks, g_frees.size(), g_args.size()}; wr(&t, sizeof t);
    wr(g_frees.data(), g_frees.size() * 8); wr(g_args.data(), g_args.size() * 8); wr((void*)h.base, h.size);
}
namespace engine { void Fatal(const char*) { reply(0xdead); _exit(3); } }
namespace nn::os { void LockMutex(MutexType*) { ++g_locks; } void UnlockMutex(MutexType*) { g_locks += 0x100; } }
void* nn::mem::NumberLineAllocator::CallMalloc(engine::GuestCode c, u64 size, CallbackParam* p) {
    g_args.insert(g_args.end(), {(u64)c, size, (u64)p});
    if (!g_left) return nullptr;
    --g_left; u64 at = (g_next + 15) & ~15ull; g_next = at + size + 0x40; return (void*)at;
}
void nn::mem::NumberLineAllocator::CallFree(engine::GuestCode c, u8* m, CallbackParam* p) { g_frees.insert(g_frees.end(), {(u64)c, (u64)m, (u64)p}); }
int main() {
    using A = nn::mem::NumberLineAllocator;
    void* got = mmap((void*)0x10000000, 0x4000000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (got != (void*)0x10000000) return 2;
    for (;;) {
        rd(&h, sizeof h); rd((void*)h.base, h.size);
        g_next = h.next; g_left = h.left; g_locks = 0; g_frees.clear(); g_args.clear();
        auto* p = (A*)h.self; u64 r = 0; alarm(20);
        switch (h.op) {
        case 0: p->Initialize(engine::GuestCode{0x8379a800}, (A::CallbackParam*)h.a, engine::GuestCode{0x8379a820}, (A::CallbackParam*)h.b, true); break;
        case 1: p->Initialize(engine::GuestCode{0x8379a800}, (A::CallbackParam*)h.a, engine::GuestCode{0x8379a820}, (A::CallbackParam*)h.b, false); break;
        case 2: r = p->AddRange((s32)h.a, (s32)h.b); break;
        case 3: r = (u32)p->GetTotalFreeSize(); break;
        case 4: p->SetAllocationMode((A::AllocationMode)h.a); break;
        }
        alarm(0); reply(r);
    }
}
