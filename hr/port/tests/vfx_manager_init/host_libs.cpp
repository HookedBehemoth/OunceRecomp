// libs' start state of the effect manager (gsys_VfxManager) against the engine's vfx_manager_init and f_836d35d0 run by
// emu.py. libs runs on the case's memory in place, at the engine's address. Everything is compared exactly but the four
// pointers to the engine's constants and functions: the vtable is left alone, the others are checked against libs' own.
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_manager_init [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "gsys/gsys_VfxDraw.h"
#include "nn/vfx/vfx_Renderer.h"
#include "port/tests/libs_compare.h"

namespace {
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x1b48;
uint8_t* const D = reinterpret_cast<uint8_t*>(DATA);
FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint64_t g_ticks[8];
uint32_t g_tick;
}  // namespace

namespace gsys {
const u8 VfxManagerUnk13d8[1] = {};
const char VfxManagerName[1] = {};
void InitVfxManagerMutex(nn::os::MutexType& mutex) { std::memcpy(&mutex, "MUTX", 4); }
u64 GetVfxSystemTick() { return g_ticks[g_tick++ & 7]; }
}  // namespace gsys

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(D, 0x2000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != D) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    uint32_t n, bad = 0, shown = 0;
    rd(&n, 4);
    for (uint32_t c = 0; c < n; c++) {
        gsys::VfxManagerConfig config;
        alignas(16) uint8_t after[SIZE], camera[0xf8], cameraAfter[0xf8];
        rd(g_ticks, sizeof g_ticks), rd(&config, sizeof config), rd(D, SIZE), rd(after, SIZE), rd(camera, 0xf8), rd(cameraAfter, 0xf8);
        g_tick = 0;
        auto& m = *reinterpret_cast<gsys::VfxManager*>(D);
        m.Init(config);
        bool ok = g_tick == 8 && m.pBindFunction == gsys::BindNoVfxSystem && m.pUnk13d8 == gsys::VfxManagerUnk13d8 &&
                  m.pName == gsys::VfxManagerName;
        m.pBindFunction(nullptr, *reinterpret_cast<nn::vfx::CameraBlock*>(camera));
        for (size_t o : {size_t{0}, size_t{0x1380}, size_t{0x13d8}, size_t{0x1a38}}) std::memcpy(D + o, after + o, 8);
        ok = ok && !std::memcmp(D, after, SIZE) && !std::memcmp(camera, cameraAfter, 0xf8);
        if (ok) continue;
        bad++;
        if (shown++ >= 2) continue;
        std::printf("case %u differs\n", c);
        for (uintptr_t o = 0, k = 0; o < SIZE && k < 12; o++)
            if (D[o] != after[o]) std::printf("  +0x%lx: libs %02x engine %02x\n", o, D[o], after[o]), k++;
    }
    libs_compare::summary(n, bad, 0);
    return bad != 0;
}
