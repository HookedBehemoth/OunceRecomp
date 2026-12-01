// The libs/ variant of host.cpp: compares gsys::SetupCullView (libs/src/gsys/gsys_Cull.cpp) with the engine's
// cull_view_setup from emu.py. The list's slots are gsys::ModelView (the engine's 0x830-byte layout) filled in place in
// the case's region; the inputs are read at the engine's offsets. The counter and the four slots are compared word for
// word (floats within tolerance, the rest exact).
// Build and run: LIBS=1 hr/port/tests/run.sh cull_view_setup [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_Cull.h"
#include "port/tests/libs_compare.h"

namespace {
constexpr uintptr_t kData = 0x10000000;
constexpr size_t kRegion = 0x14000;
constexpr uint64_t kList = 0x0, kL = 0x1000, kVd = 0x6000, kViews = 0xc000;
constexpr int kSlots = 4;

template <class T>
T get(uint64_t a) {
    T v;
    std::memcpy(&v, (const void*)(uintptr_t)(kData + a), sizeof v);
    return v;
}
uint8_t byte_at(uint64_t guest, uint64_t field) { return *reinterpret_cast<const uint8_t*>((uintptr_t)(guest + field)); }
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    void* data = (void*)kData;
    if (mmap(data, kRegion, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0, inexact = 0;
    rd(&n, 4);
    std::vector<uint32_t> want((4 + 0x830 * kSlots) / 4), got(want.size());
    for (uint32_t c = 0; c < n; c++) {
        std::memset(data, 0, kRegion);
        uint32_t nw;
        rd(&nw, 4);
        for (uint32_t i = 0; i < nw; i++) {
            uint32_t off, size;
            rd(&off, 4), rd(&size, 4);
            rd((uint8_t*)data + off, size);
        }
        rd(want.data(), 4 * want.size());

        gsys::CullViewList list;
        list.counter = get<uint32_t>(kList + 0x10);
        list.count = get<uint32_t>(kList + 0x80);
        list.pViews = reinterpret_cast<gsys::ModelView*>((uintptr_t)get<uint64_t>(kList + 0x88));
        gsys::ViewSetupSettings s;
        const uint64_t sa = get<uint64_t>(kL + 0xae8) - kData;
        s.enableViewCull = get<uint8_t>(sa + 0x4e0);
        s.enableStaticShadow = get<uint8_t>(sa + 0x520);
        s.enableDynamicCull = get<uint8_t>(sa + 0xa40);
        s.disableDynamicCull = get<uint8_t>(sa + 0x19f8);
        gsys::ViewSetupScene l;
        l.pNearOverride = reinterpret_cast<const void*>((uintptr_t)get<uint64_t>(kL + 0x3b70));
        l.useAltNearDepth = l.pNearOverride ? byte_at(get<uint64_t>(kL + 0x168), 0x680) : 0;
        l.pSettings = &s;
        l.sceneStateFlags = get<uint16_t>(kL + 0xd14);
        l.activeViewMask = get<uint32_t>(kL + 0xe40);
        l.primaryViewMask = get<uint32_t>(kL + 0xe44);
        l.staticShadowBits = get<uint8_t>(kL + 0x190c);
        l.enablePass5Flag = byte_at(get<uint64_t>(kL + 0x1b60), 0x580);
        l.pShadowResource = reinterpret_cast<const void*>((uintptr_t)get<uint64_t>(kL + 0x30f8));
        l.enableShadowFlag = l.pShadowResource ? byte_at(get<uint64_t>(kL + 0x2f08), 0x560) : 0;
        l.lodMode = get<uint8_t>(kL + 0x3b39);
        l.cullMaskBits = get<uint32_t>(kL + 0x3b44);
        gsys::ViewSetupViewData vd;
        vd.viewIndex = get<uint8_t>(kVd + 8);
        const uint64_t records = get<uint64_t>(kVd + 0x18);
        vd.pCameraRecords = reinterpret_cast<const gsys::ViewCameraRecord*>((uintptr_t)records);
        vd.nearDepthAlt = get<float>(kVd + 0x54d0);
        vd.viewDepth = get<float>(kVd + 0x54d4);
        vd.flags = get<uint16_t>(kVd + 0x54dc);
        gsys::ViewSetupRecords vr;
        vr.nearDepth = get<float>(records - kData + 0x22c);
        vr.pOccluder = reinterpret_cast<const gsys::GridOccluder*>((uintptr_t)get<uint64_t>(records - kData + 0x2d0));

        gsys::SetupCullView(list, l, vd, vr);
        std::memcpy(got.data(), &list.counter, 4);
        std::memcpy(got.data() + 1, (const uint8_t*)data + kViews, 0x830 * kSlots);
        const int cmp = libs_compare::compare(got, want);
        if (cmp == 1) inexact++;
        if (cmp == 2) {
            size_t i = 0;
            while (libs_compare::near(got[i], want[i])) i++;
            if (bad++ < 12)
                std::printf("case %u: first difference at %s+%zx: engine %08x libs %08x\n", c, i == 0 ? "counter" : "slots",
                            i == 0 ? 0 : 4 * (i - 1), want[i], got[i]);
        }
    }
    libs_compare::summary(n, bad, inexact);
    return bad != 0;
}
