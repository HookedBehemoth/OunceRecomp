#include "agl/agl_OcclusionDepth.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

#include "agl/agl_DrawContext.h"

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
    const u32 member = (size + align - 1u) & (0u - align);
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

ViewportBounds CalcViewportBounds(f32 width, f32 height, s32 viewportMode) {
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
        vp.y0 = std::min(height, 0.0f);
        vp.y1 = std::max(height, 0.0f);
    } else if ((mode - 1u) < 2u) {
        vp.x0 = std::min(height, 0.0f);
        vp.x1 = std::max(height, 0.0f);
        vp.y0 = std::min(width, 0.0f);
        vp.y1 = std::max(width, 0.0f);
    }
    return vp;
}

OcclusionDepthPlan BuildOcclusionDepthPlan(const OcclusionDepthInput& in) {
    OcclusionDepthPlan plan{};
    const u32 rawW = in.gridX << 3;
    const u32 rawH = in.gridY << 3;
    const TargetSize sz = CalcTargetDimensions(static_cast<u16>(rawW), static_cast<u16>(rawH), 1u, 0u);
    plan.targetWidth = sz.width;
    plan.targetHeight = sz.height;
    plan.hasColourTarget = in.enableColourTarget;
    plan.viewport = CalcViewportBounds(static_cast<f32>(sz.width), static_cast<f32>(sz.height), in.viewportMode);
    plan.clearMask = 0x100u + (plan.hasColourTarget ? 1u : 0u);
    plan.clearDepth = 1.0f;

    if (in.enableOccluderDraw && in.quadIndexCount != 0u) {
        plan.drawOccluder = true;
        const u32 n = in.gridY * in.gridX;
        plan.occluderInstanceCount = n < 2u ? 1u : n;
        plan.occluderSlot = in.resultSlot;
    }
    return plan;
}

OcclusionQueryPlan BuildOcclusionQueryPlan(const OcclusionQueryInput& in,
                                           OcclusionQueryDraw* pOutDraws,
                                           u32 maxDraws) {
    OcclusionQueryPlan plan{};
    if (!in.hasQuerySet) {
        plan.queryStatusFlags = 0u;
        return plan;
    }
    if ((in.queryFlags & 3u) != 3u) {
        plan.queryStatusFlags = 2u;
        return plan;
    }

    plan.run = true;
    plan.depthTest = true;
    plan.depthWrite = false;
    plan.depthClamp = true;
    plan.colorWriteMask = in.colourTarget ? 0xfu : 0u;

    const u16 viewMask = static_cast<u16>(1u << (static_cast<u32>(in.view) & 31u));
    const s32 count = static_cast<s32>(in.queryCount);
    u32 drawn = 0u;
    for (s32 i = 0; i < count; ++i) {
        const OcclusionQueryEntry& e = in.pEntries[i];
        if ((e.viewMask & viewMask) == 0u) continue;
        if (!e.isDefaultTest) ++plan.nonDefaultCount;
        if (!e.isDefaultProgram) ++plan.nonDefaultCount;
        if (!e.isDefaultBind) ++plan.nonDefaultCount;
        if (!e.isDefaultDraw) ++plan.nonDefaultCount;

        const u32 kind = e.kind <= 2u ? static_cast<u32>(e.kind) : 0u;
        const bool hasMesh = e.isDefaultDraw && in.pUnitMeshCounts && in.pUnitMeshCounts[kind] != 0u;
        const u32 k = static_cast<u32>(e.reportC) * static_cast<u32>(e.reportF);
        const u32 markIdx = k < e.markCount ? k : 0u;
        const u64 repAddr = e.reportAddress + static_cast<u64>(k) * 0x20ull;

        if (pOutDraws && drawn < maxDraws) {
            pOutDraws[drawn] = {static_cast<u32>(i), kind, hasMesh, markIdx, repAddr};
        }
        ++drawn;
    }
    plan.drawCount = drawn;
    plan.queryStatusFlags = drawn != 0u ? 6u : 2u;
    return plan;
}

}  // namespace agl
