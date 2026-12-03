// The draw of renderers that the engine made: their functions, and those of their modules, resources, primitives and
// the callbacks, are the engine's.
#include "../gfx/gfx_NvnBackend.h"
#include "engine/engine_Calls.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_System.h"
#include "nvn/nvn_Enum.h"
#include "nvn/nvn_Procs.h"
#include "vfx_PrimitiveDrawInfo.h"

namespace nn::vfx {
namespace {

// The places of the functions in the engine's tables
constexpr usize kRenderer_GetResource = 90;
constexpr usize kRenderer_DrawSetup = 164;
constexpr usize kRenderer_AfterDraw = 165;
constexpr usize kRenderer_PrimitiveOverride = 166;
constexpr usize kRenderer_InstanceCount = 167;
constexpr usize kResource_IsReady = 100;
constexpr usize kResource_Bind = 107;
constexpr usize kPrimitive_BindVertexBuffer = 15;
constexpr usize kPrimitive_DrawInstanced = 16;
constexpr usize kCallback_RendererBind = 38;
constexpr usize kCallback_RendererBindPass = 39;
constexpr usize kCallback_PassBind = 40;
constexpr usize kCallback_RendererPost = 41;

void CallCommand(void* pObject, usize function, nn::gfx::CommandBuffer* pCmd, void* pArgument, void* pInfo) {
    engine::GetCalls().vfx_object_call_command(engine::GetVirtual(pObject, function), pObject, pCmd, pArgument, pInfo);
}

void CallPass(void* pCallback, usize function, nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, s32 drawPass, u64 mask,
              CallbackDrawArgs& args) {
    engine::GetCalls().vfx_object_call_pass(engine::GetVirtual(pCallback, function), pCallback, pCmd, pRenderer, drawPass, mask, &args);
}

void* FindResource(Renderer* pRenderer) {
    return engine::GetCalls().vfx_object_find(engine::GetVirtual(pRenderer, kRenderer_GetResource), pRenderer, nullptr);
}

/// The primitive that a module has in place of the renderer's
Primitive* FindOverride(Renderer* pRenderer, RenderInfo& info) {
    return static_cast<Primitive*>(
        engine::GetCalls().vfx_object_find(engine::GetVirtual(pRenderer, kRenderer_PrimitiveOverride), pRenderer, &info));
}

void CallSort(ParticleSortCallback pFunction, SortRunEntry* pEntries, s32* pCount, ParticleSortArgs* pArgs) {
    engine::GetCalls().vfx_particle_sort(reinterpret_cast<void*>(pFunction), pEntries, pCount, pArgs);
}

void DrawOne(nn::gfx::CommandBuffer* pCmd, const ParticleRenderer& renderer, Primitive* pPrimitive, s32 instanceCount,
             s32 baseInstance, const RenderInfo& info) {
    constexpr s32 kQuadVertexCount = 4;
    if (pPrimitive == nullptr || !renderer.IsMeshReady()) {
        nvn::GetProcs().CommandBufferDrawArraysInstanced(pCmd->GetNativeCommandBuffer(),
                                                         static_cast<u32>(nvn::DrawPrimitive::TriangleStrip), 0, kQuadVertexCount,
                                                         baseInstance, instanceCount);
        return;
    }
    PrimitiveDrawInfo primitiveInfo;
    SetupPrimitiveDrawInfo(&primitiveInfo, info);
    engine::GetCalls().vfx_primitive_draw(engine::GetVirtual(pPrimitive, kPrimitive_DrawInstanced), pPrimitive, pCmd, instanceCount,
                                          baseInstance, &primitiveInfo);
}

}  // namespace

bool Renderer::SetupEngineDraw(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    if (!TestBit64(info.methodMask, info.rendererPass)) return false;
    const engine::Calls& calls = engine::GetCalls();
    if (info.pEmitterSet->IsOwnerGated()) {
        void* pResource = FindResource(this);
        if (pResource == nullptr) return false;
        if ((calls.vfx_object_call(engine::GetVirtual(pResource, kResource_IsReady), pResource, nullptr, nullptr) & 1) == 0) return false;
    }
    CallCommand(FindResource(this), kResource_Bind, pCmd, this, &info);
    CallCommand(this, kRenderer_DrawSetup, pCmd, this, &info);

    System& system = *info.pSystem;
    if (system.HasRendererBindCallbacks()) {
        for (CallbackObject* pCallback : system.RendererBindCallbacksRef()) {
            CallCommand(pCallback, kCallback_RendererBind, pCmd, this, &info);
            CallbackDrawArgs args = System::BuildCallbackDrawArgs(info);
            CallPass(pCallback, kCallback_RendererBindPass, pCmd, this, info.drawPass, info.methodMask, args);
        }
    }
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
        CallbackDrawArgs args = System::BuildCallbackDrawArgs(info);
        const u64 bit = 1ull << (static_cast<u32>(info.rendererPass) & 63u);
        for (CallbackObject* pCallback : system.PassBindCallbacksRef()) CallPass(pCallback, kCallback_PassBind, pCmd, this, info.drawPass, bit, args);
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

    Primitive* pOverride = FindOverride(pRenderer, info);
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

    const engine::Calls& calls = engine::GetCalls();
    Primitive* pPrimitive = FindOverride(this, info);
    if (pPrimitive == nullptr) pPrimitive = GetPrimitive();
    void* pInstanceCount = engine::GetVirtual(this, kRenderer_InstanceCount);

    if (IsSorted()) {
        const s32 instanceCount = calls.vfx_renderer_count(pInstanceCount, this, 1, &info);
        SortRuns runs{};
        runs.pBuffer = info.pSortRunStorage->pBuffer;
        runs.liveCount = live;
        runs.capacity = static_cast<u32>(info.pSortRunStorage->sizeBytes >> 3);
        runs.stride = 1;
        s32 count = 0;
        SortParticles(runs, &count, info, CallSort);
        const auto* pEntries = reinterpret_cast<const SortRunEntry*>(info.pSortRunStorage->pBuffer);
        for (s32 i = 0; i < count; ++i) {
            DrawOne(pCmd, *this, pPrimitive, instanceCount, static_cast<s32>(pEntries[i].index * static_cast<u32>(instanceCount)), info);
        }
    } else {
        DrawOne(pCmd, *this, pPrimitive, calls.vfx_renderer_count(pInstanceCount, this, live, &info), 0, info);
    }

    CallCommand(this, kRenderer_AfterDraw, pCmd, this, &info);
    if (info.pSystem->HasRendererPostCallbacks()) {
        for (CallbackObject* pCallback : info.pSystem->RendererPostCallbacksRef()) {
            CallCommand(pCallback, kCallback_RendererPost, pCmd, this, &info);
        }
    }
    return true;
}

}  // namespace nn::vfx
