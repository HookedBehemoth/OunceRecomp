// The draw of renderers that the engine made. Of the game's renderer modules two do something in a draw: one makes a mesh,
// one changes the number of instances. The game has one callback object, gsys'.
#include "nn/gfx/gfx_NvnBackend.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_VfxMeshRenderer.h"
#include "nn/vfx/vfx_ModulePrimitive.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_System.h"
#include "nvn/nvn_Enum.h"
#include "nvn/nvn_Procs.h"
#include "vfx_EngineObjects.h"
#include "vfx_PrimitiveDrawInfo.h"
#include "vfx_StripeRenderer.h"

namespace nn::vfx {
namespace {

// The places of the functions in the engine's tables
constexpr usize kModule_PrimitiveOverride = 110;
constexpr usize kModule_InstanceCount = 111;

void CallSort(ParticleSortCallback pFunction, SortRunEntry* pEntries, s32* pCount, ParticleSortArgs* pArgs) {
    engine::GetCalls().vfx_particle_sort(reinterpret_cast<void*>(pFunction), pEntries, pCount, pArgs);
}

/// Binds what the renderer's resource has (the kinds not here have nothing)
void BindResource(nn::gfx::CommandBuffer* pCmd, Renderer& renderer, RenderInfo& info) {
    const RendererResource& resource = *renderer.GetResource();
    nn::gfx::NvnCommandBuffer command(*pCmd);
    switch (GetEngineResourceKind(resource)) {
        case EngineResourceKind::Particle:
            BindEngineParticleResource(static_cast<const ParticleResource&>(resource), pCmd, &renderer, info);
            break;
        case EngineResourceKind::StripeA:
        case EngineResourceKind::StripeB:
        case EngineResourceKind::StripeC:
            BindStripeResource(resource, &command, info);
            break;
        case EngineResourceKind::RadialBlur:
        case EngineResourceKind::Volume:
            gsys::BindVfxMeshResource(resource, renderer.FindEnginePrimitive(info), &command, info);
            break;
        case EngineResourceKind::Other:
            break;
    }
}

}  // namespace

void BindVertexBuffers(nn::gfx::CommandBuffer* pCmd, const VariationRecord& variation, const ModulePrimitive* pOverride,
                       const Primitive* pPrimitive, const RenderInfo& info) {
    if ((pOverride == nullptr && pPrimitive == nullptr) || variation.vertexAttributes.isSetUp != 1) return;
    PrimitiveDrawInfo primitiveInfo;
    SetupPrimitiveDrawInfo(&primitiveInfo, info);
    for (s32 i = 0; i < variation.vertexAttributes.count; ++i) {
        const nn::gfx::VertexAttributeStateInfo& attribute = variation.vertexAttributes.pItems[i];
        if (attribute.location < 0) continue;
        if (pOverride != nullptr) {
            pOverride->BindVertexBuffer(pCmd, attribute.bufferIndex);
        } else {
            // (A renderer's own primitive is always a mesh)
            static_cast<const MeshPrimitive*>(pPrimitive)->MeshPrimitive::BindVertexBuffer(pCmd, attribute.bufferIndex, primitiveInfo);
        }
    }
}

void DrawPrimitive(nn::gfx::CommandBuffer* pCmd, const ModulePrimitive* pOverride, const Primitive* pPrimitive, s32 instanceCount,
                   s32 baseInstance, const RenderInfo& info) {
    if (pOverride != nullptr) {
        pOverride->DrawInstanced(pCmd, instanceCount, baseInstance);
    } else if (pPrimitive != nullptr) {
        PrimitiveDrawInfo primitiveInfo;
        SetupPrimitiveDrawInfo(&primitiveInfo, info);
        static_cast<const MeshPrimitive*>(pPrimitive)->MeshPrimitive::DrawInstanced(pCmd, instanceCount, baseInstance, primitiveInfo);
    } else {
        constexpr s32 kQuadVertexCount = 4;
        nvn::GetProcs().CommandBufferDrawArraysInstanced(pCmd->GetNativeCommandBuffer(),
                                                         static_cast<u32>(nvn::DrawPrimitive::TriangleStrip), 0, kQuadVertexCount,
                                                         baseInstance, instanceCount);
    }
}

ModulePrimitive* Renderer::FindEnginePrimitive(RenderInfo& info) const {
    for (const u8 index : m_ModuleLists[static_cast<u8>(ModuleSlot::PrimitiveOverride)]) {
        Module* pModule = m_ppModules[index];
        void* pPrimitive = engine::GetCalls().vfx_object_find(engine::GetVirtual(pModule, kModule_PrimitiveOverride), pModule, &info);
        if (pPrimitive != nullptr) return static_cast<ModulePrimitive*>(pPrimitive);
    }
    return nullptr;
}

s32 Renderer::ModifyEngineInstanceCount(s32 count, RenderInfo& info) const {
    for (const u8 index : m_ModuleLists[static_cast<u8>(ModuleSlot::InstanceCount)]) {
        Module* pModule = m_ppModules[index];
        count = engine::GetCalls().vfx_renderer_count(engine::GetVirtual(pModule, kModule_InstanceCount), pModule, count, &info);
    }
    return count;
}

bool Renderer::SetupEngineDraw(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    if (!TestBit64(info.methodMask, info.rendererPass)) return false;
    const engine::Calls& calls = engine::GetCalls();
    if (info.pEmitterSet->IsOwnerGated() && (m_pResource == nullptr || !IsEngineResourceReady(*m_pResource))) return false;
    BindResource(pCmd, *this, info);

    System& system = *info.pSystem;
    for (s32 i = 0; i < system.RendererBindCallbacksRef().size(); ++i) gsys::BindVfxRenderer(*this, info, *pCmd);
    if (system.IsPassDrawEnabled(info.rendererPass)) {
        PassDrawArgs args{
            info.pSystem, info.pEmitterSet, info.pEmitter, this, info.pCamera, info.rendererPass, info.variation,
        };
        for (const PassDrawCallback& callback : system.PassDrawCallbacksRef()) {
            if (callback.pFunction && TestBit64(callback.passMask, info.rendererPass)) {
                calls.vfx_pass_draw(reinterpret_cast<void*>(callback.pFunction), pCmd, &args);
            }
        }
    }
    if (system.HasPassBindCallbacks()) {
        const CallbackDrawArgs args = System::BuildCallbackDrawArgs(info);
        const u64 bit = 1ull << (static_cast<u32>(info.rendererPass) & 63u);
        for (s32 i = 0; i < system.PassBindCallbacksRef().size(); ++i) gsys::BindVfxPass(*this, bit, args);
    }
    return true;
}

void BindEngineParticleResource(const ParticleResource& resource, nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) {
    constexpr u32 kAllStages = 0x1ff;
    const s8 variationIndex = resource.variationIndex[info.variation];
    if (variationIndex < 0) return;
    const VariationRecord& variation = resource.variations.pItems[variationIndex];

    // (No module and no callback of the game does anything when a program is bound)
    nn::gfx::NvnCommandBuffer command(*pCmd);
    command.SetShader(variation.pShader, kAllStages);
    if (!BindParticleState(&resource, variationIndex, &command, info)) return;

    BindVertexBuffers(&command, variation, pRenderer->FindEnginePrimitive(info), resource.pPrimitive, info);
}

bool ParticleRenderer::DrawEngine(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    const Emitter& emitter = *info.pEmitter;
    const s32 live = emitter.GetLiveCount();
    if (live == 0 || !SetupEngineDraw(pCmd, info)) return false;

    // (A mesh that is not ready: a quad. The module is asked in any case: it keeps its mesh from one call to the next)
    const ModulePrimitive* pModulePrimitive = FindEnginePrimitive(info);
    const ModulePrimitive* pOverride = IsMeshReady() ? pModulePrimitive : nullptr;
    const Primitive* pPrimitive = IsMeshReady() ? GetPrimitive() : nullptr;
    nn::gfx::NvnCommandBuffer command(*pCmd);

    if (IsSorted()) {
        const s32 instanceCount = ModifyEngineInstanceCount(1, info);
        SortRuns runs{};
        runs.pBuffer = info.pSortRunStorage->pBuffer;
        runs.liveCount = live;
        runs.capacity = static_cast<u32>(info.pSortRunStorage->sizeBytes >> 3);
        runs.stride = 1;
        s32 count = 0;
        SortParticles(runs, &count, info, CallSort);
        const auto* pEntries = reinterpret_cast<const SortRunEntry*>(info.pSortRunStorage->pBuffer);
        for (s32 i = 0; i < count; ++i) {
            DrawPrimitive(&command, pOverride, pPrimitive, instanceCount,
                          static_cast<s32>(pEntries[i].index * static_cast<u32>(instanceCount)), info);
        }
    } else {
        DrawPrimitive(&command, pOverride, pPrimitive, ModifyEngineInstanceCount(live, info), 0, info);
    }
    return true;
}

void DrawEngineRenderer(nn::gfx::CommandBuffer* pCmd, Renderer& renderer, RenderInfo& info) {
    const EngineResourceKind kind = GetEngineResourceKind(*renderer.GetResource());
    if (kind == EngineResourceKind::Other) return;
    if (kind == EngineResourceKind::Particle) {
        static_cast<ParticleRenderer&>(renderer).DrawEngine(pCmd, info);
        return;
    }
    if (!renderer.SetupEngineDraw(pCmd, info)) return;
    void* pNvnCommands = pCmd->GetNativeCommandBuffer();
    switch (kind) {
        case EngineResourceKind::StripeA: reinterpret_cast<const StripeARenderer&>(renderer).Draw(pNvnCommands, info); break;
        case EngineResourceKind::StripeB: reinterpret_cast<const StripeBRenderer&>(renderer).Draw(pNvnCommands, info); break;
        case EngineResourceKind::StripeC: reinterpret_cast<const StripeCRenderer&>(renderer).Draw(pNvnCommands, info); break;
        case EngineResourceKind::RadialBlur: {
            nn::gfx::NvnCommandBuffer command(*pCmd);
            gsys::DrawVfxRadialBlur(renderer, &command, info);
            break;
        }
        default: break;   // (a volume's draw is its set-up)
    }
}

}  // namespace nn::vfx
