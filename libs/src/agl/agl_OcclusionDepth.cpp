#include "agl/agl_OcclusionDepth.h"
#include "nn/util/util_MinMax.h"

#include <cfloat>

#include "agl/agl_DrawContext.h"
#include "nn/util/util_BitUtil.h"

namespace agl {

namespace {

constexpr u16 kTarget2DArray = 3u;

}  // namespace

DecodedShaderLocation DecodeShaderLocation(u32 locationWord) {
    DecodedShaderLocation out{};
    if (locationWord == LocationWord::kNone) return out;
    out.valid = true;

    const s32 slot0 = static_cast<s8>(static_cast<u8>(locationWord));
    const s32 slot1 = static_cast<s8>(static_cast<u8>(locationWord >> LocationWord::kSlot1Shift));
    const s32 slot2 = static_cast<s8>(static_cast<u8>(locationWord >> LocationWord::kSlot2Shift));
    const bool b0Set = (locationWord & LocationWord::kNoSlot) != LocationWord::kNoSlot;
    const bool b1Set = ((locationWord >> LocationWord::kSlot1Shift) & LocationWord::kNoSlot) != LocationWord::kNoSlot;
    const bool fragment = (locationWord >> LocationWord::kModeHighShift) >= LocationWord::kModeHigh &&
                          ((locationWord >> LocationWord::kSlot2Shift) & LocationWord::kNoSlot) != LocationWord::kNoSlot;
    const auto mode = static_cast<LocationMode>(locationWord >> LocationWord::kModeShift);

    if (mode == LocationMode::kGraphics) {
        if (b0Set) out.vertexSlot = slot0;
        if (fragment) out.fragmentSlot = slot2;
        if (b1Set) out.geometrySlot = slot1;
    } else if (mode == LocationMode::kMesh) {
        if (fragment) out.fragmentSlot = slot2;
    } else if (mode == LocationMode::kAllStages) {
        if (b0Set) {
            out.vertexSlot = slot0;
            out.fragmentSlot = slot0;
            out.geometrySlot = slot0;
            out.computeSlot = slot0;
        }
    } else {
        if (fragment) out.fragmentSlot = slot2;
        if (mode == LocationMode::kCompute && b0Set) out.computeSlot = slot0;
    }
    return out;
}

u64 CalcUniformBlockMemberAddress(u64 baseAddress,
                                  u32 size,
                                  u16 elementCount,
                                  u8 copiesByte,
                                  u32 alignment,
                                  s32 element) {
    const u32 align = alignment != 0u ? alignment : 0x100u;
    const u32 member = nn::util::AlignUp(size, align);
    const u32 index32 = static_cast<u32>(elementCount) * static_cast<u32>(copiesByte >> 4) +
                        static_cast<u32>(element);
    const s64 index = static_cast<s64>(static_cast<s32>(index32));
    return static_cast<u64>(member) * static_cast<u64>(index) + baseAddress;
}

TargetSize CalcTargetDimensions(u16 width, u16 height, u16 targetType, u8 level) {
    const u32 shift = static_cast<u32>(level) & 31u;
    const u32 ws = static_cast<u32>(width) >> shift;
    const u32 wi = ws > 1u ? ws : 1u;
    const u32 h0 = targetType == kTarget2DArray ? static_cast<u32>(height) : 1u;
    const u32 hs = static_cast<u32>(height) >> shift;
    const u32 hi = h0 > hs ? h0 : hs;
    return {wi, hi};
}

ViewportBounds CalcViewportBounds(f32 width, f32 height, sead::DeviceRotation viewportMode) {
    ViewportBounds vp{};
    vp.x0 = FLT_MAX;
    vp.y0 = FLT_MAX;
    vp.x1 = -FLT_MAX;
    vp.y1 = -FLT_MAX;
    vp.mode = viewportMode;
    vp.depthNear = 0.0f;
    vp.depthFar = 1.0f;

    const u32 mode = static_cast<u32>(viewportMode);
    if (mode == 0u || (mode - 3u) < 3u) {
        if (!(width > 0.0f)) {
            vp.x0 = width;
            vp.x1 = 0.0f;
        } else {
            vp.x0 = 0.0f;
            vp.x1 = width;
        }
        vp.y0 = nn::util::Min(height, 0.0f);
        vp.y1 = nn::util::Max(height, 0.0f);
    } else if ((mode - 1u) < 2u) {
        vp.x0 = nn::util::Min(height, 0.0f);
        vp.x1 = nn::util::Max(height, 0.0f);
        vp.y0 = nn::util::Min(width, 0.0f);
        vp.y1 = nn::util::Max(width, 0.0f);
    }
    return vp;
}

}  // namespace agl
