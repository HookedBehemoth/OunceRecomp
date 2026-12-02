// The libs/ test of gsys::LocalShadowManager::DrawShadows (libs/src/gsys/gsys_LocalShadow.cpp) against emu.py's engine
// runs: the call log (the pass list views' system texture tables, the mutex, the targets' and the frame buffer's
// setup with the frame size, the scissor, viewport and depth range, the push, the render targets, the vfx draw, the
// pop, the post pass, the barrier, the unlock) and the pass list views' words after it, exactly. Set apart: a kind 3
// target of height 0 (its end rectangle divides 0 by 0).
// Build and run: LIBS=1 hr/port/tests/run.sh local_shadow_entry [seed]
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_LocalShadow.h"
#include "port/tests/libs_compare.h"

namespace {

using Entry = std::vector<uint64_t>;
std::vector<Entry> g_log;
void record(Entry e) { g_log.push_back(std::move(e)); }

constexpr uint32_t kMaxViews = 4, kMaxLights = 4;
gsys::LocalShadowManager g_manager;
agl::JobHolder g_holder;
gsys::RmViewRecord g_views[kMaxViews];
gsys::RmViewRecord g_passView;
gsys::LightPassListEntry g_passList[kMaxViews];
gsys::LocalShadowLightSlot g_slots[kMaxLights];
gsys::LocalShadowLightSlot* g_activeLights[kMaxLights];
gsys::LocalShadowTargetWords g_target;
gsys::LocalShadowTargets* g_pTargets;
s32 g_rotation;
uint32_t g_gflags;
bool g_pending;

void check_targets(gsys::LocalShadowTargets* p) {
    if (g_pTargets == nullptr) g_pTargets = p;
    if (p != g_pTargets) std::abort();
}
void check_holder(agl::JobHolder* p) { if (p != &g_holder) std::abort(); }
void check_cmd(const nn::gfx::CommandBuffer& cb) { if (&cb != &g_holder.commandBuffer) std::abort(); }
uint64_t native_cmd() { return reinterpret_cast<uint64_t>(g_holder.commandBuffer.GetNativeCommandBuffer()); }

template <class T> T rd(FILE* f) { T v{}; if (std::fread(&v, sizeof v, 1, f) != 1) { std::puts("short read"); std::exit(2); } return v; }

}  // namespace

namespace nn::os {
void LockMutex(MutexType* p) { record({'M', uint64_t(reinterpret_cast<uint8_t*>(p) - reinterpret_cast<uint8_t*>(&g_manager))}); }
void UnlockMutex(MutexType* p) { record({'U', uint64_t(reinterpret_cast<uint8_t*>(p) - reinterpret_cast<uint8_t*>(&g_manager))}); }
}  // namespace nn::os

namespace nn::gfx {
void CommandBuffer::Barrier(u32 bits) {
    if (this != &g_holder.commandBuffer) std::abort();
    record({'Z', native_cmd(), bits});
}
}  // namespace nn::gfx

namespace gsys {
void WritePassSystemTextureTable(RmViewRecord* pView, u32 mode) { record({'T', uint64_t(pView - g_views), mode}); }
LocalShadowTargetWords SetupLocalShadowTargets(LocalShadowTargets* p, const LocalShadowEntryInputs&) {
    check_targets(p);
    record({'S'});
    return g_target;
}
void SetupLocalShadowFrameBuffer(LocalShadowTargets* p, const LocalShadowEntryInputs&, const LocalShadowFrameRect& rect) {
    check_targets(p);
    record({'F', std::bit_cast<uint32_t>(rect.virtualWidth), std::bit_cast<uint32_t>(rect.virtualHeight)});
}
void PushLocalShadowFrameBuffer(LocalShadowTargets* p, agl::JobHolder* h) { check_targets(p), check_holder(h), record({'P'}); }
void SetLocalShadowRenderTargets(LocalShadowTargets* p, agl::JobHolder* h) { check_targets(p), check_holder(h), record({'G'}); }
bool IsLocalShadowVfxPending() { return g_pending; }
void DrawLocalShadowVfx(LocalShadowTargets* p, agl::JobHolder* h, const LocalShadowEntryInputs&, const LocalShadowFrameRect&) {
    check_targets(p), check_holder(h), record({'X'});
}
void PopLocalShadowFrameBuffer(LocalShadowTargets* p, agl::JobHolder* h) { check_targets(p), check_holder(h), record({'O', 1}); }
void DrawLocalShadowPostPass(LocalShadowManager& m, agl::JobHolder* h, LocalShadowTargets* p, const LocalShadowEntryInputs&) {
    if (&m != &g_manager) std::abort();
    check_targets(p), check_holder(h), record({'Q'});
}
void ReleaseLocalShadowTargets(LocalShadowTargets* p) { check_targets(p); }
void ShadowCommandBufferSetScissor(nn::gfx::CommandBuffer& cmd, s32 x, s32 y, u32 w, u32 h) {
    check_cmd(cmd), record({'C', uint32_t(x), uint32_t(y), w, h});
}
void ShadowCommandBufferSetViewport(nn::gfx::CommandBuffer& cmd, s32 x, s32 y, u32 w, u32 h) {
    check_cmd(cmd), record({'V', uint32_t(x), uint32_t(y), w, h});
}
void ShadowCommandBufferSetDepthRange(nn::gfx::CommandBuffer& cmd, f32 n, f32 f) {
    check_cmd(cmd), record({'R', std::bit_cast<uint32_t>(n), std::bit_cast<uint32_t>(f)});
}
u32 GetGraphicsSystemFlags() { return g_gflags; }
s32 GetDeviceRotation() { return g_rotation; }
void LocalShadowManager::DrawLight(const LocalShadowLightSlot& slot, agl::JobHolder* h, const LocalShadowEntryInputs&,
                                   LocalShadowTargets* p) {
    // (the engine's lights here do not draw: none is logged)
    if (&slot < g_slots || &slot >= g_slots + kMaxLights) std::abort();
    check_targets(p), check_holder(h);
}
void CalcCameraFrustumBounds(sead::BoundBox3f*, const LocalShadowCameraRecord&, f32, f32, f32, f32) { std::abort(); }
}  // namespace gsys

