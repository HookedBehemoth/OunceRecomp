// The twin harness without the game (ounce/tests/tests/twin.rs; hrhost/twin_core.cpp, docs/twin.md): a "game's
// body" and ports, right and wrong, over a protected buffer that stands for guest memory
#include <cstdio>
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>

#include "hos_guest.h"
#include "twin_core.h"

namespace {
struct Context {
    uint64_t x[32];
    uint64_t pad[2];
    uint64_t v[32][2];
    unsigned char rest[0x358 - 0x310];
};
static_assert(offsetof(Context, x) == HOS_CTX_X && offsetof(Context, v) == HOS_CTX_V);

struct Object {
    float a, b;
    unsigned c, d;
    float m[4];
    unsigned char* pPool;   // (+0x20: the shared cases' pool)
};

unsigned char* s_pGuest;     // 64 KiB of "guest memory": the image's data (first 16 KiB), an object, a stack
constexpr uint64_t kImage = 0x4000, kStackTop = 0x10000;
Context s_Context;

Context& Of(GuestContext* p) { return *reinterpret_cast<Context*>(p); }
Object& ObjectOf(GuestContext* p) { return *reinterpret_cast<Object*>(Of(p).x[0]); }
void Push(GuestContext* p) {   // (a frame below SP, as a lifted body makes one)
    unsigned char* sp = reinterpret_cast<unsigned char*>(Of(p).x[31]);
    std::memset(sp - 64, 0xab, 64);
    Of(p).x[31] -= 64;
}

void Game(GuestContext* p) {
    Push(p);
    Object& o = ObjectOf(p);
    o.a = 1.0f, o.b = 2.0f, o.c = 3;
    for (int i = 0; i < 4; i++) o.m[i] = 0.1f * float(i + 1);
    s_pGuest[0x20] = 5;   // a global of the game's
    Of(p).x[0] = 7;
    Of(p).x[5] = 99;      // (a scratch register: not compared)
}
void Right(GuestContext* p) {
    Object& o = ObjectOf(p);
    o.c = 3, o.b = 2.0f, o.a = 1.0f;
    for (int i = 0; i < 4; i++) o.m[i] = 0.1f * float(i + 1);
    s_pGuest[0x20] = 5;
    Of(p).x[0] = 7;
}
void WrongField(GuestContext* p) {
    Object& o = ObjectOf(p);
    Right(p);
    o.c = 4;
}
void WrongResult(GuestContext* p) {
    Right(p);
    Of(p).x[0] = 8;
}
void Rounding(GuestContext* p) {
    Object& o = ObjectOf(p);
    Right(p);
    unsigned bits;
    std::memcpy(&bits, &o.m[2], 4);
    bits += 1;
    std::memcpy(&o.m[2], &bits, 4);
}
void MissedGlobal(GuestContext* p) {
    Right(p);
    s_pGuest[0x20] = 0;
}
void HostField(GuestContext* p) {   // (d: a field libs keeps a host value in)
    Object& o = ObjectOf(p);
    Right(p);
    o.d = 0x1234;
}
// (the GPU: a call stood in for, with a command buffer, a count, a float and a pointer to a local)
constexpr hrhost::twin::Arg kDraw[] = {hrhost::twin::Arg::Ptr, hrhost::twin::Arg::I32, hrhost::twin::Arg::F32, hrhost::twin::Arg::Ptr};
void Draw(GuestContext* p, uint64_t count, float width, uint64_t local) {
    Context& c = Of(p);
    const Context saved = c;
    c.x[0] = reinterpret_cast<uint64_t>(s_pGuest) + kImage + 0x200;
    c.x[1] = count | 0xdead00000000ull;   // (the upper half of a 32-bit argument: not compared)
    std::memcpy(c.v[0], &width, 4);
    c.x[2] = local;
    const uint64_t r = hrhost::twin::StandIn("nvnDraw", kDraw, 4, p);
    c = saved;
    ObjectOf(p).d = unsigned(r >> 8);   // (the stand-in's result: the same on both sides)
}
void GameGpu(GuestContext* p) {
    const uint64_t local = Of(p).x[31] - 32;   // (the guest stack)
    Game(p);
    Of(p).x[0] = reinterpret_cast<uint64_t>(s_pGuest) + kImage + 0x100;
    Draw(p, 3, 1.5f, local);
    Draw(p, 4, 2.0f, local);
    Of(p).x[0] = 7;
}
void PortGpu(GuestContext* p, uint64_t secondCount, bool second) {
    uint64_t local[4] = {};   // (the host stack)
    Right(p);
    Of(p).x[0] = reinterpret_cast<uint64_t>(s_pGuest) + kImage + 0x100;
    Draw(p, 3, 1.5f, reinterpret_cast<uint64_t>(local));
    if (second) Draw(p, secondCount, 2.0f, reinterpret_cast<uint64_t>(local));
    Of(p).x[0] = 7;
}
void GpuRight(GuestContext* p) { PortGpu(p, 4, true); }
void GpuWrongCount(GuestContext* p) { PortGpu(p, 5, true); }
void GpuMissing(GuestContext* p) { PortGpu(p, 4, false); }
void GpuExtra(GuestContext* p) {   // (one call more, between the two: one difference, not a shift of the second)
    uint64_t local[4] = {};
    Right(p);
    Of(p).x[0] = reinterpret_cast<uint64_t>(s_pGuest) + kImage + 0x100;
    Draw(p, 3, 1.5f, reinterpret_cast<uint64_t>(local));
    Draw(p, 7, 1.5f, reinterpret_cast<uint64_t>(local));
    Draw(p, 4, 2.0f, reinterpret_cast<uint64_t>(local));
    Of(p).x[0] = 7;
}
void CallsTheOs(GuestContext* p) {
    Right(p);
    (void)getppid();
}
void Faults(GuestContext* p) {
    *reinterpret_cast<volatile int*>(16) = 1;
}
// (memory freed back to the system, as nn::os::FreeAddressRegion frees a region: the page is written, then unmapped, and
// the host keeps books of it, which a second free must not find)
constexpr uint64_t kFreed = 0xc000;
bool s_Freed;
void Free(GuestContext*) {
    if (s_Freed) return;
    s_pGuest[kFreed] = 9;
    munmap(s_pGuest + kFreed, 0x1000);
    s_Freed = true;
}
// (an argument pointing below the context's SP: a lifted caller's local, its SP not stored at the call)
void GameReadsArg(GuestContext* p) {
    Push(p);
    ObjectOf(p).c = *reinterpret_cast<const unsigned*>(Of(p).x[1]);
    Of(p).x[0] = 7;
}
void PortReadsArg(GuestContext* p) {
    ObjectOf(p).c = *reinterpret_cast<const unsigned*>(Of(p).x[1]);
    Of(p).x[0] = 7;
}
// (an argument on the stack at the call's SP, AAPCS64's stage C: the game's body reads it at its own SP, the port at
// the context's)
void GameReadsStack(GuestContext* p) {
    ObjectOf(p).c = *reinterpret_cast<const unsigned*>(Of(p).x[31] + 8);
    Push(p);
    Of(p).x[0] = 7;
}
void PortReadsStack(GuestContext* p) {
    ObjectOf(p).c = *reinterpret_cast<const unsigned*>(Of(p).x[31] + 8);
    Of(p).x[0] = 7;
}
// (memory shared with the GPU, a pool's Vulkan mapping: the game's body reads a counter back and clears it; the port
// must read what the game's body read, and the parent's memory must stay as it was)
unsigned char* s_pPool;   // (two pages, MAP_SHARED)
void GameReadsBack(GuestContext* p) {
    Push(p);
    ObjectOf(p).c = s_pPool[0x10];
    s_pPool[0x10] = 0;
    Of(p).x[0] = 7;
}
void PortReadsBack(GuestContext* p) {
    ObjectOf(p).c = s_pPool[0x10];
    s_pPool[0x10] = 0;
    Of(p).x[0] = 7;
}
void PortReadsBackWrong(GuestContext* p) {
    PortReadsBack(p);
    s_pPool[0x1008] = 1;
}
void GameFrees(GuestContext* p) {
    Game(p);
    Free(p);
}
void PortFrees(GuestContext* p) {
    Right(p);
    Free(p);
}
void PortKeeps(GuestContext* p) {
    Right(p);
    s_pGuest[kFreed] = 9;
}
}  // namespace

