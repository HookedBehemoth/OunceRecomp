// libs' gsys::SetVfxColorWriteMask against the engine's gfx_bind_colour_write_mask run by emu.py: the graphics calls,
// exactly. Build and run: LIBS=1 hr/port/tests/run.sh vfx_color_mask [seed]
#include <array>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "gsys/gsys_VfxDraw.h"
#include "nvn/nvn_State.h"
#include "port/tests/libs_compare.h"

namespace {
using Call = std::array<uint32_t, 6>;
std::vector<Call> g_calls;
const void* g_state = nullptr;
}  // namespace

namespace nvn {
void ChannelMaskState::SetChannelMask(s32 target, bool r, bool g, bool b, bool a) {
    g_state = this;
    g_calls.push_back({0, static_cast<uint32_t>(target), r, g, b, a});
}
void CommandBuffer::BindChannelMaskState(const ChannelMaskState* pState) {
    g_calls.push_back({1, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(this)), pState == g_state, 0, 0, 0});
}
}  // namespace nvn

int main(int argc, char** argv) {
    FILE* f = argc > 1 ? std::fopen(argv[1], "rb") : nullptr;
    if (!f) return 2;
    const auto rd32 = [&] { uint32_t v = 0; if (std::fread(&v, 4, 1, f) != 1) std::puts("short read"); return v; };
    const uint32_t n = rd32();
    uint32_t bad = 0;
    for (uint32_t c = 0; c < n; c++) {
        const uint32_t mask = rd32();
        const uintptr_t native = rd32();
        std::vector<Call> want(rd32());
        for (Call& call : want) for (uint32_t& v : call) v = rd32();
        g_calls.clear();
        nn::gfx::CommandBuffer cmd;
        cmd.SetNativeCommandBuffer(reinterpret_cast<void*>(native));
        gsys::SetVfxColorWriteMask(&cmd, mask);
        if (g_calls != want && bad++ < 8) std::printf("case %u: mask %08x differs\n", c, mask);
    }
    libs_compare::summary(n, bad, 0);
    return bad != 0;
}
