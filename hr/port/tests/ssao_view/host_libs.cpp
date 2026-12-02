// Compares gsys::Ssao::UpdateView (libs/src/gsys/gsys_Ssao.cpp) with the engine's 0x80355990 (with 0x80355650, libs'
// agl::DepthGridView::Set) from emu.py, in place. Every word is compared exactly. Two spans of the block are not compared:
// the engine copies what its stack holds there (the block's +0x34..0x40, and the view's +0x218 and +0x224..0x240).
// Coverage 227 / 227. All 60 planted bugs noticed.
// Build and run: LIBS=1 hr/port/tests/run.sh ssao_view [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_Ssao.h"

using namespace arena;

static agl::UniformBlock& block_of(const Case& k) {
    auto& ssao = at<gsys::Ssao>(k.a[0]);
    const uint32_t i = static_cast<uint32_t>(k.a[2]);
    return ssao.pViews[i < ssao.viewCount ? i : 0].detectBlock;
}

static bool unset(const Case& k, uint32_t off) {
    if (at<gsys::Ssao>(k.a[0]).isOn != 1) return false;
    const uint64_t data = u(block_of(k).GetMemberData(0)), address = kData + off;
    const auto in = [&](uint32_t first, uint32_t end) { return address >= data + first && address < data + end; };
    return in(0x34, 0x40) || in(0x40 + 0x218, 0x40 + 0x220) || in(0x40 + 0x224, 0x40 + 0x240);
}

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        block(&block_of(k));
        at<gsys::Ssao>(k.a[0]).UpdateView(at<sead::Frustum>(k.a[1]), static_cast<uint32_t>(k.a[2]));
    }, unset);
}
