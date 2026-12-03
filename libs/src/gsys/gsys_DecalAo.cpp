#include "gsys/gsys_DecalAo.h"

#include <algorithm>

#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureDraw.h"
#include "engine/engine_Calls.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

namespace {

using agl::record::AllocateTexture;
using engine::TexturePlace;

constexpr u32 kTargetWrites = 2;
constexpr u32 kKeep = 1;   // BeginTargets' flag (meaning U)

void WaitForTexture(agl::DrawHolder& holder, const agl::RegisteredTextureData& texture) {
    agl::record::Barrier(holder, reinterpret_cast<const agl::record::BarrierTarget&>(texture), {kTargetWrites});
}

agl::DynamicTextureDesc MakeDesc(const char* pName, u32 format, u32 size) {
    agl::DynamicTextureDesc desc;
    desc.pName = pName;
    desc.format = format;
    desc.width = size;
    desc.height = size;
    return desc;
}

/// What the layer's draws share: one target and the sampler of the texture that is read
class LayerDraws {
public:
    LayerDraws(agl::DrawHolder& holder, const agl::UniformBlock& block) : m_Holder(holder), m_Block(block), m_Sampler(true) {
        m_Buffer.buffer.SetRenderTargetColor(0, &m_Target.Get());
    }

    void SetSize(u32 size) { m_Buffer.SetSize({static_cast<f32>(size), static_cast<f32>(size)}); }
    void ShowTarget(const agl::RegisteredTextureData& texture, u32 layer) {
        reinterpret_cast<agl::TargetData&>(m_Target.Get()).Show(texture, 0, layer);
    }
    void ShowTarget(void* pTexture) { m_Target.SetTexture(pTexture); }
    void ShowSource(void* pTexture) { m_Sampler.Set(pTexture); }

    void DrawShape(const agl::ShaderProgram& program) {
        Begin();
        agl::DrawState state;
        agl::record::Initialize(state);
        state.depthTest = 0;
        state.depthWrite = 0;
        state.flags &= ~1u;
        state.colorMask |= 0xf;
        agl::record::Apply(m_Holder, state);
        agl::record::BindProgram(m_Holder, program);
        m_Sampler.Bind(m_Holder, program, 0);
        agl::record::ResolveProgram(program.state.lock, program);
        agl::record::BindBlock(m_Holder, m_Block, program.GetUniformBlockLocation(0), 0);
        const agl::VertexArray& shape = agl::record::GetShapeVertexArrays().sphere;
        agl::record::BindVertexStates(m_Holder, shape);
        agl::record::BindVertexBuffers(m_Holder, shape);
        const auto& mesh = reinterpret_cast<const agl::IndexStream&>(agl::record::GetShapeMeshes().sphere);
        agl::record::DrawIndices(m_Holder, mesh, mesh.primitive, 1);
        End();
    }

    /// One direction of the blur (f_809ebf80)
    void DrawBlur(u32 width, bool isFirst) {
        constexpr s32 kProgram_Blur = 16;
        constexpr u32 kUnkBit = 1;
        Begin();
        agl::record::TextureDraw draw;
        draw.pSampler = &reinterpret_cast<agl::TextureSamplerData&>(m_Sampler.Get());
        draw.pViewport = &m_Buffer.viewport;
        draw.pScale = static_cast<const f32*>(engine::GetAddresses().pBlitUnkA);      // 1, 1
        draw.pPosition = static_cast<const f32*>(engine::GetAddresses().pBlitUnkB);   // 0, 0
        const u32 variation = (isFirst ? 2u : 0u) | width << 2 | kUnkBit;
        const agl::ShaderProgram& program = *agl::record::GetSystemProgram(kProgram_Blur).pVariations->GetVariation(variation);
        agl::record::BindProgram(m_Holder, program);
        agl::record::DrawTexture(m_Holder, program, draw);
        End();
    }

private:
    void Begin() {
        agl::record::BeginTargets(m_Holder, m_Buffer.buffer, kKeep);
        agl::record::SetViewport(m_Holder, m_Buffer.viewport, m_Buffer.buffer);
    }
    void End() {
        agl::record::PopTarget(m_Holder);
        WaitForTexture(m_Holder, agl::record::GetShown(m_Target.Get()));
    }

    agl::DrawHolder& m_Holder;
    const agl::UniformBlock& m_Block;
    agl::record::Sampler m_Sampler;
    agl::record::LocalColorTarget m_Target;
    agl::record::LocalBuffer m_Buffer;
};

}  // namespace

void DecalAo::Draw(agl::DrawHolder& holder) {
    if ((flags & 1) == 0 || drawCount++ != 0) return;
    for (s32 i = 0; i < itemCount; ++i) {
        DecalAoItem& item = *ppItems[i];
        if ((item.flags & DecalAoItem::Flags_Pending) != DecalAoItem::Flags_Pending) continue;
        item.flags &= ~DecalAoItem::Flag_Draw;
        void* pDepth = DrawDepth(holder, item);
        DrawLayer(holder, item, pDepth);
        agl::record::FreeTexture(pDepth);
    }
}

