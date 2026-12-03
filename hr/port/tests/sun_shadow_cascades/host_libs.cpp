// The libs/ test of gsys::SunShadow::DrawCascades and gsys::SunShadowTarget::EndCascade
// (libs/src/gsys/gsys_SunShadowCascades.cpp) against emu.py's engine runs: the call log (the cascade setup with the
// record's pair, the callback, the target pops, the barriers, the VSM pass) and the words written (the holder's state
// bytes, its bound state and target depth, the sampled view), exactly (no float arithmetic).
// Build and run: LIBS=1 hr/port/tests/run.sh sun_shadow_cascades [seed]
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_SunShadow.h"
#include "port/tests/libs_compare.h"

namespace {

using Entry = std::vector<uint64_t>;
std::vector<Entry> g_log;
void record(Entry e) { g_log.push_back(std::move(e)); }

gsys::SunShadow g_shadow;
gsys::ShadowCascadeRecord g_records[8];
agl::JobHolder g_holder;
char g_targets[8];
agl::RenderTarget* g_stack[8];
uint32_t g_gword;
uint64_t g_cmd;

uint64_t record_offset(const void* p) {
    return uint64_t(static_cast<const uint8_t*>(p) - reinterpret_cast<const uint8_t*>(g_records));
}

template <class T> T rd(FILE* f) { T v{}; if (std::fread(&v, sizeof v, 1, f) != 1) { std::puts("short read"); std::exit(2); } return v; }

}  // namespace

namespace gsys {
void SunShadowTarget::BeginCascade(agl::JobHolder* pHolder, s32 cascade, const nn::util::Float2& offset,
                                   const nn::util::Float2& scale, u32 clear) {
    if (this != &g_shadow.target || pHolder != &g_holder) std::abort();
    record({'B', uint32_t(cascade), record_offset(&offset), record_offset(&scale), clear});
}
void SunShadowTarget::DrawVarianceShadowMap(agl::JobHolder* pHolder) {
    if (this != &g_shadow.target || pHolder != &g_holder) std::abort();
    record({'W'});
}
void ShadowCascadeCallback::Invoke(ShadowCascadeArg* pArg) const {
    if (this != &g_shadow.cascadeCallback || pArg->pShadow != &g_shadow || pArg->pHolder != &g_holder) std::abort();
    record({'D', uint32_t(pArg->cascade)});
}
void PopShadowRenderTarget(agl::RenderTarget* pTarget, agl::JobHolder* pHolder) {
    if (pHolder != &g_holder) std::abort();
    record({'P', uint64_t(reinterpret_cast<char*>(pTarget) - g_targets)});
}
u32 GetGraphicsSystemFlags() { return g_gword; }
}  // namespace gsys

namespace nn::gfx {
void CommandBuffer::Barrier(u32 bits) {
    if (this != &g_holder.commandBuffer || GetNativeCommandBuffer() != reinterpret_cast<void*>(g_cmd)) std::abort();
    record({'Z', bits});
}
}  // namespace nn::gfx

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    const uint32_t n = rd<uint32_t>(f);
    uint32_t bad = 0;
    for (uint32_t c = 0; c < n; c++) {
        gsys::SunShadow& s = g_shadow;
        s = {};
        s.cascadeCount = rd<int32_t>(f);
        s.recordCount = rd<uint32_t>(f);
        s.pRecords = g_records;
        s.target.finishMode = rd<uint32_t>(f);
        s.pCascadeCallback = rd<uint8_t>(f) ? &s.cascadeCallback : nullptr;
        s.target.barrierWord = rd<uint64_t>(f);
        s.target.layerCount = rd<uint8_t>(f);
        g_gword = rd<uint32_t>(f);
        const uint64_t sampled = rd<uint64_t>(f);
        s.target.pSampledView = reinterpret_cast<void*>(sampled);
        g_holder = {};
        g_holder.targetDepth = rd<int32_t>(f);
        g_cmd = rd<uint64_t>(f);
        g_holder.commandBuffer.SetNativeCommandBuffer(reinterpret_cast<void*>(g_cmd));
        g_holder.commandBuffer.SetStateFlags(rd<uint8_t>(f));
        g_holder.savedFlags = rd<uint8_t>(f);
        g_holder.boundState = rd<uint64_t>(f);
        for (int i = 0; i < 8; i++) {
            const uint8_t kind = rd<uint8_t>(f);
            g_stack[i] = kind == 0 ? nullptr : reinterpret_cast<agl::RenderTarget*>(&g_targets[i]);
        }
        g_holder.ppTargets = g_stack;
        const uint64_t e_sampled = rd<uint64_t>(f);
        const uint8_t e_9 = rd<uint8_t>(f), e_168 = rd<uint8_t>(f);
        const uint64_t e_110 = rd<uint64_t>(f);
        const int32_t e_depth = rd<int32_t>(f);
        std::vector<Entry> elog(rd<uint32_t>(f));
        for (Entry& e : elog) {
            e.resize(rd<uint32_t>(f));
            for (uint64_t& v : e) v = rd<uint64_t>(f);
        }
        g_log.clear();
        s.DrawCascades(&g_holder);
        const uint64_t got_sampled = s.target.pSampledView == &s.target.depthView
                                         ? 0x398 + NN_OFFSETOF(gsys::SunShadowTarget, depthView)
                                         : reinterpret_cast<uint64_t>(s.target.pSampledView);
        const bool ok = g_log == elog && got_sampled == e_sampled && g_holder.commandBuffer.GetStateFlags() == e_9 &&
                        g_holder.savedFlags == e_168 && g_holder.boundState == e_110 && g_holder.targetDepth == e_depth;
        if (!ok && bad++ < 5) {
            std::printf("case %u differs: log %zu / %zu, sampled %llx / %llx, depth %d / %d\n", c, elog.size(),
                        g_log.size(), (unsigned long long)e_sampled, (unsigned long long)got_sampled, e_depth,
                        g_holder.targetDepth);
            for (size_t i = 0; i < std::max(g_log.size(), elog.size()); i++) {
                if (i < g_log.size() && i < elog.size() && g_log[i] == elog[i]) continue;
                std::printf("  %zu:", i);
                if (i < elog.size()) for (uint64_t v : elog[i]) std::printf(" %llx", (unsigned long long)v);
                std::printf("  |");
                if (i < g_log.size()) for (uint64_t v : g_log[i]) std::printf(" %llx", (unsigned long long)v);
                std::printf("\n");
                break;
            }
        }
    }
    libs_compare::summary(n, bad, 0);
    return bad != 0;
}

void gsys::ShadowBarrier(agl::JobHolder* pHolder, u32 bits) { pHolder->commandBuffer.Barrier(bits); }
