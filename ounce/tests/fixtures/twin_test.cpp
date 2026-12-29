// The twin harness without the game (ounce/tests/tests/twin.rs; libs/src/ounce/ounce_TwinCore.cpp, docs/twin.md): a "game's
// body" and ports, right and wrong, over a protected buffer that stands for guest memory
#include <cstdio>
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>

#include "guest/hos_guest.h"
#include "ounce/ounce_TwinCore.h"

namespace {
using ounce::twin::Registers;
using Side = void (*)(Registers*);
/// (a side here is a plain function of the registers: how it is run is the caller's)
void RunSide(uint64_t code, ounce::twin::ResultSpec, Registers& registers) { reinterpret_cast<Side>(code)(&registers); }

struct Object {
    float a, b;
    unsigned c, d;
    float m[4];
    unsigned char* pPool;   // (+0x20: the shared cases' pool)
};

unsigned char* s_pGuest;     // 64 KiB of "guest memory": the image's data (first 16 KiB), an object, a stack
constexpr uint64_t kImage = 0x4000, kStackTop = 0x10000;

Object& ObjectOf(Registers* p) { return *reinterpret_cast<Object*>(p->x[0]); }
void Push(Registers* p) {   // (a frame below SP, as a lifted body makes one)
    unsigned char* sp = reinterpret_cast<unsigned char*>(p->sp);
    std::memset(sp - 64, 0xab, 64);
    p->sp -= 64;
}

void Game(Registers* p) {
    Push(p);
    Object& o = ObjectOf(p);
    o.a = 1.0f, o.b = 2.0f, o.c = 3;
    for (int i = 0; i < 4; i++) o.m[i] = 0.1f * float(i + 1);
    s_pGuest[0x20] = 5;   // a global of the game's
    p->result[0] = 7;
    p->result[1] = 99;   // (no result of the function's: not compared)
}
void Right(Registers* p) {
    Object& o = ObjectOf(p);
    o.c = 3, o.b = 2.0f, o.a = 1.0f;
    for (int i = 0; i < 4; i++) o.m[i] = 0.1f * float(i + 1);
    s_pGuest[0x20] = 5;
    p->result[0] = 7;
}
void WrongField(Registers* p) {
    Object& o = ObjectOf(p);
    Right(p);
    o.c = 4;
}
void WrongResult(Registers* p) {
    Right(p);
    p->result[0] = 8;
}
void Rounding(Registers* p) {
    Object& o = ObjectOf(p);
    Right(p);
    unsigned bits;
    std::memcpy(&bits, &o.m[2], 4);
    bits += 1;
    std::memcpy(&o.m[2], &bits, 4);
}
void MissedGlobal(Registers* p) {
    Right(p);
    s_pGuest[0x20] = 0;
}
void HostField(Registers* p) {   // (d: a field libs keeps a host value in)
    Object& o = ObjectOf(p);
    Right(p);
    o.d = 0x1234;
}
// (the GPU: a side that reaches it fails, before anything it would have done)
void ReachesTheGpu(Registers* p) {
    Right(p);
    ounce::twin::RefuseGpu("nvnDraw");
}
void GameReachesTheGpu(Registers* p) {
    Game(p);
    ounce::twin::RefuseGpu("nvnDraw");
}
void CallsTheOs(Registers* p) {
    Right(p);
    (void)getppid();
}
void Faults(Registers* p) {
    *reinterpret_cast<volatile int*>(16) = 1;
}
// (memory freed back to the system, as nn::os::FreeAddressRegion frees a region: the page is written, then unmapped, and
// the host keeps books of it, which a second free must not find)
constexpr uint64_t kFreed = 0xc000;
bool s_Freed;
void Free(Registers*) {
    if (s_Freed) return;
    s_pGuest[kFreed] = 9;
    munmap(s_pGuest + kFreed, 0x1000);
    s_Freed = true;
}
// (an argument pointing below the call's SP)
void GameReadsArg(Registers* p) {
    Push(p);
    ObjectOf(p).c = *reinterpret_cast<const unsigned*>(p->x[1]);
    p->result[0] = 7;
}
void PortReadsArg(Registers* p) {
    ObjectOf(p).c = *reinterpret_cast<const unsigned*>(p->x[1]);
    p->result[0] = 7;
}
// (an argument on the stack at the call's SP, AAPCS64's stage C: the game's body reads it at its own SP, the port at
// the call's)
void GameReadsStack(Registers* p) {
    ObjectOf(p).c = *reinterpret_cast<const unsigned*>(p->sp + 8);
    Push(p);
    p->result[0] = 7;
}
void PortReadsStack(Registers* p) {
    ObjectOf(p).c = *reinterpret_cast<const unsigned*>(p->sp + 8);
    p->result[0] = 7;
}
// (memory shared with the GPU, a pool's Vulkan mapping: the game's body reads a counter back and clears it; the port
// must read what the game's body read, and the parent's memory must stay as it was)
unsigned char* s_pPool;   // (two pages, MAP_SHARED)
void GameReadsBack(Registers* p) {
    Push(p);
    ObjectOf(p).c = s_pPool[0x10];
    s_pPool[0x10] = 0;
    p->result[0] = 7;
}
void PortReadsBack(Registers* p) {
    ObjectOf(p).c = s_pPool[0x10];
    s_pPool[0x10] = 0;
    p->result[0] = 7;
}
void PortReadsBackWrong(Registers* p) {
    PortReadsBack(p);
    s_pPool[0x1008] = 1;
}
void GameFrees(Registers* p) {
    Game(p);
    Free(p);
}
void PortFrees(Registers* p) {
    Right(p);
    Free(p);
}
void PortKeeps(Registers* p) {
    Right(p);
    s_pGuest[kFreed] = 9;
}
}  // namespace

