// The draw of renderers that the engine made. Of the game's renderer modules two do something in a draw: one makes a mesh,
// one changes the number of instances. The game has one callback object, gsys'.
#include "../gfx/gfx_NvnBackend.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_VfxCallback.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_System.h"
#include "nvn/nvn_Enum.h"
#include "nvn/nvn_Procs.h"
#include "vfx_EngineObjects.h"
#include "vfx_PrimitiveDrawInfo.h"

namespace nn::vfx {
namespace {

// The places of the functions in the engine's tables
constexpr usize kModule_PrimitiveOverride = 110;
constexpr usize kModule_InstanceCount = 111;
constexpr usize kResource_Bind = 107;
constexpr usize kPrimitive_BindVertexBuffer = 15;
constexpr usize kPrimitive_DrawInstanced = 16;

void CallSort(ParticleSortCallback pFunction, SortRunEntry* pEntries, s32* pCount, ParticleSortArgs* pArgs) {
    engine::GetCalls().vfx_particle_sort(reinterpret_cast<void*>(pFunction), pEntries, pCount, pArgs);
}

/// pOverride: the mesh that a module made, or null
void DrawOne(nn::gfx::CommandBuffer* pCmd, const ParticleRenderer& renderer, Primitive* pOverride, s32 instanceCount, s32 baseInstance,
             const RenderInfo& info) {
    Primitive* pPrimitive = pOverride != nullptr ? pOverride : renderer.GetPrimitive();
    constexpr s32 kQuadVertexCount = 4;
    if (pPrimitive == nullptr || !renderer.IsMeshReady()) {
        nvn::GetProcs().CommandBufferDrawArraysInstanced(pCmd->GetNativeCommandBuffer(),
                                                         static_cast<u32>(nvn::DrawPrimitive::TriangleStrip), 0, kQuadVertexCount,
                                                         baseInstance, instanceCount);
        return;
    }
    PrimitiveDrawInfo primitiveInfo;
    SetupPrimitiveDrawInfo(&primitiveInfo, info);
    if (pOverride == nullptr) {
        nn::gfx::NvnCommandBuffer command(*pCmd);
        static_cast<MeshPrimitive*>(pPrimitive)->MeshPrimitive::DrawInstanced(&command, instanceCount, baseInstance, primitiveInfo);
        return;
    }
    engine::GetCalls().vfx_primitive_draw(engine::GetVirtual(pPrimitive, kPrimitive_DrawInstanced), pPrimitive, pCmd, instanceCount,
                                          baseInstance, &primitiveInfo);
}

}  // namespace

Primitive* Renderer::FindEnginePrimitive(RenderInfo& info) const {
    for (const u8 index : m_ModuleLists[static_cast<u8>(ModuleSlot::PrimitiveOverride)]) {
        Module* pModule = m_ppModules[index];
        void* pPrimitive = engine::GetCalls().vfx_object_find(engine::GetVirtual(pModule, kModule_PrimitiveOverride), pModule, &info);
        if (pPrimitive != nullptr) return static_cast<Primitive*>(pPrimitive);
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
    if (GetEngineResourceKind(*m_pResource) == EngineResourceKind::Particle) {
        BindEngineParticleResource(static_cast<const ParticleResource&>(*m_pResource), pCmd, this, info);
    } else {
        calls.vfx_object_call_command(engine::GetVirtual(m_pResource, kResource_Bind), m_pResource, pCmd, this, &info);
    }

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

    Primitive* pOverride = pRenderer->FindEnginePrimitive(info);
    if ((pOverride == nullptr && resource.pPrimitive == nullptr) || variation.vertexAttributes.isSetUp != 1) return;
    PrimitiveDrawInfo primitiveInfo;
    SetupPrimitiveDrawInfo(&primitiveInfo, info);
    for (s32 i = 0; i < variation.vertexAttributes.count; ++i) {
        const nn::gfx::VertexAttributeStateInfo& attribute = variation.vertexAttributes.pItems[i];
        if (attribute.location < 0) continue;
        const s32 buffer = attribute.bufferIndex;
        if (pOverride != nullptr) {
            engine::GetCalls().vfx_primitive_bind(engine::GetVirtual(pOverride, kPrimitive_BindVertexBuffer), pOverride, pCmd, buffer,
                                                  &primitiveInfo);
        } else {
            // (A resource's own primitive is always a mesh)
            static_cast<MeshPrimitive*>(resource.pPrimitive)->MeshPrimitive::BindVertexBuffer(&command, buffer, primitiveInfo);
        }
    }
}

bool ParticleRenderer::DrawEngine(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    const Emitter& emitter = *info.pEmitter;
    const s32 live = emitter.GetLiveCount();
    if (live == 0 || !SetupEngineDraw(pCmd, info)) return false;

    Primitive* pOverride = FindEnginePrimitive(info);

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
            DrawOne(pCmd, *this, pOverride, instanceCount, static_cast<s32>(pEntries[i].index * static_cast<u32>(instanceCount)), info);
        }
    } else {
        DrawOne(pCmd, *this, pOverride, ModifyEngineInstanceCount(live, info), 0, info);
    }
    return true;
}

}  // namespace nn::vfx
