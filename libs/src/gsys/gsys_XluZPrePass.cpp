#include "gsys/gsys_XluZPrePass.h"
#include "agl/agl_OcclusionDepth.h"

#include <cfloat>

#include "agl/agl_DrawRecord.h"
#include "engine/engine_Calls.h"
#include "engine/engine_FunctionObject.h"
#include "gsys/gsys_PassKeyDraw.h"
#include "gsys/gsys_RenderJob.h"

namespace gsys {

namespace {

constexpr u32 kXluItemMask = 0x8000;
constexpr u32 kExtraOfXlu = 0x10000;     // the second queue's depth-only records
constexpr u32 kExtraOfOther = 0x20000;
/// The key's table index: the translucent queue's, or another's
enum class XluZTable : s32 { Xlu = 0x14, Other = 0x1b };

/// The key's pass byte
enum class XluZPassByte : u32 { ZOnly = 1, Draw = 9 };

constexpr u64 kPassFlag_Register = RenderPassKeyFlag::RegisterQueue;
constexpr u64 kPassFlag_DrawOpa = 0x4001000;
constexpr u64 kPassFlag_DrawXlu = 0x4041000;
constexpr u64 kPassFlag_Always = 0x800000;
constexpr u64 kPassFlag_Bit33 = 1ull << 33;

/// The observer events' pass kinds of the steps
enum class XluZPassKind : s32 { OpaZOnly = 0xd, XluZOnly = 0xe, OpaDraw = 0xf, XluDraw = 0x10 };

constexpr u32 kInline_TextureHandles = 1u << 0;   // the pass's textures are bound from the table's handles


struct Step {
    u32 itemMask = 0;
    XluZPassByte passByte = XluZPassByte::ZOnly;
    u64 passFlags = 0;
    XluZPassKind passKind = XluZPassKind::OpaZOnly;
    u32 registeredMask = 0;
    const char* pName = nullptr;
};

struct GroupsDraw {
    GroupsDraw(const XluZPrePassGroups& groups, agl::DrawHolder& holder, RmViewRecord& view, u32 itemMask, bool isQuiet,
               PassInlineArg* pInlineArg, XluZPrePassCamera camera)
        : groups(groups), holder(holder), view(view), itemMask(itemMask), isQuiet(isQuiet), pInlineArg(pInlineArg), camera(camera) {}

    void DrawGroup(s32 group) {
        const u64 always = kPassFlag_Always | (NN_UTIL_HAS_ANY(groups.flags, ModelViewQueueFlag::PassConfig13) ? kPassFlag_Bit33 : 0);
        const bool isXluFirst = NN_UTIL_HAS_ANY(groups.flags, ModelViewQueueFlag::XluFirst);
        const Step xluZOnly{.itemMask = itemMask == kXluItemMask ? kExtraOfXlu : kExtraOfOther,
                            .passByte = XluZPassByte::ZOnly,
                            .passFlags = always | kPassFlag_Register,
                            .passKind = XluZPassKind::XluZOnly,
                            .pName = "Model(XluZPrePass/Xlu/ZOnly)"};

        Draw(*groups.list.pFirst, group,
             {.itemMask = itemMask,
              .passByte = XluZPassByte::ZOnly,
              .passFlags = always | kPassFlag_Register,
              .passKind = XluZPassKind::OpaZOnly,
              .pName = "Model(XluZPrePass/Opa/ZOnly)"});
        if (isXluFirst) Draw(*groups.list.pSecond, group, xluZOnly);
        Draw(*groups.list.pFirst, group,
             {.itemMask = itemMask,
              .passByte = XluZPassByte::Draw,
              .passFlags = always | kPassFlag_DrawOpa,
              .passKind = XluZPassKind::OpaDraw,
              .registeredMask = itemMask,
              .pName = "Model(XluZPrePass/Opa+AlphaMask)"});
        if (!isXluFirst) Draw(*groups.list.pSecond, group, xluZOnly);
        Draw(*groups.list.pSecond, group,
             {.itemMask = itemMask,
              .passByte = XluZPassByte::Draw,
              .passFlags = always | kPassFlag_DrawXlu,
              .passKind = XluZPassKind::XluDraw,
              .pName = "Model(XluZPrePass/Xlu)"});
    }

private:
    void FillKey(RenderPassKey& key, const Step& step, s32 group) const {
            key.itemMask = step.itemMask;
        key.passByte = nn::util::ToUnderlying(step.passByte);
        key.viewIndex = static_cast<u32>(camera);
        key.subIndex = static_cast<u32>(group);
        key.instanceMask = 4;
        key.tableIndex = nn::util::ToUnderlying(itemMask == kXluItemMask ? XluZTable::Xlu : XluZTable::Other);
        key.passFlags = step.passFlags;
        key.channelMask = 0xffffffffull;
        key.unk28 = 1;
        key.slotOverride = -1;
        key.passKind = nn::util::ToUnderlying(step.passKind);
        for (f32& channel : key.blendColor) channel = 1.0f;
        key.registeredMask = step.registeredMask;
        // (the engine's empty delegate: its code asks it whether it is one)
        *reinterpret_cast<void**>(&key.perShapeDraw) = engine::pEmptyShapeDraw;
        key.pName = step.pName;
        const RmViewViewport* pTarget = view.pViewport;
        for (s32 i = 0; i < 4; ++i) {
            const f32 none = i < 2 ? FLT_MAX : -FLT_MAX;
            key.scissor[i] = pTarget != nullptr ? pTarget->GetPhysicalArea()[i] : none;
        }
        key.viewport.vtable = agl::record::GetViewportVirtuals();
        key.viewport.bounds = {.x0 = FLT_MAX,
                               .y0 = FLT_MAX,
                               .x1 = -FLT_MAX,
                               .y1 = -FLT_MAX,
                               .mode = agl::s_ViewportMode,
                               .depthNear = 0.0f,
                               .depthFar = 1.0f};
    }

    void TellObserver(const RenderPassKey& key, PassDrawEventKind kind) {
        const void* pObserver = &view.observer;
        if (engine::HasVirtuals(pObserver, engine::pEmptyViewObserver)) return;
        PassDrawEvent event;
        event.pHolder = &holder.GetJobHolder();
        event.kind = nn::util::ToUnderlying(kind);
        event.passKind = key.passKind;
        event.pOwner = &view;
        event.pOwner2 = &view;
        engine::Invoke(pObserver, &event);
    }

    /// (f_806811d0)
    void Draw(RenderQueue& queue, s32 group, const Step& step) {
        RenderPassKey key;
        FillKey(key, step, group);
        if (!isQuiet) TellObserver(key, PassDrawEventKind::Begin);
        RecordPassInline(queue, holder, key, view, RenderJobRange{.start = 0, .count = -1},
                         isQuiet ? kInline_TextureHandles : 0, nullptr, pInlineArg);
        if (!isQuiet) TellObserver(key, PassDrawEventKind::End);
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
    if (camera != XluZPrePassCamera::Second && camera != XluZPrePassCamera::Third) camera = XluZPrePassCamera::First;
    GroupsDraw draw(groups, holder, view, itemMask, isQuiet, pInlineArg, camera);
    const s32 count = groups.list.count;
    for (s32 i = 0; i < count; ++i) draw.DrawGroup(static_cast<s16>(groups.list.ppList[i]->index));
}

}  // namespace gsys