int main(int, char** argv) {
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    const uint32_t n = rd<uint32_t>(f);
    uint32_t bad = 0, ran = 0, apart = 0;
    for (uint32_t c = 0; c < n; c++) {
        g_manager = {};
        g_holder = {};
        g_pTargets = nullptr;
        gsys::LocalShadowEntryInputs in;
        in.rendererPresent = rd<uint8_t>(f) != 0;
        in.rendererState = rd<uint8_t>(f);
        in.rendererVariant = rd<int32_t>(f);
        g_manager.flags = rd<uint32_t>(f);
        in.callFlags = rd<uint32_t>(f);
        g_passView.pTextures[25] = reinterpret_cast<const void*>(rd<uint64_t>(f));
        in.pView = &g_passView;
        const uint32_t views = rd<uint32_t>(f);
        g_target = {};
        g_target.width = rd<uint16_t>(f);
        g_target.height = rd<uint16_t>(f);
        g_target.kind = rd<uint16_t>(f);
        g_rotation = rd<int32_t>(f);
        g_gflags = rd<uint32_t>(f);
        g_pending = rd<uint8_t>(f) != 0;
        g_holder.commandBuffer.SetNativeCommandBuffer(reinterpret_cast<void*>(rd<uint64_t>(f)));
        if (views > kMaxViews) return 2;
        for (uint32_t i = 0; i < views; i++) {
            g_views[i] = {};
            g_views[i].viewFlags = rd<uint8_t>(f);
            g_views[i].pTextures[25] = reinterpret_cast<const void*>(rd<uint64_t>(f));
            g_views[i].textureStates[25].flags = rd<uint8_t>(f);
            g_passList[i].pView = &g_views[i];
        }
        g_manager.passListCount = views;
        g_manager.pPassList = g_passList;
        const uint32_t lights = rd<uint32_t>(f);
        if (lights > kMaxLights) return 2;
        for (uint32_t i = 0; i < lights; i++) g_activeLights[i] = &g_slots[i];
        g_manager.activeLightCount = s32(lights);
        g_manager.ppActiveLights = g_activeLights;
        uint64_t wantWord[kMaxViews];
        uint8_t want318[kMaxViews];
        for (uint32_t i = 0; i < views; i++) wantWord[i] = rd<uint64_t>(f), want318[i] = rd<uint8_t>(f);
        std::vector<Entry> want(rd<uint32_t>(f));
        for (Entry& e : want) {
            e.resize(rd<uint32_t>(f));
            for (uint64_t& v : e) v = rd<uint64_t>(f);
        }

        g_log.clear();
        g_manager.DrawShadows(&g_holder, in);
        // Set apart: a kind 3 target of height 0 (the end rectangle divides 0 by 0: the engine's conversion of the
        // NaN gives 0, x86's 0x80000000)
        if (g_target.kind == 3 && g_target.height == 0) { apart++; continue; }
        ran += !g_log.empty();
        bool ok = g_log == want;
        for (uint32_t i = 0; i < views; i++) ok &= reinterpret_cast<uint64_t>(g_views[i].pTextures[25]) == wantWord[i] && g_views[i].textureStates[25].flags == want318[i];
        if (!ok && bad++ < 4) {
            std::printf("case %u differs\n  engine:", c);
            for (const Entry& e : want) { std::printf(" %c", char(e[0])); for (size_t k = 1; k < e.size(); k++) std::printf(",%llx", (unsigned long long)e[k]); }
            std::printf("\n  libs:  ");
            for (const Entry& e : g_log) { std::printf(" %c", char(e[0])); for (size_t k = 1; k < e.size(); k++) std::printf(",%llx", (unsigned long long)e[k]); }
            std::printf("\n");
            for (uint32_t i = 0; i < views; i++)
                std::printf("  view %u: engine %016llx %02x libs %016llx %02x\n", i, (unsigned long long)wantWord[i], want318[i],
                            (unsigned long long)reinterpret_cast<uint64_t>(g_views[i].pTextures[25]), g_views[i].textureStates[25].flags);
        }
    }
    libs_compare::summary(n, bad, 0);
    std::printf("passes run: %u of %u; set apart (kind 3, height 0): %u\n", ran, n, apart);
    return bad != 0;
}
