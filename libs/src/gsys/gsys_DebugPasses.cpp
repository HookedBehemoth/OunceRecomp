// The models drawn again for the debug displays: with a debug value as their color, and to find out which one is under a point.
// Neither runs in the game as it is (the pipeline has no ViewWorkEnd)
#include <cstring>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_PassJobs.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_ScenePhaseParts.h"

namespace gsys {

namespace {

constexpr u32 kPassByte = 10;
constexpr s32 kOpaTable = 0x12;   // the pass table's entries
constexpr s32 kXluTable = 0x18;
constexpr PassWord kPickWord = PassWord::NoDepthWrite;

constexpr u32 kMainItems = 1u << 31;   // the items the main Opa and Xlu passes draw
constexpr u32 kOpaItems = kMainItems | 0x30;

/// A queue of the view's with translucent models, and which of its items are drawn
struct XluQueue {
    const char* pVisualizeName;
    u32 itemMask;
};
constexpr XluQueue kXluQueues[] = {
    {"Model(Visualize/Opa)", 0x108},
    {"Model(Visualize/Xlu)", kMainItems | 0x730},
    {"Model(Visualize/XluZPrePass/Opa+AlphaMask)", kMainItems | 0x8000},
    {"Model(Visualize/XluZPrePass/Xlu)", kMainItems | 0x8000},
};

/// The holder's current target when it is a render buffer, else null
agl::RenderBuffer* GetCurrentBuffer(const agl::DrawHolder& holder) {
    const auto* pTarget = static_cast<const sead::FrameBuffer*>(holder.boundState);
    if (pTarget == nullptr) return nullptr;
    // (the type object is made at its first use)
    if (engine::pRenderBufferType == nullptr) engine::MakeTypeObject(engine::pRenderBufferType, engine::pRenderBufferTypeVtable);
    return static_cast<agl::RenderBuffer*>(pTarget->Cast(&engine::pRenderBufferType));
}

/// The key of a debug pass. Each shape's draw calls the game's function, which binds the shape's debug values
PassCallKey MakeDebugKey(const ViewWorkEnd& work, const char* pName, RenderQueue& queue, u32 itemMask, s32 pass, PassWord keyFlags) {
    PassCallKey call = scene::MakeKey(pName, queue, itemMask, kPassByte, pass, keyFlags);
    struct MemberCall {
        const void* pVirtuals;
        const void* pObject;
        const void* pFunction;
        u64 adjustment;
    };
    const MemberCall member = {engine::pDebugMemberShapeDraw, &work, engine::addresses.pDebugShapeDraw, 0};
    static_assert(sizeof(member) == sizeof(call.key.perShapeDraw));
    std::memcpy(static_cast<void*>(&call.key.perShapeDraw), &member, sizeof(member));
    return call;
}

}  // namespace

bool ViewWorkEnd::IsPicked(const RmViewRecord& view) const {
    const GpuDebugView& debugView = pDebugViews[view.viewSlot < debugViewCount ? view.viewSlot : 0u];
    return NN_UTIL_HAS_ANY(debugView.flags, GpuDebugViewFlag::Pick);
}

void ViewWorkEnd::DrawVisualized(agl::DrawHolder& holder, RmViewRecord& view, const char* pName, RenderQueue& queue, u32 itemMask,
                                 s32 pass) const {
    const PassWord keyFlags = NN_UTIL_HAS_ANY(flags, ViewWorkEndFlag::VisualizeWithPick) ? kPickWord : PassWord::None;
    PassCallKey call = MakeDebugKey(*this, pName, queue, itemMask, pass, keyFlags);
    DrawPassKey(view, holder, call);
}

void ViewWorkEnd::DrawOpaque(agl::DrawHolder& holder, RmViewRecord& view) const {
    RenderQueue& queue = view.pQueues[0];
    if (NN_UTIL_HAS_ANY(flags, ViewWorkEndFlag::Visualize)) DrawVisualized(holder, view, "Model(Visualize/Opa)", queue, kOpaItems, kOpaTable);
    if (IsPicked(view)) DrawPicked(holder, view, queue, kOpaItems, false);
}

void ViewWorkEnd::DrawTranslucent(agl::DrawHolder& holder, RmViewRecord& view) const {
    if (NN_UTIL_HAS_ANY(flags, ViewWorkEndFlag::Visualize)) {
        RenderQueue* pQueue = view.pQueues;
        for (const XluQueue& queue : kXluQueues) DrawVisualized(holder, view, queue.pVisualizeName, *pQueue++, queue.itemMask, kXluTable);
    }
    if (!IsPicked(view)) return;
    RenderQueue* pQueue = view.pQueues;
    for (const XluQueue& queue : kXluQueues) DrawPicked(holder, view, *pQueue++, queue.itemMask, true);
}

void ViewWorkEnd::DrawPicked(agl::DrawHolder& holder, RmViewRecord& view, RenderQueue& queue, u32 itemMask, bool isXlu) const {
    agl::RenderBuffer* pBuffer = GetCurrentBuffer(holder);
    if (pBuffer == nullptr || pBuffer->GetRenderTargetColor(0) == nullptr || pBuffer->GetRenderTargetDepth() == nullptr) return;
    PassCallKey call = MakeDebugKey(*this, isXlu ? "Model(Pick/Xlu)" : "Model(Pick/Opa)", queue, itemMask, isXlu ? kXluTable : kOpaTable,
                                    kPickWord);
    if (!NN_UTIL_HAS_ANY(flags, ViewWorkEndFlag::PickIntoOwnTarget)) {
        DrawPassKey(view, holder, call);
        return;
    }

    agl::record::PopTarget(holder);
    const agl::TextureData& shown = agl::record::GetShown(*pBuffer->GetRenderTargetColor(0));
    agl::DynamicTextureDesc desc;
    desc.pName = "pick_color";
    desc.format = agl::TextureFormat::R8_G8_B8_A8_Unorm;
    desc.width = shown.shape.width > 1 ? shown.shape.width : 1u;
    desc.height = shown.GetHeight();
    agl::DynamicTexture& texture = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::PickColor);
    {
        agl::record::LocalColorTarget color;
        color.SetTexture(&texture);
        agl::record::LocalDepthTarget depth;
        agl::record::SetTargetTexture(depth.Get(), agl::record::GetShown(*pBuffer->GetRenderTargetDepth()));
        agl::record::LocalBuffer buffer;
        buffer.buffer.SetRenderTargetColor(0, &color.Get());
        buffer.buffer.SetRenderTargetDepth(&depth.Get());
        buffer.SetSize(agl::record::GetSize(color.Get()));
        agl::record::BeginTargets(buffer.buffer, holder, 0);
        DrawPassKey(view, holder, call);
        agl::record::PopTarget(holder);
        void* pTexture = &texture;
        agl::record::FreeTexture(pTexture);
    }
    agl::record::BeginTargets(*pBuffer, holder, 0);
}

}  // namespace gsys
