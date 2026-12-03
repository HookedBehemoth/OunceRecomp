// The effects' draw methods on the sets, emitters and renderers the engine made: the callbacks and the renderers' functions
// are the engine's.
#include "engine/engine_Calls.h"
#include "nn/vfx/vfx_System.h"
#include "vfx_DrawWalk.h"

namespace nn::vfx {
namespace {

// The places of the functions in the engine's tables
constexpr usize kRendererDraw = 87;
constexpr usize kRendererHasVariation = 96;
constexpr usize kRendererGetDrawPass = 118;
constexpr usize kRendererPrepare = 160;
constexpr usize kRendererCheck = 161;
constexpr usize kRendererCheckCommand = 162;

enum CallbackFunction : usize {
    Callback_EmitterSetCheck = 31,
    Callback_EmitterCheck = 32,
    Callback_RendererPrepare = 33,
    Callback_RendererCheck = 34,
    Callback_RendererCheckCommand = 35,
    Callback_EmitterSetBegin = 50,
    Callback_EmitterSetEnd = 51,
    Callback_EmitterBegin = 52,
    Callback_EmitterEnd = 53,
};

bool Call(void* pObject, usize function, void* pArgument, void* pInfo) {
    const engine::Calls& calls = engine::GetCalls();
    return (calls.vfx_object_call(engine::GetVirtual(pObject, function), pObject, pArgument, pInfo) & 1) != 0;
}

bool Call(void* pObject, usize function, nn::gfx::CommandBuffer* pCmd, void* pArgument, void* pInfo) {
    const engine::Calls& calls = engine::GetCalls();
    return (calls.vfx_object_call_command(engine::GetVirtual(pObject, function), pObject, pCmd, pArgument, pInfo) & 1) != 0;
}

/// Until one says no
bool CheckEach(const CallbackList& list, CallbackFunction function, void* pArgument, void* pInfo) {
    for (CallbackObject* pCallback : list) {
        if (!Call(pCallback, function, pArgument, pInfo)) return false;
    }
    return true;
}

/// All of them
bool CallEach(const CallbackList& list, CallbackFunction function, nn::gfx::CommandBuffer* pCmd, void* pArgument, void* pInfo) {
    bool all = true;
    for (CallbackObject* pCallback : list) all = Call(pCallback, function, pCmd, pArgument, pInfo) && all;
    return all;
}

struct EngineDispatch {
    static DrawEntry& AddDrawEntry(DrawEntryVector& list) {
        const DrawEntry empty{};
        engine::GetCalls().vfx_draw_list_add(&list, &empty);   // (its memory is the engine's)
        return list.pEnd[-1];
    }
    static f32 GetDrawKey(DrawKeyFunction pFunction, EmitterSet* pSet, const DrawKeyArgs& args) {
        return engine::GetCalls().vfx_draw_key(reinterpret_cast<void*>(pFunction), pSet, &args);
    }
    static bool CheckEmitterSet(System& system, EmitterSet* pSet, EmitterSetInfo& info) {
        return CheckEach(system.EsetCheckCallbacksRef(), Callback_EmitterSetCheck, pSet, &info);
    }
    static void BeginEmitterSet(System& system, nn::gfx::CommandBuffer* pCmd, EmitterSet* pSet, EmitterSetInfo& info) {
        CallEach(system.EsetBeginCallbacksRef(), Callback_EmitterSetBegin, pCmd, pSet, &info);
    }
    static void EndEmitterSet(System& system, nn::gfx::CommandBuffer* pCmd, EmitterSet* pSet, EmitterSetInfo& info) {
        CallEach(system.EsetEndCallbacksRef(), Callback_EmitterSetEnd, pCmd, pSet, &info);
    }
    static bool CheckEmitter(System& system, Emitter* pEmitter, EmitterInfo& info) {
        return CheckEach(system.EmitterCheckCallbacksRef(), Callback_EmitterCheck, pEmitter, &info);
    }
    static void BeginEmitter(System& system, nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter, EmitterInfo& info) {
        CallEach(system.EmitterBeginCallbacksRef(), Callback_EmitterBegin, pCmd, pEmitter, &info);
    }
    static void EndEmitter(System& system, nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter, EmitterInfo& info) {
        CallEach(system.EmitterEndCallbacksRef(), Callback_EmitterEnd, pCmd, pEmitter, &info);
    }
    static void PrepareRenderer(System& system, Renderer* pRenderer, RenderInfo& info) {
        for (CallbackObject* pCallback : system.RendererPrepareCallbacksRef()) Call(pCallback, Callback_RendererPrepare, pRenderer, &info);
    }
    static bool CheckRenderer(System& system, Renderer* pRenderer, RenderInfo& info) {
        return CheckEach(system.RendererCheckCallbacksRef(), Callback_RendererCheck, pRenderer, &info);
    }
    static bool CheckRendererCommand(System& system, nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) {
        return CallEach(system.RendererCheckCmdCallbacksRef(), Callback_RendererCheckCommand, pCmd, pRenderer, &info);
    }
    static s32 GetDrawPass(Renderer* pRenderer) {
        return static_cast<s32>(engine::GetCalls().vfx_renderer_value(engine::GetVirtual(pRenderer, kRendererGetDrawPass), pRenderer, 0));
    }
    static bool HasVariation(Renderer* pRenderer, s32 variation) {
        return (engine::GetCalls().vfx_renderer_value(engine::GetVirtual(pRenderer, kRendererHasVariation), pRenderer, variation) & 1) != 0;
    }
    static void PrepareModules(Renderer* pRenderer, RenderInfo& info) { Call(pRenderer, kRendererPrepare, pRenderer, &info); }
    static bool CheckModules(Renderer* pRenderer, RenderInfo& info) { return Call(pRenderer, kRendererCheck, pRenderer, &info); }
    static bool CheckModulesCommand(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) {
        return Call(pRenderer, kRendererCheckCommand, pCmd, pRenderer, &info);
    }
    static void DrawRenderer(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) { Call(pRenderer, kRendererDraw, pCmd, &info); }
};

}  // namespace

void System::BuildEngineDrawList(s32 group, u64 methodMask, u64 groupMask, const DrawContext& ctx, s32 core) {
    BuildDrawListWith<EngineDispatch>(group, methodMask, groupMask, ctx, core);
}

void System::DrawEngineMethod(nn::gfx::CommandBuffer* pCmd, s32 pass, u64 methodMask, const DrawContext& ctx, s32 core) {
    DrawMethodWith<EngineDispatch>(pCmd, pass, methodMask, ctx, core);
}

}  // namespace nn::vfx