void* DecalAo::DrawDepth(agl::DrawHolder& holder, DecalAoItem& item) {
    constexpr u32 kSize = 0x100;
    constexpr u32 kFormat = 0x5c;
    constexpr u8 kWrap = 7;
    constexpr u32 kDirty_Wrap = 1u << 1;
    constexpr u32 kDepthBit = 1u << 8;
    constexpr usize kVirtual_Begin = 0x18 / 8;
    constexpr usize kVirtual_Draw = 0x20 / 8;
    const engine::Calls& calls = engine::GetCalls();
    void* pDepth = &AllocateTexture(holder, MakeDesc("decalAoTmp", kFormat, kSize), TexturePlace::DecalDepth);
    const agl::record::ShownTexture& texture = agl::record::GetShown(pDepth);
    depthTarget.Show(texture, depthTarget.level, depthTarget.layer);
    buffer.SetRenderTargetDepth(&reinterpret_cast<agl::RenderTargetDepth&>(depthTarget));
    buffer.SetRenderTargetColor(0, nullptr);
    constexpr auto kExtent = static_cast<f32>(kSize);
    buffer.SetVirtualSize(kExtent, kExtent);
    buffer.SetPhysicalArea(0.0f, 0.0f, kExtent, kExtent);
    depth.Show(texture);
    for (u8& wrap : depth.desc.wrap) wrap = kWrap;
    depth.dirty |= kDirty_Wrap;

    agl::Viewport viewport;
    viewport.vtable = reinterpret_cast<u64>(engine::GetAddresses().pViewportVtable) + agl::kVirtualTableHeader;
    viewport.bounds = agl::CalcViewportBounds(kExtent, kExtent, *static_cast<const s32*>(engine::GetAddresses().pViewportMode));
    agl::RenderBufferClearValues values;
    for (auto& color : values.colors) color[3] = 1.0f;
    values.depth = 1.0f;
    agl::record::SetUpTargets(holder, buffer, viewport, kDepthBit, kDepthBit, values);
    agl::record::SetViewport(holder, viewport, buffer);
    calls.decal_item_begin(engine::GetVirtual(&item, kVirtual_Begin), &item);
    calls.decal_item_draw(engine::GetVirtual(&item, kVirtual_Draw), &item, &holder, &buffer, &viewport);
    agl::record::PopTarget(holder);
    WaitForTexture(holder, depthTarget.texture);
    return pDepth;
}

void DecalAo::DrawLayer(agl::DrawHolder& holder, DecalAoItem& item, void* pDepth) {
    constexpr u32 kFormat = 0x1e;
    constexpr s32 kProgram_Shape = 170;
    constexpr u32 kMaxBlurWidth = 5;
    constexpr u32 kColorMaskRgb = 7;
    LayerDraws draws(holder, item.block);
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.flags &= ~1u;
    state.colorMask = (state.colorMask & ~0xfu) | kColorMaskRgb;
    agl::record::Apply(holder, state);

    const u32 size = std::max<u32>(texture.shape.width, 1);
    const u32 half = size >> 1;
    draws.SetSize(half);
    void* pA = &AllocateTexture(holder, MakeDesc("DecalTextureDrawer_tmp0", kFormat, half), TexturePlace::DecalTemporaryA);
    void* pB = &AllocateTexture(holder, MakeDesc("DecalTextureDrawer_tmp1", kFormat, half), TexturePlace::DecalTemporaryB);
    const agl::ShaderProgramVariations& variations = *agl::record::GetSystemProgram(kProgram_Shape).pVariations;
    draws.ShowTarget(pB);
    draws.ShowSource(pDepth);
    draws.DrawShape(*variations.pDefault);
    const u32 width = std::min<u32>(static_cast<u32>(item.blurCount), kMaxBlurWidth);
    for (s32 i = 0; i <= item.blurCount; ++i) {
        draws.ShowTarget(pA);
        draws.ShowSource(pB);
        draws.DrawBlur(width, true);
        draws.ShowTarget(pB);
        draws.ShowSource(pA);
        draws.DrawBlur(width, false);
    }

    draws.SetSize(size);
    draws.ShowTarget(texture, item.layer);
    draws.ShowSource(pB);
    const u32 index = variation & 1u;
    draws.DrawShape(variations.pPrograms[index < variations.count ? index : 0]);
    agl::record::FreeTexture(pA);
    agl::record::FreeTexture(pB);
    holder.boundState = 0;
    constexpr u32 kPrimitivesThenTextures = nvn::BarrierBits_OrderPrimitives | nvn::BarrierBits_InvalidateTexture;
    const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
    nvn::GetProcs().CommandBufferBarrier(holder.pCommands, takesL2 ? kPrimitivesThenTextures | nvn::BarrierBits_InvalidateL2Cache
                                                                   : kPrimitivesThenTextures);
}

}  // namespace gsys
