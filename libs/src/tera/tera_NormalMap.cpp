#include "nn/util/util_MinMax.h"
#include "tera/tera_NormalMap.h"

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

agl::DynamicTexture& AllocateUncompressed(agl::DrawHolder& holder, u32 size) {
    agl::DynamicTextureDesc desc;
    desc.pName = "NormalMap";
    desc.format = agl::TextureFormat::R8_G8_Unorm;
    desc.width = desc.height = size;
    desc.mipLevels = 0xf;
    desc.flags = agl::DynamicTextureDescFlag::Unk2;
    return agl::record::AllocateTexture(holder, desc, engine::TexturePlace::TerrainNormalMap);
}

void DrawFirstLevel(agl::DrawHolder& holder, const agl::TextureData& output, const agl::TextureData& heights,
                    const NormalMapBlocks& blocks) {
    namespace record = agl::record;
    record::LocalColorTarget target;
    target.Get().Show(output, 0, 0);
    record::LocalBuffer buffer;
    buffer.buffer.SetRenderTargetColor(0, &target.Get());
    buffer.SetSize(record::GetSize(target.Get()));
    record::SetViewport(buffer.viewport, holder, buffer.buffer);
    record::BeginTargets(buffer.buffer, holder, 0);

    const agl::ShaderProgram& program = *System::GetInstance().resources->normal_map->pVariations->pDefault;
    record::BindProgram(program, holder);
    record::Sampler sampler(false);
    sampler.Set(&heights);
    auto& data = sampler.Get();
    constexpr u32 kDirty_Filter = 4;
    data.desc.magFilter = 0;
    data.desc.minFilter = 0;
    data.desc.mipFilter = 1;
    data.dirty |= kDirty_Filter;
    sampler.Bind(holder, program, 0);
    for (GenNormalmapConstant constant : NormalMapBlockOrder) record::SetConstant(holder, program, constant, blocks.block[static_cast<u32>(constant)]);

    record::BindVertexStates(record::GetShapeVertexArrays().screenQuad, holder);
    record::BindVertexBuffers(record::GetShapeVertexArrays().screenQuad, holder);
    const auto& indices = record::GetShapeMeshes().screenQuad.triangles;
    record::DrawIndices(indices, holder, indices.primitive, 1);
    record::PopTarget(holder);
    record::Barrier(buffer.buffer, holder, {nn::gfx::BarrierBit_OrderFragments});
}

void WaitForFirstLevel(agl::DrawHolder& holder) {
    u32 bits = nn::gfx::BarrierBit_OrderPrimitives | nn::gfx::BarrierBit_OrderFragments | nn::gfx::BarrierBit_OrderIndirectData |
               nn::gfx::BarrierBit_InvalidateTexture | nn::gfx::BarrierBit_InvalidateZcull;
    const u32 flags = agl::GetRenderManager().barrierFlags;
    if ((flags & agl::RenderManager::BarrierFlag_L2Cache) != 0) bits |= nn::gfx::BarrierBit_InvalidateL2Cache;
    nn::gfx::CommandBuffer(holder.pCommands).Barrier(bits);
}

}  // namespace

void DrawNormalMap(agl::DrawHolder& holder, const agl::TextureData& target, const agl::TextureData& heights, f32 scale) {
    const bool isCompressed = agl::IsCompressed(target.format);
    void* pAllocated = nullptr;
    if (isCompressed) pAllocated = &AllocateUncompressed(holder, nn::util::Max<u32>(target.shape.width, 1));
    const agl::TextureData& output = isCompressed ? agl::record::GetShown(*static_cast<agl::DynamicTexture*>(pAllocated)) : target;

    DrawFirstLevel(holder, output, heights, CalcNormalMapBlocks(scale, target.shape.width, heights.shape.width));
    if (!isCompressed && NN_UTIL_HAS_ANY(System::GetInstance().flags, SystemFlag::Polishing)) return;
    if (target.shape.levels != 1) {
        WaitForFirstLevel(holder);
        agl::record::DrawTextureLevels(output, holder);
    }
    if (isCompressed) {
        agl::record::CompressTextureLevels(holder, output, target);
        agl::record::FreeTexture(pAllocated);
    }
}

bool NormalMapResource::Draw(agl::DrawHolder& holder, const agl::TextureData& target, const Resource* const* resources) const {
    for (; *resources != nullptr; resources++) {
        const Resource& resource = **resources;
        if (resource.kind != kHeightKind) continue;
        if ((resource.flags & static_cast<u32>(ResourceFlag::kUnk13)) == 0) return false;
        DrawNormalMap(holder, target, reinterpret_cast<const agl::TextureData&>(resource.data->map0_offset), m_HeightScale);
        return true;
    }
    return false;
}

}  // namespace tera
