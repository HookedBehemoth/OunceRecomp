#include "gsys/gsys_DecalAo.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureDraw.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace gsys {

namespace {

using agl::record::AllocateTexture;
using engine::TexturePlace;

constexpr u32 kTargetWrites = 2;
constexpr u32 kKeep = 1;   // BeginTargets' flag (meaning U)

void WaitForTexture(agl::DrawHolder& holder, const agl::TextureData& texture) {
    agl::record::Barrier(texture, holder, {kTargetWrites});
}

agl::DynamicTextureDesc MakeDesc(const char* pName, agl::TextureFormat format, u32 size) {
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
    void ShowTarget(const agl::TextureData& texture, u32 layer) {
        m_Target.Get().Show(texture, 0, layer);
    }
    void ShowTarget(void* pTexture) { m_Target.SetTexture(pTexture); }
    void ShowSource(void* pTexture) { m_Sampler.Set(pTexture); }

    void DrawShape(const agl::ShaderProgram& program) {
        Begin();
        agl::DrawState state;
        agl::record::Initialize(state);
        state.depthTest = 0;
        state.depthWrite = 0;
        state.flags &= ~nn::util::ToUnderlying(agl::DrawState::BlendTarget::Target0);
        state.colorMask |= nn::gfx::ChannelMask_Rgba;
        agl::record::Apply(state, m_Holder);
        agl::record::BindProgram(program, m_Holder);
        m_Sampler.Bind(m_Holder, program, 0);
        agl::record::ResolveProgram(program.state.lock, program);
        agl::record::BindBlock(m_Block, m_Holder, program.GetUniformBlockLocation(0), 0);
        const agl::VertexArray& shape = agl::record::GetShapeVertexArrays().quadPositions;
        agl::record::BindVertexStates(shape, m_Holder);
        agl::record::BindVertexBuffers(shape, m_Holder);
        const auto& mesh = agl::record::GetShapeMeshes().quad.triangles;
        agl::record::DrawIndices(mesh, m_Holder, mesh.primitive, 1);
        End();
    }

    /// One direction of the blur
    void DrawBlur(u32 width, bool isFirst) {
        Begin();
        agl::record::TextureDraw draw;
        draw.pSampler = &m_Sampler.Get();
        draw.pViewport = &m_Buffer.viewport;
        draw.pScale = engine::pUnitScale;      // 1, 1
        draw.pPosition = engine::pZeroPosition;   // 0, 0
        agl::record::DrawBlur(m_Holder, draw, width, isFirst);
        End();
    }

private:
    void Begin() {
        agl::record::BeginTargets(m_Buffer.buffer, m_Holder, kKeep);
        agl::record::SetViewport(m_Buffer.viewport, m_Holder, m_Buffer.buffer);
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
        if (!NN_UTIL_HAS_ALL(item.flags, DecalAoItem::Flags_Pending)) continue;
        item.flags = item.flags & ~DecalAoItemFlag::Draw;
        void* pDepth = DrawDepth(holder, item);
        DrawLayer(holder, item, pDepth);
        agl::record::FreeTexture(pDepth);
    }
}

void* DecalAo::DrawDepth(agl::DrawHolder& holder, DecalAoItem& item) {
    constexpr u32 kSize = 0x100;
    constexpr u8 kWrap = 7;
    constexpr u32 kDirty_Wrap = 1u << 1;
    constexpr u32 kDepthBit = 1u << 8;
    void* pDepth = &AllocateTexture(holder, MakeDesc("decalAoTmp", agl::TextureFormat::D32_Float, kSize), TexturePlace::DecalDepth);
    const agl::record::ShownTexture& texture = agl::record::GetShown(pDepth);
    depthTarget.Show(texture, depthTarget.level, depthTarget.layer);
    buffer.SetRenderTargetDepth(&depthTarget);
    buffer.SetRenderTargetColor(0, nullptr);
    constexpr auto kExtent = static_cast<f32>(kSize);
    buffer.SetVirtualSize(kExtent, kExtent);
    buffer.SetPhysicalArea(0.0f, 0.0f, kExtent, kExtent);
    depth.Show(texture);
    for (u8& wrap : depth.desc.wrap) wrap = kWrap;
    depth.dirty |= kDirty_Wrap;

    const agl::Viewport viewport = agl::record::MakeViewport(kExtent, kExtent);
    agl::RenderBufferClearValues values;
    for (auto& color : values.colors) color[3] = 1.0f;
    values.depth = 1.0f;
    agl::record::SetUpTargets(buffer, holder, viewport, kDepthBit, kDepthBit, values);
    agl::record::SetViewport(viewport, holder, buffer);
    item.BeginDraw();
    item.Draw(holder, buffer, viewport);
    agl::record::PopTarget(holder);
    WaitForTexture(holder, depthTarget.texture);
    return pDepth;
}

void DecalAo::DrawLayer(agl::DrawHolder& holder, DecalAoItem& item, void* pDepth) {
    constexpr u32 kMaxBlurWidth = 5;
    constexpr u32 kColorMaskRgb = 7;
    LayerDraws draws(holder, item.block);
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.flags &= ~1u;
    state.colorMask = (state.colorMask & ~0xfu) | kColorMaskRgb;
    agl::record::Apply(state, holder);

    const u32 size = nn::util::Max<u32>(texture.shape.width, 1);
    const u32 half = size >> 1;
    draws.SetSize(half);
    void* pA = &AllocateTexture(holder, MakeDesc("DecalTextureDrawer_tmp0", agl::TextureFormat::R8_G8_B8_A8_Unorm, half), TexturePlace::DecalTemporaryA);
    void* pB = &AllocateTexture(holder, MakeDesc("DecalTextureDrawer_tmp1", agl::TextureFormat::R8_G8_B8_A8_Unorm, half), TexturePlace::DecalTemporaryB);
    const agl::ShaderProgramVariations& variations = agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::DecalTextureDrawer);
    draws.ShowTarget(pB);
    draws.ShowSource(pDepth);
    draws.DrawShape(*variations.pDefault);
    const u32 width = nn::util::Min<u32>(static_cast<u32>(item.blurCount), kMaxBlurWidth);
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
    holder.boundState = nullptr;
    constexpr u32 kPrimitivesThenTextures = nn::gfx::BarrierBit_OrderPrimitives | nn::gfx::BarrierBit_InvalidateTexture;
    const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
    nn::gfx::CommandBuffer(holder.pCommands).Barrier(takesL2 ? kPrimitivesThenTextures | nn::gfx::BarrierBit_InvalidateL2Cache
                                                                   : kPrimitivesThenTextures);
}

}  // namespace gsys
