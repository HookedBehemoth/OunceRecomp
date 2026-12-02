// Compares gsys::Ssao::UpdateBlur (libs/src/gsys/gsys_Ssao.cpp) with the engine's 0x80350840 from emu.py, in place.
// Every word is compared exactly, except the weights: the engine fuses the sum's and the raise's multiply-adds, libs
// rounds each step. Both use the same expf. In roundings (2^-24 of a value): the sum's 7 additions, 1 for each on either
// side, 14; the quotient 4, the product 2, the raise 2: 22 of the weight, or of 1 for a smaller weight.
// The slots past the count are not compared: the engine writes what its stack and registers hold.
// A single weight divides 0 by 0: not a number on either side.
// Coverage 190 / 191 (a jump to the next instruction). 47 of 55 planted bugs noticed; the other 8 change nothing that is
// compared: the sum is never below its limit, a count of 0 leaves only slots that are not compared, and loops that run
// one slot too far.
// Build and run: LIBS=1 hr/port/tests/run.sh ssao_blur [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_Ssao.h"

using namespace arena;

static bool close(const Case& k, uint32_t off) {
    auto& ssao = at<gsys::Ssao>(k.a[0]);
    if (ssao.isOn != 1) return false;
    const uint64_t data = u(ssao.blurBlock.GetMemberData(0)), address = kData + off;
    if (address < data || address >= data + 0x80 || (address - data) % 16 != 0) return false;
    if ((address - data) / 16 >= static_cast<uint32_t>(ssao.blurSize.ref() + 2)) return true;
    const float got = at<float>(address), want = wanted(off);
    if (std::isnan(got) || std::isnan(want)) return std::isnan(got) && std::isnan(want);
    return std::fabs(got - want) <= 22 / 16777216.0f * std::fmax(1.0f, std::fabs(want));
}

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        auto& ssao = at<gsys::Ssao>(k.a[0]);
        block(&ssao.blurBlock);
        ssao.UpdateBlur();
    }, close);
}
