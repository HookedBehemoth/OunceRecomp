#include "tera/tera_NormalMap.h"

#include <algorithm>

#include "nn/util/util_Memory.h"

namespace tera {

NormalMapBlocks CalcNormalMapBlocks(f32 scale, u16 outputWidth, u16 inputWidth) {
    const u32 ow = outputWidth > 1u ? outputWidth : 1u;
    const u32 iw = inputWidth > 1u ? inputWidth : 1u;
    const f32 fo = static_cast<f32>(ow);
    const f32 fi = static_cast<f32>(iw);
    const f32 r = fo / fi;
    const f32 off = (1.0f - r) * 0.5f;
    const f32 k = 1.0f / (scale * fi);

    NormalMapBlocks b{};
    b.block[0][0] = 1.0f;
    b.block[0][1] = 1.0f;
    b.block[1][0] = r;
    b.block[1][1] = r;
    b.block[1][2] = off;
    b.block[1][3] = off;
    b.block[4][1] = fi;
    b.block[4][2] = k;
    for (f32& v : b.block[5]) v = 1.0f;
    return b;
}

u32 GetNormalMapBlockSlotOffset(u32 blockCount, u32 blockIndex) {
    return blockCount > blockIndex ? 0x10u * blockIndex : 0u;
}

NormalMapPassPlan BuildNormalMapPassPlan(const NormalMapPassInput& input) {
    NormalMapPassPlan plan{};
    const u32 outW = input.outputWidth > 1u ? input.outputWidth : 1u;
    if (input.formatFlag == 1u) {
        plan.useTempTarget = true;
        plan.tempTargetDesc.width = outW;
        plan.tempTargetDesc.height = outW;
    }

    plan.blocks = CalcNormalMapBlocks(input.scale, input.outputWidth, input.inputWidth);
    if (input.pSlotWords) {
        for (u32 k : NormalMapBlockOrder) {
            const s32 slotOffset = input.pSlotWords[GetNormalMapBlockSlotOffset(input.blockCount, k) / 4u];
            if (slotOffset != -1) {
                NormalMapBlockUpdate& upd = plan.updates[plan.updateCount++];
                upd.blockIndex = k;
                upd.slotOffset = slotOffset;
                nn::util::CopyMemory(upd.values, plan.blocks.block[k], sizeof(upd.values));
            }
        }
    }

    if ((input.formatFlag & 1u) != 0 || (input.graphicsFlags & 1u) == 0) {
        if (input.outputLevels != 1u) {
            plan.buildMips = true;
            plan.mipBarrierBits = (input.deviceFlags & 2u) != 0 ? 0x19bu : 0x9bu;
        }
        if (input.formatFlag != 0) {
            plan.copyAndFreeTempTarget = true;
        }
    }
    return plan;
}

u32 CalcMipLevels(u16 width, u16 height, u16 depth, u8 levels, nvn::TextureTarget target, MipLevelDesc* pOut) {
    if (levels < 2u || !pOut) return 0;
    u32 count = 0;
    for (u32 l = 1u; l < levels; ++l) {
        const u32 shift = l & 31u;
        u32 lw = static_cast<u32>(width) >> shift;
        if (lw < 1u) lw = 1u;

        // (a 1D array's height is its layer count, kept; a layered target keeps its layer count, even 0)
        const bool layeredHeight = target == nvn::TextureTarget::Target1dArray;
        const bool layered = target == nvn::TextureTarget::Target2dArray ||
                             target == nvn::TextureTarget::Target2dMultisampleArray ||
                             target == nvn::TextureTarget::TargetCubemap || target == nvn::TextureTarget::TargetCubemapArray;
        const u32 lh = std::max<u32>(layeredHeight ? height : 1u, static_cast<u32>(height) >> shift);
        const u32 layers = std::max<u32>(layered ? depth : 1u, static_cast<u32>(depth) >> shift);

        pOut[count++] = {l, lw, lh, layers, static_cast<f32>(l - 1u)};
    }
    return count;
}

}  // namespace tera
