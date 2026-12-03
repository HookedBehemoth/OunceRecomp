#include "gsys/gsys_XluZPrePass.h"

#include <cfloat>

#include "agl/agl_DrawRecord.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_RenderJob.h"

namespace gsys {

namespace {

constexpr u32 kXluItemMask = 0x8000;
constexpr u32 kExtraOfXlu = 0x10000;     // the second queue's depth-only records
constexpr u32 kExtraOfOther = 0x20000;
constexpr s32 kTable_Xlu = 0x14;
constexpr s32 kTable_Other = 0x1b;

constexpr u32 kPassByte_ZOnly = 1;
constexpr u32 kPassByte_Draw = 9;

constexpr u64 kPassFlag_Register = RenderPassKeyFlag::RegisterQueue;
constexpr u64 kPassFlag_DrawOpa = 0x4001000;
constexpr u64 kPassFlag_DrawXlu = 0x4041000;
constexpr u64 kPassFlag_Always = 0x800000;
constexpr u64 kPassFlag_Bit33 = 1ull << 33;

constexpr s32 kKind_OpaZOnly = 0xd;
constexpr s32 kKind_XluZOnly = 0xe;
constexpr s32 kKind_OpaDraw = 0xf;
constexpr s32 kKind_XluDraw = 0x10;

constexpr u32 kInline_TextureHandles = 1u << 0;   // the pass's textures are bound from the table's handles

constexpr u32 kEvent_Begin = 0;
constexpr u32 kEvent_End = 4;
constexpr u32 kDelegateInvoke = 0;
constexpr u32 kDelegateIsNoDummy = 2;
constexpr usize kVtableHeader = 0x10;

struct Step {
    u32 itemMask = 0;
    u32 passByte = 0;
    u64 passFlags = 0;
    s32 passKind = 0;
    u32 registeredMask = 0;
    const char* pName = nullptr;
};

struct GroupsDraw {
    GroupsDraw(const XluZPrePassGroups& groups, agl::DrawHolder& holder, RmViewRecord& view, u32 itemMask, bool isQuiet,
               PassInlineArg* pInlineArg, XluZPrePassCamera camera)
        : groups(groups), holder(holder), view(view), itemMask(itemMask), isQuiet(isQuiet), pInlineArg(pInlineArg), camera(camera) {}

