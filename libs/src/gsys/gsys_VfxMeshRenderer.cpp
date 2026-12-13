// gsys' two renderers of effects that draw one mesh for all particles: the volumes, and the radial blur's amount (its
// resource, renderer and draw).
#include "gsys/gsys_VfxMeshRenderer.h"

#include <memory>
#include <cstring>

#include "../vfx/vfx_RendererResources.h"
#include "../vfx/vfx_PrimitiveDrawInfo.h"
#include "agl/agl_RecordSampler.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_System.h"

namespace gsys {
namespace {

/// The scene's radial blur record the effect's values go to, and that its draw asks for (the first view's)
ColorCopyPass::EndTargets::View& GetRadialBlurView() {
    const auto& scene = *reinterpret_cast<const ColorCopyPass*>(static_cast<EnvPlayer*>(hr_pWorld)->pScene);
    return *scene.pEndTargets->ppViews[0];
}

/// The renderer of the radial blur (vtable g_84b3de50): its values, then the mesh
class RadialBlurRenderer final : public nn::vfx::Renderer {
public:
    bool OnCreate(nn::vfx::RendererResource& resource, nn::vfx::RendererCreateInfo&) override {   // f_82bec8b0
        m_pPrimitive = static_cast<nn::vfx::MeshResource&>(resource).pPrimitive;
        return true;
    }
    bool OnStart(nn::vfx::RendererStartInfo&) override;            // f_82bec8d0
    void OnCalc(f32, nn::vfx::RendererCalcInfo&) override;           // f_80af4440
    bool OnParticleInit(nn::vfx::ParticleAccessor&, nn::vfx::ParticleInitInfo&) override { return true; }   // f_80c973c0
    void OnParticleKill(nn::vfx::ParticleAccessor&, nn::vfx::ParticleKillInfo& info) override {   // f_82bec9a0
        info.userData = 0;
    }
    bool HasStartEvent() const override { return true; }          // f_82bec9b0
    bool HasCalcEvent() const override { return true; }           // f_82bec9c0
    bool HasParticleInitEvent() const override { return true; }   // f_82bec9d0
    bool HasParticleCalcEvent() const override { return true; }   // f_82bec9e0
    bool HasParticleKillEvent() const override { return true; }   // f_82bec9f0
    void Draw(nn::gfx::CommandBuffer* pCmd, nn::vfx::RenderInfo& info) override {   // f_805e5bd0
        if (!SetupDraw(pCmd, info)) return;
        DrawVfxRadialBlur(*this, pCmd, info);
    }

    const nn::vfx::Primitive* GetPrimitive() const { return m_pPrimitive; }   // null: a quad

private:
    const nn::util::Float2* m_pInnerEllipseScale = nullptr;    // +0x1a0
    nn::vfx::Float2ChannelRef m_InnerEllipseOffset{};          // +0x1a8
    const nn::util::Float2* m_pPolarTexScale = nullptr;        // +0x1c0
    const f32* m_pSamplePixelScale = nullptr;                  // +0x1c8
    nn::util::Float2* m_pFrameBufferResolution = nullptr;      // +0x1d0: written for the shader
    nn::vfx::Primitive* m_pPrimitive = nullptr;                // +0x1d8: the resource's mesh

