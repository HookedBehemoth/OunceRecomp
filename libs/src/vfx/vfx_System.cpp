#include "nn/util/util_Memory.h"
#include "nn/vfx/vfx_System.h"
#include "vfx_DrawWalk.h"

namespace nn::vfx {
namespace {

struct OwnDispatch {
    static DrawEntry& AddDrawEntry(DrawEntryVector& list) {
        EmplaceDrawEntry(list, {});
        return list.pEnd[-1];
    }
    static f32 GetDrawKey(DrawKeyFunction pFunction, EmitterSet* pSet, const DrawKeyArgs& args) { return pFunction(pSet, args); }
    static bool CheckEmitterSet(System& system, EmitterSet* pSet, EmitterSetInfo& info) { return system.InvokeEmitterSetCheck(pSet, info); }
    static void BeginEmitterSet(System& system, nn::gfx::CommandBuffer* pCmd, EmitterSet* pSet, EmitterSetInfo& info) {
        system.InvokeEmitterSetBegin(pCmd, pSet, info);
    }
    static void EndEmitterSet(System& system, nn::gfx::CommandBuffer* pCmd, EmitterSet* pSet, EmitterSetInfo& info) {
        system.InvokeEmitterSetEnd(pCmd, pSet, info);
    }
    static bool CheckEmitter(System& system, Emitter* pEmitter, EmitterInfo& info) { return system.InvokeEmitterCheck(pEmitter, info); }
    static void BeginEmitter(System& system, nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter, EmitterInfo& info) {
        system.InvokeEmitterBegin(pCmd, pEmitter, info);
    }
    static void EndEmitter(System& system, nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter, EmitterInfo& info) {
        system.InvokeEmitterEnd(pCmd, pEmitter, info);
    }
    static void PrepareRenderer(System& system, Renderer* pRenderer, RenderInfo& info) { system.InvokeRendererPrepare(pRenderer, info); }
    static bool CheckRenderer(System& system, Renderer* pRenderer, RenderInfo& info) { return system.InvokeRendererCheck(pRenderer, info); }
    static bool CheckRendererCommand(System& system, nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) {
        return system.InvokeRendererCheckCommand(pCmd, pRenderer, info);
    }
    static s32 GetDrawPass(Renderer* pRenderer) { return pRenderer->GetDrawPass(); }
    static bool HasVariation(Renderer* pRenderer, s32 variation) { return pRenderer->HasVariation(variation); }
    static void PrepareModules(Renderer* pRenderer, RenderInfo& info) { pRenderer->RunModulesPrepare(info); }
    static bool CheckModules(Renderer* pRenderer, RenderInfo& info) { return pRenderer->RunModulesCheck(info); }
    static bool CheckModulesCommand(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) {
        return pRenderer->RunModulesCheckCommand(pCmd, info);
    }
    static void DrawRenderer(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) { pRenderer->Draw(pCmd, info); }
};

}  // namespace

CallbackDrawArgs System::BuildCallbackDrawArgs(const RenderInfo& info) {
    CallbackDrawArgs a;
    nn::util::FillMemory(&a, 0, sizeof(a));
    a.textures = info.textures;
    a.pView = info.pView;
    a.pSystem = info.pSystem;
    a.pEmitterSet = info.pEmitterSet;
    a.pEmitter = info.pEmitter;
    a.pCamera = info.pCamera;
    a.cacheViewHash = info.cache.viewHash;
    a.methodMask = info.methodMask;
    a.drawPass = info.drawPass;
    a.cacheViewSlot0 = info.cache.viewSlot0;
    a.cacheViewSlot1 = info.cache.viewSlot1;
    a.core = info.core;
    a.zero = 0;
    a.pCoreRingBuffer = info.pCoreRingBuffer;
    a.pCoreCursor = info.pCoreCursor;
    a.bufferSlot = info.bufferSlot;
    return a;
}

void System::InvokePassDrawCallbacks(nn::gfx::CommandBuffer* pCmd, PassDrawArgs& args) {
    for (s32 e = 0; e < 0x40; ++e) {
        const PassDrawCallback& c = m_PassDraw[e];
        if (!c.pFunction) continue;
        if (TestBit64(c.passMask, args.rendererPass)) {
            c.pFunction(pCmd, args);
        }
    }
}

bool System::InvokeEmitterSetCheck(EmitterSet* pEmitterSet, EmitterSetInfo& info) {
    for (CallbackObject* pObj : m_EsetCheck) {
        if (!pObj->OnEmitterSetCheck(pEmitterSet, info)) return false;
    }
    return true;
}

bool System::InvokeEmitterCheck(Emitter* pEmitter, EmitterInfo& info) {
    for (CallbackObject* pObj : m_EmitterCheck) {
        if (!pObj->OnEmitterCheck(pEmitter, info)) return false;
    }
    return true;
}

void System::InvokeRendererPrepare(Renderer* pRenderer, RenderInfo& info) {
    for (CallbackObject* pObj : m_RendererPrepare) {
        pObj->OnRendererPrepare(pRenderer, info);
    }
}

bool System::InvokeRendererCheck(Renderer* pRenderer, RenderInfo& info) {
    for (CallbackObject* pObj : m_RendererCheck) {
        if (!pObj->OnRendererCheck(pRenderer, info)) return false;
    }
    return true;
}

bool System::InvokeRendererCheckCommand(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) {
    bool all = true;
    for (CallbackObject* pObj : m_RendererCheckCmd) {
        all = pObj->OnRendererCheckCommand(pCmd, pRenderer, info) && all;
    }
    return all;
}

void System::InvokeProgramBind(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, const nn::gfx::Shader* pShader,
                               RenderInfo& info) {
    for (CallbackObject* pObj : m_ProgramBind) {
        pObj->OnProgramBind(pCmd, pRenderer, pShader, info);
        CallbackDrawArgs args = BuildCallbackDrawArgs(info);
        pObj->OnProgramBindArgs(pCmd, pRenderer, pShader, args);
    }
}

void System::InvokeRendererBind(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) {
    for (CallbackObject* pObj : m_RendererBind) {
        pObj->OnRendererBind(pCmd, pRenderer, info);
        CallbackDrawArgs args = BuildCallbackDrawArgs(info);
        pObj->OnRendererBindPass(pCmd, pRenderer, info.drawPass, info.methodMask, args);
    }
}

void System::InvokeRendererPost(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) {
    for (CallbackObject* pObj : m_RendererPost) {
        pObj->OnRendererPost(pCmd, pRenderer, info);
    }
}

void System::InvokeEmitterSetBegin(nn::gfx::CommandBuffer* pCmd, EmitterSet* pEmitterSet, EmitterSetInfo& info) {
    for (CallbackObject* pObj : m_EsetBegin) {
        pObj->OnEmitterSetBegin(pCmd, pEmitterSet, info);
    }
}

void System::InvokeEmitterSetEnd(nn::gfx::CommandBuffer* pCmd, EmitterSet* pEmitterSet, EmitterSetInfo& info) {
    for (CallbackObject* pObj : m_EsetEnd) {
        pObj->OnEmitterSetEnd(pCmd, pEmitterSet, info);
    }
}

void System::InvokeEmitterBegin(nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter, EmitterInfo& info) {
    for (CallbackObject* pObj : m_EmitterBegin) {
        pObj->OnEmitterBegin(pCmd, pEmitter, info);
    }
}

void System::InvokeEmitterEnd(nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter, EmitterInfo& info) {
    for (CallbackObject* pObj : m_EmitterEnd) {
        pObj->OnEmitterEnd(pCmd, pEmitter, info);
    }
}

void System::InvokePassBind(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) {
    CallbackDrawArgs args = BuildCallbackDrawArgs(info);
    const u64 bit = 1ull << (static_cast<u32>(info.rendererPass) & 63u);
    for (CallbackObject* pObj : m_PassBind) {
        pObj->OnPassBind(pCmd, pRenderer, info.drawPass, bit, args);
    }
}

void EmitterSet::Draw(nn::gfx::CommandBuffer* pCmd, s32 pass, u64 methodMask, MethodInfo& mi, s32 core) {
    DrawWith<OwnDispatch>(pCmd, pass, methodMask, mi, core);
}

void Emitter::Draw(nn::gfx::CommandBuffer* pCmd, EmitterInfo& emi) { DrawWith<OwnDispatch>(pCmd, emi); }

bool System::HasGroupEmitters(s32 group, u64 methodMask) const {
    for (s32 i = 0; i < m_MaskEntryCount; ++i) {
        if ((m_pCoreCalcResults[i].pGroupMasks[group] & methodMask) != 0) {
            return true;
        }
    }
    return false;
}

void System::ResetDrawList(s32 core) {
    m_pDrawLists[core].pEntries->clear();
}

void System::BuildDrawList(s32 group, u64 methodMask, u64 groupMask, const DrawContext& ctx, s32 core) {
    BuildDrawListWith<OwnDispatch>(group, methodMask, groupMask, ctx, core);
}

void System::SortDrawList(s32 core) {
    DrawEntryVector* pList = m_pDrawLists[core].pEntries;
    if (pList->empty()) return;
    SortDrawEntries(pList->pBegin, pList->pEnd);
}

void System::DrawMethod(nn::gfx::CommandBuffer* pCmd, s32 pass, u64 methodMask, const DrawContext& ctx, s32 core) {
    DrawMethodWith<OwnDispatch>(pCmd, pass, methodMask, ctx, core);
}

}  // namespace nn::vfx
