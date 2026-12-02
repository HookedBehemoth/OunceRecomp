// The libs/ variant of ubo_view_camera_write's own-view members: gsys::WriteViewCameraMembers (libs/src/gsys/gsys_View.cpp)
// on the view record emu.py wrote, against the engine's ubo_view_camera_write 0x806dc520: m0, m1, m18, m22 and m24 of the
// current copy (filled with 0xa5 before, as the engine's was), word by word within libs_compare's tolerance.
// Build and run: LIBS=1 hr/port/tests/run.sh view_camera_write [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "agl/agl_DrawContext.h"
#include "agl/agl_ViewCamera.h"
#include "gsys/gsys_View.h"
#include "port/tests/libs_compare.h"
#include "sead/sead_Frustum.h"

namespace {

constexpr uint32_t kOffsets[26] = {0x0, 0xe0, 0x120, 0x140, 0x150, 0x230, 0x290, 0x2a0, 0x3a0, 0x3b0, 0x3b8, 0x3c0, 0x400,
                                   0x410, 0x420, 0x428, 0x430, 0x440, 0x780, 0x7c0, 0x920, 0x940, 0x9d0, 0xc10, 0x3030, 0x3040};
struct Member {
    uint32_t offset, size;
    const char* name;
};
constexpr Member kMembers[5] = {{0x0, 0xe0, "m0"}, {0xe0, 0x40, "m1"}, {0x780, 0x10, "m18"}, {0x9d0, 0x224, "m22"}, {0x3030, 0x10, "m24"}};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t sz) { if (std::fread(p, sz, 1, f) != 1) std::exit(2); };
    libs_compare::tolerance = 1e-5f;
    libs_compare::absolute = 1e-3f;   // (matrix products of translations up to 1000)
    agl::UniformBlockMember entries[26] = {};
    for (int i = 0; i < 26; i++) entries[i].offset = kOffsets[i];
    const agl::UniformBlockLayout layout{entries};
    uint32_t n = 0, bad = 0, inexact = 0, badMember[5] = {};
    rd(&n, 4);
    std::vector<uint8_t> copy(0x3500);
    for (uint32_t ci = 0; ci < n; ci++) {
        static uint8_t record[0x480];
        uint32_t mask, flag;
        rd(record, sizeof record), rd(&mask, 4), rd(&flag, 4);
        agl::ViewCamera view;
        std::memcpy(static_cast<void*>(&view), record, sizeof record);
        std::memset(copy.data(), 0xa5, copy.size());
        view.viewBlock.SetLayout(&layout);
        view.viewBlock.SetCpuAddress(copy.data());
        gsys::WriteViewCameraMembers(view, mask, flag != 0);
        int worst = 0;
        for (int m = 0; m < 5; m++) {
            std::vector<uint32_t> want(kMembers[m].size / 4), got(kMembers[m].size / 4);
            rd(want.data(), kMembers[m].size);
            std::memcpy(got.data(), copy.data() + kMembers[m].offset, kMembers[m].size);
            const int r = libs_compare::compare(got, want, [m](size_t) { return m < 2; })   /* (the matrices; the rest is copied) */;
            if (r == 2 && badMember[m]++ < 3)
                for (size_t w = 0; w < got.size(); w++)
                    if (!libs_compare::near(got[w], want[w])) {
                        float a, b;
                        std::memcpy(&a, &got[w], 4), std::memcpy(&b, &want[w], 4);
                        std::printf("case %u %s +%#zx: libs %08x (%g), engine %08x (%g)\n", ci, kMembers[m].name, 4 * w, got[w], a, want[w], b);
                        break;
                    }
            worst = r > worst ? r : worst;
        }
        bad += worst == 2, inexact += worst == 1;
    }
    std::printf("per member beyond tolerance: m0 %u, m1 %u, m18 %u, m22 %u, m24 %u\n", badMember[0], badMember[1], badMember[2], badMember[3], badMember[4]);
    libs_compare::summary(n, bad, inexact);
    return bad != 0;
}