int main() {
    s_pGuest = static_cast<unsigned char*>(mmap(nullptr, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    const uint64_t base = reinterpret_cast<uint64_t>(s_pGuest);
    const hrhost::twin::Range ranges[] = {{base, 0x10000}};
    struct Case {
        const char* pName;
        void (*pPort)(GuestContext*);
        void (*pGame)(GuestContext*) = Game;
    } cases[] = {{"right", Right}, {"wrong_field", WrongField}, {"wrong_result", WrongResult}, {"rounding", Rounding},
                 {"missed_global", MissedGlobal}, {"host_field", HostField}, {"host_field_wrong", WrongField},
                 {"gpu_right", GpuRight, GameGpu}, {"gpu_wrong_count", GpuWrongCount, GameGpu},
                 {"gpu_missing", GpuMissing, GameGpu}, {"gpu_extra", GpuExtra, GameGpu}, {"calls_the_os", CallsTheOs}, {"faults", Faults},
                 {"unmapped_range", Right}, {"frees", PortFrees, GameFrees}, {"frees_not", PortKeeps, GameFrees},
                 {"stale_sp", PortReadsArg, GameReadsArg}, {"stack_args", PortReadsStack, GameReadsStack}, {"shared_right", PortReadsBack, GameReadsBack},
                 {"shared_wrong", PortReadsBackWrong, GameReadsBack}};
    s_pPool = static_cast<unsigned char*>(mmap(nullptr, 0x2000, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0));
    const hrhost::twin::Range pool = {reinterpret_cast<uint64_t>(s_pPool), 0x2000};
    // (unmapped_range: a range of three pages whose middle one was unmapped after the ranges were read)
    unsigned char* pHoley = static_cast<unsigned char*>(mmap(nullptr, 0x3000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    munmap(pHoley + 0x1000, 0x1000);
    const hrhost::twin::Range holey[] = {{base, 0x10000}, {reinterpret_cast<uint64_t>(pHoley), 0x3000}};
    static char out[64 << 10];
    for (const Case& k : cases) {
        std::memset(s_pGuest, 0, 0x10000);
        std::memset(&s_Context, 0, sizeof s_Context);
        s_Context.x[0] = base + kImage + 0x100;   // the object
        s_Context.x[31] = base + kStackTop - 0x100;
        const bool shared = std::strncmp(k.pName, "shared", 6) == 0;
        std::memset(s_pPool, 0, 0x2000);
        s_pPool[0x10] = 42;
        reinterpret_cast<Object*>(s_pGuest + kImage + 0x100)->pPool = s_pPool;
        if (std::strcmp(k.pName, "stale_sp") == 0) {
            s_Context.x[1] = s_Context.x[31] - 32;
            *reinterpret_cast<unsigned*>(s_Context.x[1]) = 42;
        }
        if (std::strcmp(k.pName, "stack_args") == 0) {
            reinterpret_cast<unsigned*>(s_Context.x[31])[0] = 41;
            reinterpret_cast<unsigned*>(s_Context.x[31])[2] = 42;
        }
        hrhost::twin::Call call = {};
        call.pLabel = k.pName;
        call.number = 1;
        call.pContext = reinterpret_cast<GuestContext*>(&s_Context);
        call.contextSize = sizeof s_Context;
        call.pGame = k.pGame;
        call.pPort = k.pPort;
        call.result = {'x', 4};
        call.stackSize = std::strcmp(k.pName, "stack_args") == 0 ? 16 : 0;
        const bool hole = std::strcmp(k.pName, "unmapped_range") == 0;
        call.pRanges = hole ? holey : ranges;
        call.rangeCount = hole ? 2 : 1;
        const hrhost::twin::Range stack = {s_Context.x[31] - 0x1000, 0x1000};
        if (shared) call.pShared = &pool, call.sharedCount = 1;
        call.pSkips = &stack;
        call.skipCount = 1;
        // (host_field*: Object::d is host-side; a wrong c next to it still differs)
        const hrhost::twin::HostField host = {s_Context.x[0] + offsetof(Object, d), 4, "d: the host's"};
        if (std::strncmp(k.pName, "host_field", 10) == 0) call.pHosts = &host, call.hostCount = 1;
        call.imageHost = base;
        call.imageGuest = 0x80000000;
        call.imageSize = kImage;
        const hrhost::twin::Outcome outcome = hrhost::twin::Run(call, out, sizeof out);
        // (the parent's memory is the child's business only: nothing it wrote is here)
        const bool untouched = s_pGuest[0x20] == 0 && reinterpret_cast<Object*>(s_pGuest + kImage + 0x100)->c == 0 &&
                               s_pPool[0x10] == 42 && s_pPool[0x1008] == 0;
        std::printf("== %s %s%s\n%s", k.pName, hrhost::twin::OutcomeName(outcome), untouched ? "" : " (the parent's memory changed)", out);
    }
    return 0;
}
