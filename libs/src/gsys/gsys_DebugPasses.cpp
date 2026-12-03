// The models drawn again for the debug displays: with a debug value as their color, and to find out which one is under a point.
// Neither runs in the game as it is (the pipeline has no ViewWorkEnd)
#include <cstring>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_ScenePhaseParts.h"

namespace gsys {

namespace {

constexpr u32 kPassByte = 10;
constexpr s32 kPass_Opa = 0x12;
constexpr s32 kPass_Xlu = 0x18;
constexpr u64 kKeyFlag_Pick = 1u << 3;

constexpr u32 kItem_Bit31 = 1u << 31;
constexpr u32 kItems_Opa = kItem_Bit31 | 0x30;

/// A queue of the view's with translucent models, and which of its items are drawn
struct XluQueue {
    const char* pVisualizeName;
    u32 itemMask;
};
constexpr XluQueue kXluQueues[] = {
    {"Model(Visualize/Opa)", 0x108},
    {"Model(Visualize/Xlu)", kItem_Bit31 | 0x730},
    {"Model(Visualize/XluZPrePass/Opa+AlphaMask)", kItem_Bit31 | 0x8000},
    {"Model(Visualize/XluZPrePass/Xlu)", kItem_Bit31 | 0x8000},
};

void EndBuffer(agl::DrawHolder& holder, agl::RenderBuffer& buffer) {
    constexpr u32 kRenderBufferEnd = 0x28 / 8;
    void* pCode = engine::GetVirtual(&buffer, kRenderBufferEnd);
    if (pCode == engine::GetAddresses().pRenderBufferEnd) {
        agl::record::PopTarget(holder);
    } else {
        engine::GetCalls().render_buffer_end(pCode, &buffer, &holder);
    }
}

/// The holder's current target when it is a render buffer, else null
agl::RenderBuffer* GetCurrentBuffer(const agl::DrawHolder& holder) {
    const engine::Addresses& addresses = engine::GetAddresses();
    auto* pTarget = reinterpret_cast<void*>(holder.boundState);
    if (pTarget == nullptr) return nullptr;
    // The type's object is made at its first use
    auto** pType = static_cast<void**>(addresses.pRenderBufferType);
    if (*pType == nullptr) *pType = static_cast<u8*>(addresses.pRenderBufferTypeVtable) + agl::kVirtualTableHeader;
    return reinterpret_cast<agl::RenderBuffer*>(engine::GetCalls().runtime_cast(engine::GetVirtual(pTarget, 0), pTarget, pType));
}

/// The key of a debug pass. Each shape's draw calls the game's function, which binds the shape's debug values
PassCallKey MakeDebugKey(const ViewWorkEnd& work, const char* pName, RenderQueue& queue, u32 itemMask, s32 pass, u64 keyFlags) {
    const engine::Addresses& addresses = engine::GetAddresses();
    PassCallKey call = scene::MakeKey(pName, queue, itemMask, kPassByte, pass, keyFlags);
    struct MemberCall {
        const void* pVirtuals;
        const void* pObject;
        const void* pFunction;
        u64 adjustment;
    };
    const MemberCall member = {addresses.pDebugMemberShapeDraw, &work, addresses.pDebugShapeDraw, 0};
    static_assert(sizeof(member) == sizeof(call.key.perShapeDraw));
    std::memcpy(static_cast<void*>(&call.key.perShapeDraw), &member, sizeof(member));
    return call;
}

}  // namespace

bool ViewWorkEnd::IsPicked(const RmViewRecord& view) const {
    const GpuDebugView& debugView = pDebugViews[view.viewSlot < debugViewCount ? view.viewSlot : 0u];
    return (debugView.flags & GpuDebugView::Flag_SetupBit1) != 0;
}

void ViewWorkEnd::DrawVisualized(agl::DrawHolder& holder, RmViewRecord& view, const char* pName, RenderQueue& queue, u32 itemMask,
                                 s32 pass) const {
    const u64 keyFlags = (flags & Flag_VisualizeWithPick) != 0 ? kKeyFlag_Pick : 0;
    PassCallKey call = MakeDebugKey(*this, pName, queue, itemMask, pass, keyFlags);
    engine::GetCalls().pass_key_draw(&view, &holder, &call);
}

void ViewWorkEnd::DrawOpaque(agl::DrawHolder& holder, RmViewRecord& view) const {
    RenderQueue& queue = view.pQueues[0];
    if ((flags & Flag_NoFrameOverride) != 0) DrawVisualized(holder, view, "Model(Visualize/Opa)", queue, kItems_Opa, kPass_Opa);
    if (IsPicked(view)) DrawPicked(holder, view, queue, kItems_Opa, false);
}

void ViewWorkEnd::DrawTranslucent(agl::DrawHolder& holder, RmViewRecord& view) const {
    if ((flags & Flag_NoFrameOverride) != 0) {
        RenderQueue* pQueue = view.pQueues;
        for (const XluQueue& queue : kXluQueues) DrawVisualized(holder, view, queue.pVisualizeName, *pQueue++, queue.itemMask, kPass_Xlu);
    }
    if (!IsPicked(view)) return;
    RenderQueue* pQueue = view.pQueues;
    for (const XluQueue& queue : kXluQueues) DrawPicked(holder, view, *pQueue++, queue.itemMask, true);
}

void ViewWorkEnd::DrawPicked(agl::DrawHolder& holder, RmViewRecord& view, RenderQueue& queue, u32 itemMask, bool isXlu) const {
    agl::RenderBuffer* pBuffer = GetCurrentBuffer(holder);
    if (pBuffer == nullptr || pBuffer->GetRenderTargetColor(0) == nullptr || pBuffer->GetRenderTargetDepth() == nullptr) return;
    PassCallKey call = MakeDebugKey(*this, isXlu ? "Model(Pick/Xlu)" : "Model(Pick/Opa)", queue, itemMask, isXlu ? kPass_Xlu : kPass_Opa,
                                    kKeyFlag_Pick);
    const engine::Calls& calls = engine::GetCalls();
    if ((flags & Flag_PickIntoOwnTarget) == 0) {
        calls.pass_key_draw(&view, &holder, &call);
        return;
    }

    constexpr u32 kFormat = 0x1e;
    EndBuffer(holder, *pBuffer);
    const agl::RegisteredTextureData& shown = agl::record::GetShown(*pBuffer->GetRenderTargetColor(0));
    agl::DynamicTextureDesc desc;
    desc.pName = "pick_color";
    desc.format = kFormat;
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
        agl::record::BeginTargets(holder, buffer.buffer, 0);
        calls.pass_key_draw(&view, &holder, &call);
        agl::record::PopTarget(holder);
        void* pTexture = &texture;
        agl::record::FreeTexture(pTexture);
    }
    agl::record::BeginTargets(holder, *pBuffer, 0);
}

}  // namespace gsys