    friend struct RadialBlurRendererLayout;
};

struct RadialBlurRendererLayout {
    static_assert(NN_OFFSETOF(RadialBlurRenderer, m_pInnerEllipseScale) == 0x1a0);
    static_assert(NN_OFFSETOF(RadialBlurRenderer, m_InnerEllipseOffset) == 0x1a8);
    static_assert(NN_OFFSETOF(RadialBlurRenderer, m_pPolarTexScale) == 0x1c0);
    static_assert(NN_OFFSETOF(RadialBlurRenderer, m_pFrameBufferResolution) == 0x1d0);
    static_assert(NN_OFFSETOF(RadialBlurRenderer, m_pPrimitive) == 0x1d8);
    static_assert(sizeof(RadialBlurRenderer) == 0x1e0);
};

bool RadialBlurRenderer::OnStart(nn::vfx::RendererStartInfo&) {
    FindFloat2(&m_pInnerEllipseScale, "InnerEllipseScale");
    FindFloat2Channel(&m_InnerEllipseOffset, "InnerEllipseOffset");
    FindFloat(&m_pSamplePixelScale, "SamplePixelScale");
    FindFloat2(&m_pPolarTexScale, "PolarTexScale");
    FindWritableFloat2(&m_pFrameBufferResolution, "FrameBufferResolution");
    return true;
}

// The first frame view's size for the shader, then the effect's values into the scene's radial blur record: a polar
// scale not above 0 is 1, 1. (The engine reads every value unchecked: one missing here leaves the record as it is)
void RadialBlurRenderer::OnCalc(f32, nn::vfx::RendererCalcInfo&) {
    constexpr f32 kSamplePixelScale = 0.4f;
    const RmModelScene& scene = **s_pRmRoot->ppMainScene;
    const auto& views = *reinterpret_cast<const VfxViewSet*>(scene.pFrameViewRecords);
    const nn::util::Float2 resolution = views.GetRecord(0).viewportSlots[0].viewport.GetSize();
    if (m_pFrameBufferResolution != nullptr) *m_pFrameBufferResolution = resolution;
    if (m_InnerEllipseOffset.pAnimation == nullptr || m_pInnerEllipseScale == nullptr || m_pPolarTexScale == nullptr ||
        m_pSamplePixelScale == nullptr) {
        return;
    }
    const nn::util::Float2 offset = m_InnerEllipseOffset.Evaluate({m_pEmitter, 0});
    ColorCopyPass::EndTargets::View& view = GetRadialBlurView();
    view.innerEllipseScale[0] = m_pInnerEllipseScale->x;
    view.innerEllipseScale[1] = m_pInnerEllipseScale->y;
    view.polarTexScale[0] = m_pPolarTexScale->x;
    view.polarTexScale[1] = m_pPolarTexScale->y;
    view.innerEllipseOffset[0] = offset.x;
    view.innerEllipseOffset[1] = offset.y;
    view.samplePixelScale = *m_pSamplePixelScale * kSamplePixelScale;
    if (m_pPolarTexScale->x <= 0.0f || m_pPolarTexScale->y <= 0.0f) {
        view.polarTexScale[0] = 1.0f;
        view.polarTexScale[1] = 1.0f;
    }
}

/// Its resource (vtable g_84b3da88): a gsys mesh resource
class RadialBlurResource final : public nn::vfx::MeshResource {
public:
    using nn::vfx::RendererResource::Init;
    bool Init(const char* pName, nn::vfx::RendererResourceInitInfo& info) override {   // f_80881980
        return InitMesh(*reinterpret_cast<const nn::vfx::RendererData*>(pName), info);
    }
    void Finalize(const nn::vfx::RendererFinalizeInfo& info) override { FinalizeMesh(info); }   // f_82bec680
    std::string_view GetName() const override { return pData->pTypeName; }
    nn::vfx::EmitterOwner* GetOwner() const override { return pOwner; }
    s32 GetModuleCount() override { return modules.count; }
    nn::vfx::DrawModuleResource* GetModule(s32 index) override {
        return index >= 0 && index < modules.count ? modules.pItems[index] : nullptr;
    }
    bool HasVariation(s32 variation) const override { return variationIndex[variation] != -1; }
    s32 GetDrawPass() const override { return pDrawPass != nullptr ? *pDrawPass : 0; }   // (the engine's reads it)
    bool IsReady() const override {
        return pData != nullptr && nn::util::HasAny(pData->flags, nn::vfx::RendererDataFlag::Ready);
    }
    nn::vfx::AlignedSize GetRendererSize() override { return {sizeof(RadialBlurRenderer), 8}; }