int main() {
    s_pGuest = static_cast<unsigned char*>(mmap(nullptr, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    const uint64_t base = reinterpret_cast<uint64_t>(s_pGuest);
    const ounce::twin::Range ranges[] = {{base, 0x10000}};
    struct Case {
        const char* pName;
        Side pPort;
        Side pGame = Game;
    } cases[] = {{"right", Right}, {"wrong_field", WrongField}, {"wrong_result", WrongResult}, {"rounding", Rounding},
                 {"missed_global", MissedGlobal}, {"host_field", HostField}, {"host_field_wrong", WrongField},
                 {"gpu_port", ReachesTheGpu}, {"gpu_game", Right, GameReachesTheGpu}, {"calls_the_os", CallsTheOs}, {"faults", Faults},
                 {"unmapped_range", Right}, {"frees", PortFrees, GameFrees}, {"frees_not", PortKeeps, GameFrees},
                 {"stale_sp", PortReadsArg, GameReadsArg}, {"stack_args", PortReadsStack, GameReadsStack}, {"shared_right", PortReadsBack, GameReadsBack},
                 {"shared_wrong", PortReadsBackWrong, GameReadsBack}};
    s_pPool = static_cast<unsigned char*>(mmap(nullptr, 0x2000, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0));
    const ounce::twin::Range pool = {reinterpret_cast<uint64_t>(s_pPool), 0x2000};
    // (unmapped_range: a range of three pages whose middle one was unmapped after the ranges were read)
    unsigned char* pHoley = static_cast<unsigned char*>(mmap(nullptr, 0x3000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    munmap(pHoley + 0x1000, 0x1000);
    const ounce::twin::Range holey[] = {{base, 0x10000}, {reinterpret_cast<uint64_t>(pHoley), 0x3000}};
    static char out[64 << 10];
    for (const Case& k : cases) {
        std::memset(s_pGuest, 0, 0x10000);
        Registers registers = {};
        registers.x[0] = base + kImage + 0x100;   // the object
        registers.sp = base + kStackTop - 0x100;
        const bool shared = std::strncmp(k.pName, "shared", 6) == 0;
        std::memset(s_pPool, 0, 0x2000);
        s_pPool[0x10] = 42;
        reinterpret_cast<Object*>(s_pGuest + kImage + 0x100)->pPool = s_pPool;
        if (std::strcmp(k.pName, "stale_sp") == 0) {
            registers.x[1] = registers.sp - 32;
            *reinterpret_cast<unsigned*>(registers.x[1]) = 42;
        }
        if (std::strcmp(k.pName, "stack_args") == 0) {
            reinterpret_cast<unsigned*>(registers.sp)[0] = 41;
            reinterpret_cast<unsigned*>(registers.sp)[2] = 42;
        }
        ounce::twin::Call call = {};
        call.pLabel = k.pName;
        call.number = 1;
        call.registers = registers;
        call.pRun = RunSide;
        call.game = reinterpret_cast<uint64_t>(k.pGame);
        call.port = reinterpret_cast<uint64_t>(k.pPort);
        call.result = {'x', 4};
        call.stackSize = std::strcmp(k.pName, "stack_args") == 0 ? 16 : 0;
        const bool hole = std::strcmp(k.pName, "unmapped_range") == 0;
        call.pRanges = hole ? holey : ranges;
        call.rangeCount = hole ? 2 : 1;
        const ounce::twin::Range stack = {registers.sp - 0x1000, 0x1000};
        if (shared) call.pShared = &pool, call.sharedCount = 1;
        call.pSkips = &stack;
        call.skipCount = 1;
        // (host_field*: Object::d is host-side; a wrong c next to it still differs)
        const ounce::twin::HostField host = {registers.x[0] + offsetof(Object, d), 4, "d: the host's"};
        if (std::strncmp(k.pName, "host_field", 10) == 0) call.pHosts = &host, call.hostCount = 1;
        call.imageHost = base;
        call.imageGuest = 0x80000000;
        call.imageSize = kImage;
        const ounce::twin::Outcome outcome = ounce::twin::Run(call, out, sizeof out);
        // (the parent's memory is the child's business only: nothing it wrote is here)
        const bool untouched = s_pGuest[0x20] == 0 && reinterpret_cast<Object*>(s_pGuest + kImage + 0x100)->c == 0 &&
                               s_pPool[0x10] == 42 && s_pPool[0x1008] == 0;
        std::printf("== %s %s%s\n%s", k.pName, ounce::twin::OutcomeName(outcome), untouched ? "" : " (the parent's memory changed)", out);
    }
    return 0;
}