    void DrawGroup(s32 group) {
        const u64 always = kPassFlag_Always | ((groups.flags & XluZPrePassGroups::Flag_Bit33) != 0 ? kPassFlag_Bit33 : 0);
        const bool isXluFirst = (groups.flags & XluZPrePassGroups::Flag_XluFirst) != 0;
        const Step xluZOnly{.itemMask = itemMask == kXluItemMask ? kExtraOfXlu : kExtraOfOther,
                            .passByte = kPassByte_ZOnly,
                            .passFlags = always | kPassFlag_Register,
                            .passKind = kKind_XluZOnly,
                            .pName = "Model(XluZPrePass/Xlu/ZOnly)"};

        Draw(*groups.list.pFirst, group,
             {.itemMask = itemMask,
              .passByte = kPassByte_ZOnly,
              .passFlags = always | kPassFlag_Register,
              .passKind = kKind_OpaZOnly,
              .pName = "Model(XluZPrePass/Opa/ZOnly)"});
        if (isXluFirst) Draw(*groups.list.pSecond, group, xluZOnly);
        Draw(*groups.list.pFirst, group,
             {.itemMask = itemMask,
              .passByte = kPassByte_Draw,
              .passFlags = always | kPassFlag_DrawOpa,
              .passKind = kKind_OpaDraw,
              .registeredMask = itemMask,
              .pName = "Model(XluZPrePass/Opa+AlphaMask)"});
        if (!isXluFirst) Draw(*groups.list.pSecond, group, xluZOnly);
        Draw(*groups.list.pSecond, group,
             {.itemMask = itemMask,
              .passByte = kPassByte_Draw,
              .passFlags = always | kPassFlag_DrawXlu,
              .passKind = kKind_XluDraw,
              .pName = "Model(XluZPrePass/Xlu)"});
    }

private:
    void FillKey(RenderPassKey& key, const Step& step, s32 group) const {
        const engine::Addresses& addresses = engine::GetAddresses();
        key.itemMask = step.itemMask;
        key.passByte = step.passByte;
        key.viewIndex = static_cast<u32>(camera);
        key.unk0c = static_cast<u32>(group);
        key.unk10 = 4;
        key.tableIndex = itemMask == kXluItemMask ? kTable_Xlu : kTable_Other;
        key.passFlags = step.passFlags;
        key.channelMask = 0xffffffffull;
        key.unk28 = 1;
        key.slotOverride = -1;
        key.passKind = step.passKind;
        for (f32& channel : key.blendColor) channel = 1.0f;
        key.registeredMask = step.registeredMask;
        // (the engine's empty delegate: its code asks it whether it is one)
        *reinterpret_cast<void**>(&key.perShapeDraw) = static_cast<u8*>(addresses.pEmptyShapeDelegateVtable) + kVtableHeader;
        key.pName = step.pName;
        const RmViewViewport* pTarget = view.pViewport;
        for (s32 i = 0; i < 4; ++i) {
            const f32 none = i < 2 ? FLT_MAX : -FLT_MAX;
            key.scissor[i] = pTarget != nullptr ? (&pTarget->minX)[i] : none;
        }
        key.viewport.vtable = agl::record::GetViewportVirtuals();
        key.viewport.bounds = {.x0 = FLT_MAX,
                               .y0 = FLT_MAX,
                               .x1 = -FLT_MAX,
                               .y1 = -FLT_MAX,
                               .mode = *static_cast<const s32*>(addresses.pViewportMode),
                               .depthNear = 0.0f,
                               .depthFar = 1.0f};
    }

    void TellObserver(const RenderPassKey& key, u32 kind) {
        const engine::Calls& calls = engine::GetCalls();
        const void* pObserver = &view.observer;
        if ((calls.delegate_is_bound(engine::GetVirtual(pObserver, kDelegateIsNoDummy), pObserver) & 1) == 0) return;
        PassDrawEvent event;
        event.pHolder = &holder.GetJobHolder();
        event.kind = static_cast<s32>(kind);
        event.passKind = key.passKind;
        event.pOwner = &view;
        event.pOwner2 = &view;
        calls.delegate_invoke(engine::GetVirtual(pObserver, kDelegateInvoke), pObserver, &event);
    }

    /// (f_806811d0)
    void Draw(RenderQueue& queue, s32 group, const Step& step) {
        RenderPassKey key;
        FillKey(key, step, group);
        if (!isQuiet) TellObserver(key, kEvent_Begin);
        RecordPassInline(queue, holder, key, reinterpret_cast<JobPass&>(view), RenderJobRange{.start = 0, .count = -1},
                         isQuiet ? kInline_TextureHandles : 0, nullptr, pInlineArg);
        if (!isQuiet) TellObserver(key, kEvent_End);
    }

    const XluZPrePassGroups& groups;
    agl::DrawHolder& holder;
    RmViewRecord& view;
    u32 itemMask = 0;
    bool isQuiet = false;   // the view's observer is not told
    PassInlineArg* pInlineArg = nullptr;
    XluZPrePassCamera camera = XluZPrePassCamera::First;
};

}  // namespace

void DrawXluZPrePass(const XluZPrePassGroups& groups, agl::DrawHolder& holder, RmViewRecord& view, u32 itemMask, bool isQuiet,
                     PassInlineArg* pInlineArg, XluZPrePassCamera camera) {
    GroupsDraw draw(groups, holder, view, itemMask, isQuiet, pInlineArg, camera);
    const s32 count = groups.list.count;
    for (s32 i = 0; i < count; ++i) draw.DrawGroup(static_cast<s16>(groups.list.ppList[i]->index));
}

}  // namespace gsys