    // In the emitter's memory, else from the sets' heap (f_80c31dc0)
    nn::vfx::Renderer* CreateRenderer(nn::vfx::RendererCreateInfo& info) override {
        void* pMemory = nullptr;
        if (info.pAllocator != nullptr) {
            const nn::vfx::AlignedSize size = GetRendererSize();
            pMemory = info.pAllocator->Allocate(size.size, size.alignment);
        } else {
            pMemory = info.pContext->GetHostSetHeap()->Allocate(sizeof(RadialBlurRenderer), 8);
        }
        if (pMemory == nullptr) return nullptr;
        std::memset(pMemory, 0, sizeof(RadialBlurRenderer));
        RadialBlurRenderer* pRenderer = std::construct_at(static_cast<RadialBlurRenderer*>(pMemory));
        return pRenderer->Init(*this, info) ? pRenderer : nullptr;
    }
};

/// The blur's small texture: around its angle it repeats
void BindBlurTexture(void* pTexture, VfxGfxContext& context) {
    constexpr s32 kSlot = 21;
    constexpr u8 kLinear = 1;
    constexpr u8 kNoMip = 0;
    constexpr u8 kRepeat = 1;
    constexpr u8 kClamp = 7;
    agl::record::Sampler sampler(true);
    sampler.Set(pTexture);
    auto& data = sampler.Get();
    data.desc.magFilter = data.desc.minFilter = kLinear;
    data.desc.mipFilter = kNoMip;
    data.desc.wrap[0] = kRepeat;
    data.desc.wrap[1] = data.desc.wrap[2] = kClamp;
    data.dirty |= ShadowTextureSampler::Dirty_Filter | ShadowTextureSampler::Dirty_Wrap;
    data.Refresh();
    const u64 handle = data.GetHandle();
    NvnCommandBufferObject* pCmd = context.commandBuffer.GetNativeCommandBuffer();
    nn::gfx::CommandBuffer cmd(pCmd);
    for (const agl::ShaderStage stage : {agl::ShaderStage::Vertex, agl::ShaderStage::Fragment, agl::ShaderStage::Compute}) {
        cmd.BindTexture(static_cast<u32>(stage), kSlot, handle);
    }
}

}  // namespace

void BindVfxMeshResource(const nn::vfx::RendererResource& resource, const nn::vfx::Primitive* pOverride,
                         nn::gfx::CommandBuffer* pCmd, nn::vfx::RenderInfo& info) {
    constexpr u32 kAllStages = 0x1ff;
    const auto& mesh = static_cast<const nn::vfx::MeshResource&>(resource);
    const s8 variationIndex = mesh.variationIndex[info.variation];
    if (variationIndex < 0) return;
    const nn::vfx::VariationRecord& variation = mesh.variations.pItems[variationIndex];
    const nn::vfx::Emitter& emitter = *info.pEmitter;

    pCmd->SetShader(variation.pShader, kAllStages);
    nn::vfx::BindRenderState(pCmd, &mesh.states.blendState, &mesh.states.depthStencilState, &mesh.states.rasterizerState);
    nn::vfx::BindEmitterC14Buffers(pCmd, info, variation, info.drawPass);
    emitter.GetBuffer288()->BindSlots(pCmd, variation.emitterBlock288, variation.emitterBlock288.kind,
                                      emitter.IsCpuEmitter() ? info.drawPass : 0);
    const nn::vfx::VertexBufferSlot& particles = mesh.particleBlocks.pItems[variationIndex];
    if (particles.vertexSlot >= 0) {
        if (particles.kind == nn::vfx::BufferKind_Storage) {
            emitter.GetParticleBuffer()->BindStorageBuffer(pCmd, particles.vertexSlot, nn::gfx::ShaderStage_Vertex, info.drawPass);
        } else if (particles.kind == nn::vfx::BufferKind_Uniform) {
            emitter.GetParticleBuffer()->BindConstantBuffer(pCmd, particles.vertexSlot, nn::gfx::ShaderStage_Vertex, info.drawPass);
        }
    }
    if (variation.vertexState.IsPresent()) pCmd->SetVertexState(&variation.vertexState);
    nn::vfx::BindVertexBuffers(pCmd, variation, pOverride != nullptr ? pOverride : mesh.pPrimitive, info);
}

void DrawVfxRadialBlur(const nn::vfx::Renderer& renderer, nn::gfx::CommandBuffer* pCmd, nn::vfx::RenderInfo& info) {
    const nn::vfx::CameraBlock& camera = *info.pCamera;
    if (camera.method != VfxDrawMethod_RadialBlur) return;
    ColorCopyPass::EndTargets::View& view = GetRadialBlurView();
    view.isWanted = 1;
    if (view.pTexture == nullptr) return;
    BindBlurTexture(view.pTexture, *static_cast<VfxGfxContext*>(camera.pGfxContext));

    const nn::vfx::Primitive* pOverride = renderer.FindModulePrimitive(info);
    const s32 count = info.pEmitter->GetLiveCount();
    if (count <= 0) return;
    const nn::vfx::Primitive* pPrimitive = static_cast<const RadialBlurRenderer&>(renderer).GetPrimitive();
    nn::vfx::DrawPrimitive(pCmd, pOverride != nullptr ? pOverride : pPrimitive, count, 0, info);
}

nn::vfx::RendererResource* CreateVfxRadialBlurResource(nn::vfx::InitContext* pContext) {
    if (pContext == nullptr || pContext->GetHostSetHeap() == nullptr) return nullptr;
    void* pMemory = pContext->GetHostSetHeap()->Allocate(sizeof(RadialBlurResource), alignof(RadialBlurResource));
    return pMemory != nullptr ? std::construct_at(static_cast<RadialBlurResource*>(pMemory)) : nullptr;
}

}  // namespace gsys
