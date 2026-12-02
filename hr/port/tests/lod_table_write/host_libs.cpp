// gsys::WriteModelLodTables (libs/src/gsys/gsys_ModelSetup.cpp) against the engine's model_lod_table_write 0x80516d50
// (emu.py): the info's lodDistance and every view's table, the floats within libs_compare's tolerance; the info's other
// words and the blocks' other bytes exactly. A case beyond tolerance is a knife edge, counted apart, when the engine's
// fused multiply-add decides the result: a term of the distance overflows or is over four times the distance (the
// terms cancel), or 1 / (D - 1) is denormal. Build and run: LIBS=1 hr/port/tests/run.sh lod_table_write [seed]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../libs_compare.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_ModelViews.h"

// (not called by the LOD tables)
namespace gsys {
SetupShapeItem* CreateModelShapeItem(SetupUnit&, s32, void*) { std::abort(); }
void CreateModelInstancing(SetupUnit&, const void*, SetupAllocContext*) { std::abort(); }
u8* AllocModelViewRunBuffer(SetupUnit&, void*) { std::abort(); }
}  // namespace gsys

namespace {
constexpr int kTables = 5;

struct HostUnit final : gsys::SetupUnit {
    s32 views = 0;
    s32 GetViewCount() const override { return views; }
};

/// The largest term of the distance's sum, in a wider type
double largest_term(const gsys::ModelManager& m, const gsys::ModelInfo& q) {
    const double r = q.halfDiagonal, big = q.displayRadius;
    const bool ramp = (q.flags & gsys::ModelInfoFlag::LodRamp) != 0;
    const double end = ramp ? (big < m.lodRampLimit ? big : m.lodRampLimit) : (m.lodFar < big ? m.lodFar : big);
    const double start = r + m.lodFar;
    double largest = 0;
    const double size[] = {r * r, r * r * m.lodAreaScale, end * m.lodRadiusScale};
    const double line[] = {r, m.lodFar, end, (end - start) * m.lodRamp};
    if (ramp) for (double t : line) largest = std::fmax(largest, std::fabs(t));
    else for (double t : size) largest = std::fmax(largest, std::fabs(t));
    return largest;
}

std::vector<uint32_t> words(const void* p, size_t size) {
    std::vector<uint32_t> w(size / 4);
    std::memcpy(w.data(), p, size);
    return w;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t n = 0;
    if (!f || std::fread(&n, 4, 1, f) != 1) return 2;
    uint32_t beyond = 0, inexact = 0, knife = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint8_t m[0x20], q[0xa0], meta[5], t[kTables * 0x100], q_out[0xa0], t_out[kTables * 0x100];
        for (auto [p, s] : {std::pair<uint8_t*, size_t>{m, sizeof m}, {q, sizeof q}, {meta, sizeof meta}, {t, sizeof t},
                            {q_out, sizeof q_out}, {t_out, sizeof t_out}})
            if (std::fread(p, 1, s, f) != s) return 2;
        gsys::ModelManager manager;
        std::memcpy(&manager.lodFar, m, 0x1d);   // (+0x168..+0x184)
        gsys::ModelInfo info, want_info;
        std::memcpy(static_cast<void*>(&info), q, sizeof info);
        std::memcpy(static_cast<void*>(&want_info), q_out, sizeof want_info);
        gsys::ModelLodBlock blocks[kTables], want[kTables];
        std::memcpy(static_cast<void*>(blocks), t, sizeof blocks);
        std::memcpy(static_cast<void*>(want), t_out, sizeof want);
        gsys::ModelUnitParams params;
        params.pInfo = &info;
        HostUnit unit;
        std::memcpy(&unit.views, meta + 1, 4);
        unit.lodCount = meta[0];
        unit.pLodBlocks = blocks;
        unit.pParams = &params;
        gsys::WriteModelLodTables(manager, unit);

        std::vector<uint32_t> got, exp;
        auto take = [&](gsys::ModelInfo& in, gsys::ModelLodBlock* b, std::vector<uint32_t>& out) {
            out.push_back(std::bit_cast<uint32_t>(in.lodDistance));
            for (int v = 0; v < kTables; v++) {
                for (float* x : {&b[v].lodTable.distance, &b[v].lodTable.unk04, &b[v].lodTable.stepScale}) {
                    out.push_back(std::bit_cast<uint32_t>(*x));
                    *x = 0;   // (the rest exactly)
                }
            }
            in.lodDistance = 0;
        };
        take(info, blocks, got), take(want_info, want, exp);
        int r = libs_compare::compare(got, exp);
        const bool rest = words(&info, sizeof info) == words(&want_info, sizeof info) && words(blocks, sizeof blocks) == words(want, sizeof want);
        if (!rest) r = 2;
        if (r == 2 && rest) {
            const float d = std::bit_cast<float>(exp[0]), e = std::bit_cast<float>(exp[3]);
            const double top = largest_term(manager, want_info);
            if (top > 3.4028234e38 || top > 4.0 * std::fabs(d) || (e != 0 && std::fabs(e) < 1.1754944e-38f)) knife++, r = 1;
        }
        if (r == 2 && beyond < 10)
            std::printf("case %u differs: D libs %08x engine %08x; E %08x %08x\n", i, got[0], exp[0], got[3], exp[3]);
        beyond += r == 2, inexact += r == 1;
    }
    libs_compare::summary(n, beyond, inexact);
    std::printf("knife edges: %u\n", knife);
    return beyond != 0;
}
