// Compares gsys::RenderPipeline::SetupCullView (libs/src/gsys/gsys_Cull.cpp) with the engine's cull_view_setup from
// emu.py, on the pipeline and the view in the case's region. The result, the counter and the four model views are
// compared word for word (floats within tolerance, the rest exact).
// Build and run: LIBS=1 hr/port/tests/run.sh cull_view_setup [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_RenderPipeline.h"
#include "port/tests/libs_compare.h"

namespace {
constexpr uintptr_t kData = 0x10000000;
constexpr size_t kRegion = 0x14000;
constexpr uint64_t kL = 0x1000, kVd = 0x6000, kViews = 0xc000;
constexpr int kSlots = 4;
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
    std::vector<uint32_t> want((8 + 0x830 * kSlots) / 4), got(want.size());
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

        auto& pipeline = *reinterpret_cast<gsys::RenderPipeline*>((uintptr_t)(kData + kL));
        got[0] = pipeline.SetupCullView(*reinterpret_cast<const gsys::RmViewRecord*>((uintptr_t)(kData + kVd)));
        got[1] = pipeline.unk3208;
        std::memcpy(got.data() + 2, (const uint8_t*)data + kViews, 0x830 * kSlots);
        const int cmp = libs_compare::compare(got, want);
        if (cmp == 1) inexact++;
        if (cmp == 2) {
            size_t i = 0;
            while (libs_compare::near(got[i], want[i])) i++;
            if (bad++ < 12)
                std::printf("case %u: first difference at %s+%zx: engine %08x libs %08x\n", c, i == 0 ? "result" : i == 1 ? "counter" : "slots",
                            i < 2 ? 0 : 4 * (i - 2), want[i], got[i]);
        }
    }
    libs_compare::summary(n, bad, inexact);
    return bad != 0;
}
