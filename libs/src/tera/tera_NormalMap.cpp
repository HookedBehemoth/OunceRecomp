#include "tera/tera_NormalMap.h"

#include <algorithm>

#include "agl/agl_CompressedCopy.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureDraw.h"
#include "agl/agl_TextureLevels.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "tera/tera_GroundDraw.h"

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

namespace {

constexpr u8 kHeightKind = 0;

bool IsCompressed(u8 format) {
    constexpr u8 kFirst = 0x30;
    constexpr u8 kLast = 0x59;
    return format >= kFirst && format <= kLast;
}

agl::DynamicTexture& AllocateUncompressed(agl::DrawHolder& holder, u32 size) {
    constexpr u32 kFormat = 0xa;
    agl::DynamicTextureDesc desc;
    desc.pName = "NormalMap";
    desc.format = kFormat;
    desc.width = desc.height = size;
    desc.mipLevels = 0xf;
    desc.unk30 = 4;
    return agl::record::AllocateTexture(holder, desc, engine::TexturePlace::TerrainNormalMap);
}

void DrawFirstLevel(agl::DrawHolder& holder, const agl::RegisteredTextureData& output, const agl::RegisteredTextureData& heights,
                    const NormalMapBlocks& blocks) {
    namespace record = agl::record;
    record::LocalColorTarget target;
    reinterpret_cast<agl::TargetData&>(target.Get()).Show(output, 0, 0);
    record::LocalBuffer buffer;
    buffer.buffer.SetRenderTargetColor(0, &target.Get());
    buffer.SetSize(record::GetSize(target.Get()));
    record::SetViewport(holder, buffer.viewport, buffer.buffer);
    record::BeginTargets(holder, buffer.buffer, 0);

    const agl::ShaderProgram& program = *DrawGlobals::GetInstance()->programs->normal_map->pVariations->pDefault;
    record::BindProgram(holder, program);
    record::Sampler sampler(false);
    sampler.Set(const_cast<agl::RegisteredTextureData*>(&heights));
    auto& data = reinterpret_cast<agl::TextureSamplerData&>(sampler.Get());
    constexpr u32 kDirty_Filter = 4;
    data.desc.magFilter = 0;
    data.desc.minFilter = 0;
    data.desc.mipFilter = 1;
    data.dirty |= kDirty_Filter;
    sampler.Bind(holder, program, 0);
    for (u32 i : NormalMapBlockOrder) record::SetConstant(holder, program, i, blocks.block[i], sizeof blocks.block[i]);

    record::BindVertexStates(holder, record::GetShapeVertexArrays().screenQuad);
    record::BindVertexBuffers(holder, record::GetShapeVertexArrays().screenQuad);
    const auto& indices = reinterpret_cast<const agl::IndexStream&>(record::GetShapeMeshes().screenQuad);
    record::DrawIndices(holder, indices, indices.primitive, 1);
    record::PopTarget(holder);
    record::Barrier(holder, buffer.buffer, {nn::gfx::BarrierBit_OrderFragments});
}

void WaitForFirstLevel(agl::DrawHolder& holder) {
    u32 bits = nn::gfx::BarrierBit_OrderPrimitives | nn::gfx::BarrierBit_OrderFragments | nn::gfx::BarrierBit_OrderIndirectData |
               nn::gfx::BarrierBit_InvalidateTexture | nn::gfx::BarrierBit_InvalidateZcull;
    const u32 flags = agl::GetRenderManager().barrierFlags;
    if ((flags & agl::RenderManager::BarrierFlag_L2Cache) != 0) bits |= nn::gfx::BarrierBit_InvalidateL2Cache;
    nn::gfx::CommandBuffer(holder.pCommands).Barrier(bits);
}

}  // namespace

void DrawNormalMap(agl::DrawHolder& holder, const agl::RegisteredTextureData& target, const agl::RegisteredTextureData& heights, f32 scale) {
    const bool isCompressed = IsCompressed(target.format);
    void* pAllocated = nullptr;
    if (isCompressed) pAllocated = &AllocateUncompressed(holder, std::max<u32>(target.shape.width, 1));
    const agl::RegisteredTextureData& output = isCompressed ? agl::record::GetShown(*static_cast<agl::DynamicTexture*>(pAllocated)) : target;

    DrawFirstLevel(holder, output, heights, CalcNormalMapBlocks(scale, target.shape.width, heights.shape.width));
    if (!isCompressed && (DrawGlobals::GetInstance()->flags & DrawGlobals::Flag_NoNormalMapLevels) != 0) return;
    if (target.shape.levels != 1) {
        WaitForFirstLevel(holder);
        agl::record::DrawTextureLevels(holder, output);
    }
    if (isCompressed) {
        agl::record::CompressTextureLevels(holder, output, target);
        agl::record::FreeTexture(pAllocated);
    }
}

bool NormalMapResource::Draw(agl::DrawHolder& holder, const agl::RegisteredTextureData& target, const Resource* const* resources) const {
    for (; *resources != nullptr; resources++) {
        const Resource& resource = **resources;
        if (resource.kind != kHeightKind) continue;
        if ((resource.flags & static_cast<u32>(ResourceFlag::kUnk13)) == 0) return false;
        DrawNormalMap(holder, target, reinterpret_cast<const agl::RegisteredTextureData&>(resource.data->map0_offset), m_HeightScale);
        return true;
    }
    return false;
}

}  // namespace tera
