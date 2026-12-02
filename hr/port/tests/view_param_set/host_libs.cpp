// gsys::SetModelViewParam (libs/src/gsys/gsys_ModelSetup.cpp) against the engine's model_view_param_set 0x80c55150
// (emu.py): both units' view blocks, the items' mask copies, the change notice. All exact.
// Build and run: LIBS=1 hr/port/tests/run.sh view_param_set [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_ModelViews.h"

// (not called)
namespace gsys {
SetupShapeItem* CreateModelShapeItem(SetupUnit&, s32, void*) { std::abort(); }
void CreateModelInstancing(SetupUnit&, const void*, SetupAllocContext*) { std::abort(); }
u8* AllocModelViewRunBuffer(SetupUnit&, void*) { std::abort(); }
}  // namespace gsys

namespace {
constexpr int kI = 5, kV = 4;
FILE* f;
void rd(void* p, size_t n) { if (std::fread(p, n, 1, f) != 1) std::exit(2); }
struct Notice { uint32_t count = 0, slot = 0; uint64_t value = 0; uint32_t view = 0; } g_notice;
struct HostUnit final : gsys::SetupUnit {
    void OnViewParamChanged(s32 slot, u64 value, s32 view) override {
        g_notice = {g_notice.count + 1, (uint32_t)slot, value, (uint32_t)view};
    }
};
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    uint32_t n = 0, bad = 0;
    rd(&n, 4);
    for (uint32_t c = 0; c < n; c++) {
        int32_t h[5];
        uint64_t value;
        rd(h, 20), rd(&value, 8);
        gsys::ModelLodBlock blocks[2][kV], want[2][kV];
        rd(static_cast<void*>(blocks), sizeof blocks);
        int32_t owners[kI];
        uint32_t masks[kI];
        rd(owners, sizeof owners), rd(masks, sizeof masks);
        HostUnit units[2];
        gsys::SetupShapeItem items[kI];
        gsys::SetupShapeItem* ptrs[kI];
        for (int k = 0; k < kI; k++) {
            items[k].pModel = &units[owners[k] < 0 ? 0 : owners[k]];
            items[k].viewParamMask = (uint16_t)masks[k], items[k].viewParamMaskAny = (uint16_t)(masks[k] >> 16);
            ptrs[k] = owners[k] < 0 ? nullptr : &items[k];
        }
        for (int k = 0; k < 2; k++) {
            units[k].shapeCount = (uint16_t)h[0], units[k].viewCount = (uint8_t)h[1 + k];
            units[k].pLodBlocks = blocks[k], units[k].ppItems = ptrs;
        }
        g_notice = {};
        gsys::SetModelViewParam(units[0], h[3], value, h[4]);
        rd(static_cast<void*>(want), sizeof want);
        bool ok = std::memcmp(blocks, want, sizeof want) == 0;
        for (int k = 0; k < kI; k++) {
            uint32_t w;
            rd(&w, 4);
            ok &= (items[k].viewParamMask | (uint32_t)items[k].viewParamMaskAny << 16) == w;
        }
        Notice e;
        rd(&e.count, 4), rd(&e.slot, 4), rd(&e.value, 8), rd(&e.view, 4);
        ok &= g_notice.count == e.count && g_notice.slot == e.slot && g_notice.value == e.value && g_notice.view == e.view;
        if (!ok && bad++ < 10) std::printf("case %u differs (items %d, views %d %d, slot %d, view %d)\n", c, h[0], h[1], h[2], h[3], h[4]);
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
