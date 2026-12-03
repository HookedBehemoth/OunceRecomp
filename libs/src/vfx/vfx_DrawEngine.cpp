// The effects' draw methods on the sets, emitters and renderers the engine made. The game has one callback object, gsys',
// and no renderer module that checks or prepares a draw.
#include "engine/engine_Calls.h"
#include "gsys/gsys_VfxCallback.h"
#include "nn/vfx/vfx_System.h"
#include "vfx_DrawWalk.h"

namespace nn::vfx {
namespace {

constexpr usize kRendererDraw = 87;   // the place of the function in the renderers' tables

struct EngineDispatch {
    static DrawEntry& AddDrawEntry(DrawEntryVector& list) {
        const DrawEntry empty{};
        if (list.pEnd < list.pCapacity) return *list.pEnd++ = empty;
        engine::GetCalls().vfx_draw_list_add(&list, &empty);   // (its memory is the engine's)
        return list.pEnd[-1];
    }
    static f32 GetDrawKey(DrawKeyFunction pFunction, EmitterSet* pSet, const DrawKeyArgs& args) {
        return engine::GetCalls().vfx_draw_key(reinterpret_cast<void*>(pFunction), pSet, &args);
    }
    static bool CheckEmitterSet(System& system, EmitterSet* pSet, EmitterSetInfo& info) {
        for (s32 i = 0; i < system.EsetCheckCallbacksRef().size(); ++i) {
            if (!gsys::CheckVfxEmitterSet(*pSet, info)) return false;
        }
        return true;
    }
    static void BeginEmitterSet(System&, nn::gfx::CommandBuffer*, EmitterSet*, EmitterSetInfo&) {}
    static void EndEmitterSet(System&, nn::gfx::CommandBuffer*, EmitterSet*, EmitterSetInfo&) {}
    static bool CheckEmitter(System&, Emitter*, EmitterInfo&) { return true; }
    static void BeginEmitter(System&, nn::gfx::CommandBuffer*, Emitter*, EmitterInfo&) {}
    static void EndEmitter(System&, nn::gfx::CommandBuffer*, Emitter*, EmitterInfo&) {}
    static void PrepareRenderer(System& system, Renderer* pRenderer, RenderInfo& info) {
        for (s32 i = 0; i < system.RendererPrepareCallbacksRef().size(); ++i) gsys::PrepareVfxRenderer(*pRenderer, info);
    }
    static bool CheckRenderer(System& system, Renderer* pRenderer, RenderInfo& info) {
        for (s32 i = 0; i < system.RendererCheckCallbacksRef().size(); ++i) {
            if (!gsys::CheckVfxRenderer(*pRenderer, info)) return false;
        }
        return true;
    }
    static bool CheckRendererCommand(System&, nn::gfx::CommandBuffer*, Renderer*, RenderInfo&) { return true; }
    static s32 GetDrawPass(Renderer* pRenderer) { return pRenderer->GetDrawPass(); }
    static bool HasVariation(Renderer* pRenderer, s32 variation) { return pRenderer->HasVariation(variation); }
    static void PrepareModules(Renderer*, RenderInfo&) {}
    static bool CheckModules(Renderer*, RenderInfo&) { return true; }
    static bool CheckModulesCommand(nn::gfx::CommandBuffer*, Renderer*, RenderInfo&) { return true; }
    static void DrawRenderer(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) {
        engine::GetCalls().vfx_object_call_command(engine::GetVirtual(pRenderer, kRendererDraw), pRenderer, pCmd, &info, nullptr);
    }
};

}  // namespace

void System::BuildEngineDrawList(s32 group, u64 methodMask, u64 groupMask, const DrawContext& ctx, s32 core) {
    BuildDrawListWith<EngineDispatch>(group, methodMask, groupMask, ctx, core);
}

void System::DrawEngineMethod(nn::gfx::CommandBuffer* pCmd, s32 pass, u64 methodMask, const DrawContext& ctx, s32 core) {
    DrawMethodWith<EngineDispatch>(pCmd, pass, methodMask, ctx, core);
}

}  // namespace nn::vfx
