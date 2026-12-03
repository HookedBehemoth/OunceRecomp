#pragma once

#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "nn/types.h"
#include "nvn/nvn_Enum.h"

namespace tera {

struct Resource;

/// What makes a tile's normal map
class NormalMapResource {
public:
    /// Draws the normal map from the first of the resources (a null ends them) that is a height map; false: none is ready
    bool Draw(agl::DrawHolder& holder, const agl::RegisteredTextureData& target, const Resource* const* resources) const;

private:
    const void* m_Virtuals;
    f32 m_HeightScale;   // +0x8

    friend struct NormalMapLayoutAssert;
};

struct NormalMapLayoutAssert {
    static_assert(NN_OFFSETOF(NormalMapResource, m_HeightScale) == 0x8);
};

/// Draws a normal map from a height map (tera_normalmap_draw)
void DrawNormalMap(agl::DrawHolder& holder, const agl::RegisteredTextureData& target, const agl::RegisteredTextureData& heights, f32 scale);

struct NormalMapBlocks {
    f32 block[6][4] = {};
};

constexpr u32 NormalMapBlockOrder[6] = {3, 4, 5, 0, 1, 2};

struct NormalMapTargetDesc {
    const char* pName = "NormalMap";
    u32 format = 0xau;
    u32 type = 1u;
    u32 width = 0;
    u32 height = 0;
    u32 depth = 1u;
    u32 mips = 0xfu;
    u64 ptr = 0;
    u32 reserved28 = 0;
    u32 reserved2c = 0;
    u32 flags = 4u;
};

struct NormalMapPassInput {
    f32 scale = 1.0f;
    u16 outputWidth = 0;
    u8 outputLevels = 0;
    u8 formatFlag = 0;  // 1 => allocate temporary target
    u16 inputWidth = 0;
    u32 blockCount = 0;
    const s32* pSlotWords = nullptr;  // stride 4 ints (0x10 bytes) per block; -1 => unbound
    u8 graphicsFlags = 0;             // bit 0 clear => build mips even without temporary target
    u32 deviceFlags = 0;              // bit 1 => extended barrier bits
};

struct NormalMapBlockUpdate {
    u32 blockIndex = 0;
    s32 slotOffset = -1;
    f32 values[4] = {};
};

struct NormalMapPassPlan {
    bool useTempTarget = false;
    NormalMapTargetDesc tempTargetDesc{};
    NormalMapBlocks blocks{};
    u32 updateCount = 0;
    NormalMapBlockUpdate updates[6] = {};
    bool buildMips = false;
    u32 mipBarrierBits = 0;
    bool copyAndFreeTempTarget = false;
};

struct MipLevelDesc {
    u32 level = 0;
    u32 width = 0;
    u32 height = 0;
    u32 layers = 0;
    f32 srcLod = 0.0f;
};

NormalMapBlocks CalcNormalMapBlocks(f32 scale, u16 outputWidth, u16 inputWidth);
u32 GetNormalMapBlockSlotOffset(u32 blockCount, u32 blockIndex);
NormalMapPassPlan BuildNormalMapPassPlan(const NormalMapPassInput& input);
u32 CalcMipLevels(u16 width, u16 height, u16 depth, u8 levels, nvn::TextureTarget target, MipLevelDesc* pOut);

}  // namespace tera
