// The sun shadow's quality settings: their first values and the map sizes
#include <algorithm>
#include <cstring>

#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "gsys/gsys_SunShadow.h"

namespace gsys {

namespace {

constexpr s32 kScaledSizes = 6;   // (the quality levels the cascades take; the last level keeps the game's)
constexpr u16 kMapSizes[3][3] = {{1000, 1400, 1600}, {1600, 2000, 2200}, {3072, 3072, 3072}};
constexpr u16 kModuleFlags = 0x2002;
constexpr usize kVirtual_HeapAllocate = 0x30 / 8;

SunShadowQuality* s_pQuality = nullptr;
f32 s_appliedScale = 0.0f;

u16 ScaleMapSize(u16 size, f32 scale) {
    const f32 scaled = std::clamp(static_cast<f32>(size) * scale, 256.0f, 8192.0f);
    return static_cast<u16>((static_cast<u32>(scaled) + 7) & ~7u);
}

void ApplySizeSetting(SunShadowQuality& quality, f32 scale) {
    u16* pSizes = &quality.mapSizes[0][0];
    for (s32 i = 0; i < kScaledSizes; ++i) pSizes[i] = ScaleMapSize(kMapSizes[i / 3][i % 3], scale);
    s_appliedScale = scale;
}

}  // namespace

void SunShadowQuality::FollowSizeSetting() {
    if (s_pQuality == nullptr) return;
    const f32 scale = engine::SunShadowScale();
    if (scale != s_appliedScale) ApplySizeSetting(*s_pQuality, scale);
}

void SunShadowQuality::Reset(u8 target) {
    constexpr f32 kCascadeParams[] = {1.0f, 1.0f, 0.0f, 0.05f, 0.04f, 1.0f, 1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 50.0f, 0.16f};
    refreshTarget = target;
    unk28 = 0.05f;
    unk2C = 0.02f;
    std::memcpy(cascadeParams, kCascadeParams, sizeof kCascadeParams);
    const f32 rest[3] = {farMargin + 0.5f, 1.0f, 0.0f};
    std::memcpy(cascadeParams + sizeof kCascadeParams, rest, sizeof rest);
    farLerped = 160.0f;
    farEnd = 160.0f;
    farStartHalf = 100.0f;
    midSplit = 0.15f;
}

void SunShadowQuality::Init(ShadowCalcContext& context, void* pHeap) {
    constexpr s32 kAlignment = 8;
    pContext = &context;
    SunShadowModule& module = context.shadowModule;
    module.flags |= kModuleFlags;
    for (s32 view = 0; view < context.viewCount; ++view) {
        SunShadow& shadow = module.pShadows[static_cast<u32>(view) < module.shadowCount ? view : 0];
        shadow.target.scissorEnabled = 0;
        shadow.boundingCalcType = ShadowBoundingCalcType::PlanesOnly;
    }
    if (context.viewCount > 0) {
        const u64 size = sizeof(SunShadowFocusView) * static_cast<u64>(context.viewCount);
        const engine::Calls& calls = engine::GetCalls();
        if (pHeap == nullptr) engine::Fatal("gsys: the sun shadow's quality object without a heap");
        const u64 memory = calls.heap_allocate(engine::GetVirtual(pHeap, kVirtual_HeapAllocate), pHeap, size, kAlignment);
        if (auto* pNew = reinterpret_cast<SunShadowFocusView*>(memory)) {
            for (s32 view = 0; view < context.viewCount; ++view) {
                SunShadowFocusView& focus = pNew[view];
                focus.focus = 10.0f;
                focus.fovyRatio = 1.0f;
                focus.shadowRatio = 0.0f;
                focus.layout = 1;
                focus.layoutCopy = 1;
                focus.flags = 0;
            }
            viewCount = static_cast<u32>(context.viewCount);
            pViews = pNew;
        }
    }
    Reset(0);
    std::memcpy(mapSizes, kMapSizes, sizeof mapSizes);
    farMargin = 20.0f;
    unkC4 = 40.0f;
    unkCC = 50.0f;
    ApplySizeSetting(*this, engine::SunShadowScale());
    s_pQuality = this;
}

}  // namespace gsys
