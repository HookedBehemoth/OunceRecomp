#include "agl/agl_CubeMap.h"
#include "agl/agl_OcclusionDepth.h"
#include "gsys/gsys_RenderPipeline.h"
#include "nn/util/util_MinMax.h"
#include "sead/sead_PtrArray.h"

#include "gsys/gsys_PassKeyDraw.h"
#include "gsys/gsys_Reflection.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <compare>
#include <iterator>

namespace gsys {

namespace {

constexpr PassWord kOpaWord = PassWord::JobMaskQueue | PassWord::JobMaskSel20 | PassWord::JobMaskSel80 | PassWord::MarksFirstView;
constexpr u64 SortKey_BuildBits = 0xfull << 44;   // bits 44..47: cleared by the build, then bit 45
constexpr u64 SortKey_Bit45 = 1ull << 45;
constexpr s32 SortKey_ClassShift = 62;            // bits 62..63: the key's class
constexpr u64 SortKey_Class10 = 2;
constexpr u64 SortKey_Class00 = 0;
constexpr u16 RecordState_KeyBit45 = 1u << 11;
constexpr u16 ItemFlag_KeepsRequired = 1u << 8;   // the record's mask stays in the queue's required mask
constexpr u16 NoGroup = 0xffff;

// ---- the pass keys ----

namespace PassIndex {
constexpr s32 StaticDepthShadow = 0;
constexpr s32 FirstCascade = 1;      // 1..4: the sun shadow's cascades
constexpr s32 ZPrePass = 5;
constexpr s32 ZPrePassBlend = 6;
constexpr s32 GBufferOpa = 7;        // 7..0xa: the G-buffer passes
constexpr s32 GBufferXluToOpa = 0xa;
constexpr s32 PreDeferred = 0xb;     // 0xb, 0xc
constexpr s32 PreDeferredXlu = 0xc;
constexpr s32 GBufferXlu = 0xd;
constexpr s32 Deferred = 0xe;
constexpr s32 ReflectionOpa = 0xf;   // 0xf..0x12: the reflection passes
constexpr s32 ReflectionZOpa = 0x10;
constexpr s32 ReflectionXlu = 0x11;
constexpr s32 ReflectionZXlu = 0x12;
constexpr s32 DepthSilhouette = 0x13;
constexpr s32 AfterDepthSilhouette = 0x14;
constexpr s32 Opa = 0x15;
constexpr s32 XluDepthFill = 0x16;
constexpr s32 XluSeal = 0x17;
constexpr s32 OpaWater = 0x18;
constexpr s32 XluWater = 0x19;
constexpr s32 Xlu = 0x1a;
constexpr s32 OpaIndirect = 0x1b;
constexpr s32 XluIndirect = 0x1c;
constexpr s32 XluIndirectPtcl = 0x1d;
constexpr s32 ReducedBuffer = 0x1e;
constexpr s32 ReducedBufferQuat = 0x1f;
constexpr s32 AfterToneMapping = 0x20;
constexpr s32 OutlineZOnly = 0x21;
constexpr s32 OutlineOpa = 0x22;
}  // namespace PassIndex

/// The queue of each pass: 1 for the translucent passes, 5 (or 0) for the z pre-passes, 2 and 3 for the reflection's
/// z pre-passes, 4 for the shadow passes, 0 for the others
constexpr u64 PassBit(s32 index) { return 1ull << index; }
constexpr u64 Queue1Passes =
    PassBit(PassIndex::GBufferOpa + 1) | PassBit(PassIndex::GBufferXluToOpa) | PassBit(PassIndex::PreDeferred) |
    PassBit(PassIndex::PreDeferredXlu) | PassBit(PassIndex::GBufferXlu) | PassBit(PassIndex::Deferred) |
    PassBit(PassIndex::ReflectionXlu) | PassBit(PassIndex::XluDepthFill) | PassBit(PassIndex::XluSeal) |
    PassBit(PassIndex::XluWater) | PassBit(PassIndex::Xlu) | PassBit(PassIndex::XluIndirect) |
    PassBit(PassIndex::XluIndirectPtcl) | PassBit(PassIndex::ReducedBuffer) | PassBit(PassIndex::ReducedBufferQuat) |
    PassBit(PassIndex::AfterToneMapping);
constexpr u64 Queue5Passes = (1ull << PassIndex::ZPrePass) | (1ull << PassIndex::ZPrePassBlend);
static_assert(Queue1Passes == 0x1f6c27d00ull);

constexpr u32 SunShadowPassByte = 8;
constexpr u32 CascadeViewIndexBase = 5;
constexpr u32 CascadePassKindBase = 9;
constexpr u32 CascadeItemMaskAll = 0xf;
constexpr u32 SecondaryItemMask = 0x20;
constexpr u8 CascadeChannel8Variant = 0x5a;
constexpr u8 CascadeChannel8 = 0x5c;
constexpr u8 ReflectionChannel8 = 0x5c;
constexpr u32 ToneTargetVfxGroup = 0x13;

/// Both a scissor and a viewport of the size-wide square at the origin side of 0 (negative sizes: below it)
void SetPassKeySquare(RenderPassKey& key, s32 width, s32 height) {
    const f32 x0 = static_cast<f32>(nn::util::Min(width, 0)), y0 = static_cast<f32>(nn::util::Min(height, 0));
    const f32 x1 = static_cast<f32>(static_cast<u32>(nn::util::Max(width, 0)));
    const f32 y1 = static_cast<f32>(static_cast<u32>(nn::util::Max(height, 0)));
    key.scissor[0] = x0, key.scissor[1] = y0, key.scissor[2] = x1, key.scissor[3] = y1;
    key.viewport.bounds.x0 = x0, key.viewport.bounds.y0 = y0;
    key.viewport.bounds.x1 = x1, key.viewport.bounds.y1 = y1;
}

/// The target format's channels (each written channel's byte into its slot), channel 8 the config's
void SetPassKeyTargetChannels(RenderPassKey& key, const RenderTargetFormat& format, const RenderPassConfig& config) {
    std::fill(std::begin(key.channels), std::end(key.channels), 0);
    for (s32 c = 0; c < RenderTargetFormat::ChannelCount; c++) {
        if ((format.drawn.channelMask & (1u << c)) == 0) continue;
        const RenderTargetChannel& channel = format.channels[c];
        const u32 value = c == RenderTargetFormat::Channel3 ? config.channelByte : channel.value;
        if (channel.slot >= 0 && channel.slot < 10) key.channels[channel.slot] = static_cast<u8>(value);
    }
    key.channels[8] = static_cast<u8>(config.channelByte8);
}

bool HasTargetChannels(const RenderTargetFormat& format) {
    return ((format.drawn.channelMask | format.merged.channelMask) & 0x1f) != 0;
}

u64 MakeU64(const u32 words[2]) { return words[0] | static_cast<u64>(words[1]) << 32; }

}  // namespace

void InitPassKey(RenderPassKey& key, const PassKeyWords& words, u64 viewportVtable) {
    key.itemMask = words.itemMask;
    key.passByte = words.passByte;
    key.viewIndex = words.viewIndex;
    key.subIndex = RenderPassKey::NoSubIndex;
    key.instanceMask = 0;
    key.tableIndex = words.tableIndex;
    key.passFlags = words.passFlags;
    key.channelMask = 0xffffffffull;
    key.unk28 = 1;
    key.slotOverride = -1;
    key.passKind = -1;
    key.cascade = 0;
    std::fill(std::begin(key.blendColor), std::end(key.blendColor), 1.0f);
    key.registeredMask = 0;
    key.perShapeDraw = {};
    key.pName = words.pName;
    key.scissor[0] = key.scissor[1] = FLT_MAX;
    key.scissor[2] = key.scissor[3] = -FLT_MAX;
    key.viewport.vtable = viewportVtable;
    key.viewport.bounds.x0 = key.viewport.bounds.y0 = FLT_MAX;
    key.viewport.bounds.x1 = key.viewport.bounds.y1 = -FLT_MAX;
    key.viewport.bounds.mode = agl::s_ViewportMode;
    key.viewport.bounds.depthNear = 0.0f;
    key.viewport.bounds.depthFar = 1.0f;
    std::fill(std::begin(key.channels), std::end(key.channels), 0);
    key.jobHintMode = words.jobHintMode;
}

void SetPassKeyRects(RenderPassKey& key, const f32 scissor[4], const agl::Viewport& viewport) {
    std::copy(scissor, scissor + 4, key.scissor);
    key.viewport.bounds = viewport.bounds;
}

void SetPassKeyChannels(RenderPassKey& key, u32 byte0, u32 byte8) {
    std::fill(std::begin(key.channels), std::end(key.channels), 0);
    key.channels[0] = static_cast<u8>(byte0);
    key.channels[8] = static_cast<u8>(byte8);
}

u32 GetCoreIndex(nn::os::TlsSlot slot) {
    const u64 value = nn::os::GetTlsValue(slot);
    if (value == 0) return static_cast<u32>(nn::os::GetCurrentCoreNumber());
    return static_cast<u32>(value) - 1;
}

u32 CallViewPass(RmViewRecord& view, agl::JobHolder& holder, s32 index) {
    RenderPassEntry& entry = view.passes[index];
    if (!NN_UTIL_HAS_ANY(entry.flags, RenderPassEntryFlag::On)) return 0;
    PassCallKey call;
    call.key = entry.key;   // (the viewport copy constructed: its vtable word the class's)
    call.pQueue = &view.pQueues[GetPassQueueIndex(index, view.flags54dc)];
    call.range = 0xffffffff00000000ull;   // start 0, count -1: the whole queue
    call.pOut = &entry.out;
    DrawPassByKey(view, holder, call);
    return 1;
}

u32 GetPassQueueIndex(s32 index, u16 viewFlags54dc) {
    if (static_cast<u32>(index) <= static_cast<u32>(PassIndex::AfterToneMapping)) {
        const u64 bit = 1ull << index;
        if (bit & Queue1Passes) return 1;
        if (bit & Queue5Passes) return (viewFlags54dc & RmViewRecord::Flag54dc_Queue5) != 0 ? 5 : 0;
        if (index == PassIndex::ReflectionZOpa) return 2;
    }
    if (static_cast<u32>(index) < static_cast<u32>(PassIndex::ZPrePass)) return 4;
    return index == PassIndex::ReflectionZXlu ? 3 : 0;
}

void RenderPipeline::MakeCascadeKey(RenderPassKey& key, const RmViewRecord& view, u32 cascade, bool secondary,
                                    u64 viewportVtable) const {
    const SunShadowModule& module = shadowModule;
    const SunShadow& shadow = module.pShadows[view.viewSlot < module.shadowCount ? view.viewSlot : 0];
    PassKeyWords words;
    words.itemMask = secondary ? SecondaryItemMask
                     : NN_UTIL_HAS_ANY(module.flags, SunShadowModuleFlag::AllCascades) ? CascadeItemMaskAll
                                                                               : 1u << (cascade & 31);
    words.passByte = SunShadowPassByte;
    words.viewIndex = cascade + CascadeViewIndexBase;
    words.tableIndex = 2;
    words.passFlags = PassWord::PassGroupUnk4;
    if (!NN_UTIL_HAS_ANY(module.flags, SunShadowModuleFlag::NoDepthClamp)) words.passFlags = words.passFlags | PassWord::DepthClamp;
    words.passFlags = words.passFlags | static_cast<PassWord>(((nn::util::ToUnderlying(module.flags) >> SunShadowModuleKeyBit19Shift) & 1) *
                                                            nn::util::ToUnderlying(PassWord::PassGroupUnk8));
    words.pName = "Model(DepthShadow/ZOnly)";
    words.jobHintMode = RenderJobHintMode::Half;
    InitPassKey(key, words, viewportVtable);
    key.instanceMask = 8;
    key.cascade = static_cast<s32>(cascade);
    key.passKind = static_cast<s32>(cascade + CascadePassKindBase);
    SetPassKeySquare(key, shadow.target.mapWidth, shadow.target.mapHeight);
    key.channels[8] = shadow.target.keyVariant != 0 ? CascadeChannel8Variant : CascadeChannel8;
}

bool RenderPipeline::IsToneTargetOn(const RmViewRecord& view) const {
    if (NN_UTIL_HAS_ANY(flags2ef9, PipelineFlag2ef9::ToneTarget)) return true;
    if (NN_UTIL_HAS_ANY(flags2ee1, PipelineOutputFlag::ToneTarget)) return true;
    if (!HasVfxEmitterGroup(view, ToneTargetVfxGroup) &&
        !NN_UTIL_HAS_ANY(view.passes[PassIndex::AfterToneMapping].flags, RenderPassEntryFlag::On))
        return false;
    return NN_UTIL_HAS_ANY(pPassConfig->flags, RenderPassConfigFlag::ToneTarget);
}

void RenderPipeline::InitPass(RmViewRecord& view, s32 index, u64 viewportVtable) {
    if (index < 0 || index >= RenderPassCount) return;
    const u32 setIndex = static_cast<u32>(view.queueSet) < queueSetCount ? static_cast<u32>(view.queueSet) : 0;
    RenderQueue& queue = pQueueSets[setIndex].queues[GetPassQueueIndex(index, view.flags54dc)];

    const RenderPassConfig& config = *pPassConfig;
    const RenderPassConfigEntry& entry = config.GetEntry(view.viewSlot);
    const RenderTargetFormat& format = *entry.pFormat;
    RenderPassKey key;
    switch (index) {
    case PassIndex::StaticDepthShadow: {
        InitPassKey(key, {0x10, SunShadowPassByte, 9, 0, PassWord::PassGroupUnk4, "Model(StaticDepthShadow/ZOnly)", 0},
                    viewportVtable);
        key.instanceMask = 0x10;
        SetPassKeySquare(key, shadowModule.staticShadowSize, shadowModule.staticShadowSize);
        key.channels[8] = static_cast<u8>(shadowModule.staticShadowChannel);
        break;
    }
    case PassIndex::FirstCascade:
    case PassIndex::FirstCascade + 1:
    case PassIndex::FirstCascade + 2:
    case PassIndex::FirstCascade + 3:
        MakeCascadeKey(key, view, static_cast<u32>(index - PassIndex::FirstCascade), false, viewportVtable);
        break;
    case PassIndex::ZPrePass: {
        const DeferredOptions& deferred = *pDeferredOptions;
        PassWord flags = NN_UTIL_HAS_ANY(flags2ef9, PipelineFlag2ef9::ZPrePassColorWrite) ? PassWord::RegisterQueue | PassWord::ColorWrite : PassWord::RegisterQueue;
        if (deferred.geometryCullingZPrePass & ((view.flags54dc & RmViewRecord::Flag54dc_Highlight) != 0))
            flags = flags | PassWord::ClaimsFirstView;
        const bool selectable = (deferred.zPrePassSelectable & 1) != 0;
        if (!selectable) flags = flags | PassWord::JobMaskQueue | PassWord::JobMaskSel40;
        InitPassKey(key, {selectable ? 0x40u : 0x10u, 2, 0, 4, flags,
                          selectable ? "Model(ZPrePass/Selectable)" : "Model(ZPrePass)", 0},
                    viewportVtable);
        key.passKind = selectable ? 2 : 3;
        SetPassKeyRects(key, entry.targetBuffer.GetPhysicalArea(), entry.viewport);
        if (HasTargetChannels(format)) SetPassKeyTargetChannels(key, format, config);
        else SetPassKeyChannels(key, config.channelByte, config.channelByte8);
        break;
    }
    case PassIndex::ZPrePassBlend:
        InitPassKey(key, {0x20, 2, 0, 4, PassWord::RegisterQueue | PassWord::JobMaskQueue | PassWord::JobMaskSel40, "Model(ZPrePass/Blend)", 2}, viewportVtable);
        key.passKind = 6;
        SetPassKeyRects(key, entry.targetBuffer.GetPhysicalArea(), entry.viewport);
        if (HasTargetChannels(format)) SetPassKeyTargetChannels(key, format, config);
        else SetPassKeyChannels(key, config.channelByte, config.channelByte8);
        break;
    case PassIndex::GBufferOpa: {
        const bool highlight =
            pDeferredOptions->geometryCullingGBuffer & ((view.flags54dc & RmViewRecord::Flag54dc_Highlight) != 0);
        InitPassKey(key, {0x10, 3, 0, 7, highlight ? PassWord::RegisterQueue | PassWord::JobMaskQueue | PassWord::JobMaskSel20 | PassWord::JobMaskSel80 | PassWord::ClaimsFirstView
                                              : PassWord::RegisterQueue | PassWord::JobMaskQueue | PassWord::JobMaskSel20 | PassWord::JobMaskSel80, "Model(GBuffer/Opa+AlphaMask)", 0},
                    viewportVtable);
        key.passKind = 4;
        SetPassKeyRects(key, entry.targetBuffer.GetPhysicalArea(), entry.viewport);
        SetPassKeyTargetChannels(key, format, config);
        key.channelMask = MakeU64(format.gbufferWord);
        key.unk28 = format.gbufferWord28;
        break;
    }
    case PassIndex::GBufferOpa + 1:
        InitPassKey(key, {0x200, 3, 0, 8, PassWord::PassGroupUnk4 | PassWord::JobMaskQueue | PassWord::JobMaskSel80, "Model(GBuffer/XluSeal)", 2}, viewportVtable);
        key.passKind = 5;
        SetPassKeyRects(key, entry.targetBuffer.GetPhysicalArea(), entry.viewport);
        SetPassKeyTargetChannels(key, format, config);
        key.channelMask = MakeU64(format.gbufferWord);
        key.unk28 = format.gbufferWord28;
        break;
    case PassIndex::GBufferOpa + 2:
        InitPassKey(key, {0x20, 3, 0, 9, PassWord::RegisterQueue | PassWord::JobMaskQueue | PassWord::JobMaskSel80, "Model(GBuffer/Opa+AlphaMask/Blend)", 2}, viewportVtable);
        key.passKind = 6;
        SetPassKeyRects(key, entry.targetBuffer.GetPhysicalArea(), entry.viewport);
        SetPassKeyTargetChannels(key, format, config);
        key.channelMask = MakeU64(format.gbufferBlendWord);
        key.unk28 = format.gbufferBlendWord28;
        break;
    case PassIndex::GBufferXluToOpa:
        InitPassKey(key, {0x40, 0, 0, 0xa, PassWord::BlendAlpha | PassWord::NoBlendClass | PassWord::JobMaskQueue | PassWord::JobMaskSel80, "Model(GBuffer/XluToOpa)", 2}, viewportVtable);
        key.passKind = 7;
        SetPassKeyRects(key, entry.halfColorBuffer.GetPhysicalArea(), entry.viewportB);
        SetPassKeyTargetChannels(key, format, config);
        break;
    case PassIndex::PreDeferred:
    case PassIndex::PreDeferredXlu: {
        const bool xlu = index == PassIndex::PreDeferredXlu;
        InitPassKey(key, {xlu ? 0x2000u : 0x1000u, 0, 1, xlu ? 0xc : 0xb, PassWord::None,
                          xlu ? "Model(PreDeferredShading(Xlu))" : "Model(PreDeferredShading)", 2},
                    viewportVtable);
        if (pShading != nullptr) {
            const ShadingRecord& record =
                pShading->pRecords[view.viewSlot < pShading->recordCount ? view.viewSlot : 0];
            key.channelMask = record.queueWord | 1ull << 32;
            SetPassKeyRects(key, entry.halfColorBuffer.GetPhysicalArea(), entry.viewportB);
            std::copy(std::begin(record.channels), std::end(record.channels), key.channels);
        }
        break;
    }
    case PassIndex::GBufferXlu:
        InitPassKey(key, {0x20, 3, 0, 0xd, PassWord::JobMaskSel80, "Model(GBuffer/Xlu)", 2}, viewportVtable);
        key.passKind = 8;
        SetPassKeyRects(key, entry.targetBuffer.GetPhysicalArea(), entry.viewport);
        SetPassKeyTargetChannels(key, format, config);
        key.channelMask = MakeU64(format.gbufferBlendWord);
        key.unk28 = format.gbufferBlendWord28;
        break;
    case PassIndex::ReflectionOpa:
    case PassIndex::ReflectionZOpa:
    case PassIndex::ReflectionXlu:
    case PassIndex::ReflectionZXlu: {
        static constexpr const char* Names[] = {"Model(Reflection/Opa+AlphaMask)",
                                                "Model(Reflection/XluZPrePass/Opa+AlphaMask)", "Model(Reflection/Xlu)",
                                                "Model(Reflection/XluZPrePass/Xlu)"};
        InitPassKey(key, {0x20000000, 6, 3, 3, PassWord::None, Names[index - PassIndex::ReflectionOpa], 1}, viewportVtable);
        const ReflectionTarget* pTarget = pReflection;
        if (pTarget == nullptr) break;
        const f32* scissor = entry.targetBuffer.GetPhysicalArea();
        const f32 width = pTarget->scaleX * static_cast<f32>(ConvertToU32Saturated(scissor[2] - scissor[0]));
        const f32 height = pTarget->scaleY * static_cast<f32>(ConvertToU32Saturated(scissor[3] - scissor[1]));
        const f32 x0 = width > 0.0f ? 0.0f : width, x1 = width > 0.0f ? width : 0.0f;
        const f32 y0 = height > 0.0f ? 0.0f : height, y1 = height > 0.0f ? height : 0.0f;
        key.scissor[0] = x0, key.scissor[1] = y0, key.scissor[2] = x1, key.scissor[3] = y1;
        key.viewport.bounds.x0 = x0, key.viewport.bounds.y0 = y0;
        key.viewport.bounds.x1 = x1, key.viewport.bounds.y1 = y1;
        SetPassKeyChannels(key, GetReflectionTargetFormat(*pTarget), ReflectionChannel8);
        break;
    }
    case PassIndex::OpaWater:
    case PassIndex::XluWater: {
        const bool xlu = index == PassIndex::XluWater;
        InitPassKey(key, {xlu ? 0x400u : 0x100u, 0, 0, 0x13, PassWord::JobMaskQueue | PassWord::JobMaskSel80, xlu ? "Model(XluWater)" : "Model(OpaWater)", 2},
                    viewportVtable);
        if (pOptions->waterResolutionHalf != 0)
            SetPassKeyRects(key, entry.halfColorBuffer.GetPhysicalArea(), entry.viewportB);
        else SetPassKeyRects(key, entry.targetBuffer.GetPhysicalArea(), entry.viewport);
        SetPassKeyChannels(key, static_cast<u32>(config.reducedChannelByte), config.reducedChannelByte8);
        break;
    }
    case PassIndex::ReducedBuffer:
        InitPassKey(key, {4, 0, 1, 0x16, PassWord::JobMaskQueue | PassWord::JobMaskSel80, "Model(ReducedBuffer/Xlu)", 3}, viewportVtable);
        SetPassKeyRects(key, entry.halfColorBuffer.GetPhysicalArea(), entry.viewportB);
        SetPassKeyChannels(key, static_cast<u32>(config.reducedChannelByte), config.reducedChannelByte8);
        break;
    case PassIndex::ReducedBufferQuat:
        InitPassKey(key, {8, 0, 1, 0x17, PassWord::JobMaskQueue | PassWord::JobMaskSel80, "Model(ReducedBufferQuat/Xlu)", 3}, viewportVtable);
        SetPassKeyRects(key, entry.scissorC, entry.viewportC);
        SetPassKeyChannels(key, static_cast<u32>(config.reducedChannelByte), config.reducedQuatChannelByte8);
        break;
    case PassIndex::AfterToneMapping: {
        InitPassKey(key, {0x4000, 0, 0, 0x1a, PassWord::None, "Model(AfterToneMapping)", 3}, viewportVtable);
        const DeferredOptions& deferred = *pDeferredOptions;
        bool toneMapped = deferred.filterAa == 1 && frameFilter.isOn == 1 && frameFilter.amount > 0.0f;
        if (!toneMapped && deferred.ndsr == 1 && pToneGate->enable == 1 &&
            (pToneGate->viewMask & (1u << (view.viewSlot & 31))) != 0)
            toneMapped = true;
        if (!toneMapped && NN_UTIL_HAS_ANY(flags2ee1, PipelineOutputFlag::ToneMapped)) toneMapped = true;
        if (!toneMapped && IsToneTargetOn(view)) toneMapped = true;
        const bool main = toneMapped && NN_UTIL_HAS_ANY(entry.flags, RenderPassConfigEntryFlag::ToneMappedTarget);
        const agl::RenderBuffer& buf = main ? entry.targetBuffer : entry.preToneBuffer;
        SetPassKeyRects(key, buf.GetPhysicalArea(), main ? entry.viewport : entry.preToneViewport);
        for (s32 j = 0; j < 8; j++) {
            const agl::RenderTargetColor* pColor = buf.GetRenderTargetColor(j);
            key.channels[j] = pColor ? static_cast<u8>(pColor->GetFormat()) : 0;
        }
        const agl::RenderTargetDepth* pDepth = buf.GetRenderTargetDepth();
        key.channels[8] = pDepth ? static_cast<u8>(pDepth->GetFormat()) : 0;
        break;
    }
    case PassIndex::OutlineZOnly:
    case PassIndex::OutlineOpa: {
        const bool zOnly = index == PassIndex::OutlineZOnly;
        InitPassKey(key, {4, zOnly ? 1u : 5u, 0, zOnly ? 0xf : 0x10, zOnly ? PassWord::KeepClassMask | PassWord::JobMaskQueue : PassWord::BlendAlpha | PassWord::JobMaskQueue,
                          zOnly ? "Model(Outline/ZOnly)" : "Model(Outline/Opa+AlphaMask)", 2},
                    viewportVtable);
        SetPassKeyRects(key, entry.targetBuffer.GetPhysicalArea(), entry.viewport);
        SetPassKeyChannels(key, config.channelByte, config.channelByte8);
        break;
    }
    default: {
        // the passes on the main scissor and viewport with the config's channel bytes
        PassKeyWords words;
        words.jobHintMode = 2;
        words.passFlags = PassWord::JobMaskQueue | PassWord::JobMaskSel80;
        switch (index) {
        case PassIndex::Deferred:
            words.itemMask = 0x800, words.tableIndex = 0xe, words.passFlags = PassWord::None, words.pName = "Model(DeferredShading)";
            break;
        case PassIndex::DepthSilhouette:
            words.itemMask = 1, words.passByte = 4, words.tableIndex = 0xf, words.passFlags = PassWord::KeepClassMask | PassWord::BlendAlpha;
            words.pName = "Model(DepthSilhouette/ZOnly)";
            break;
        case PassIndex::AfterDepthSilhouette:
            words.itemMask = 3, words.tableIndex = 0xf, words.passFlags = PassWord::JobMaskQueue;
            words.pName = "Model(AfterDepthSilhouette/Opa+AlphaMask)";
            break;
        case PassIndex::Opa:
            words.itemMask = NN_UTIL_HAS_ANY(flags3b24, PipelineFlag3b24::OpaItemBit9) ? 0x80000200u : 0x80000000u;
            words.tableIndex = 0xf;
                        words.passFlags = NN_UTIL_HAS_ANY(config.flags, RenderPassConfigFlag::MotionBuffer) ? kOpaWord | PassWord::Unk33 : kOpaWord;
            words.pName = "Model(Opa+AlphaMask)";
            words.jobHintMode = 0;
            break;
        case PassIndex::XluDepthFill:
            words.itemMask = 0x10, words.tableIndex = 0xf, words.pName = "Model(XluDepthFill)";
            break;
        case PassIndex::XluSeal:
            words.itemMask = 0x100, words.tableIndex = 0x12, words.passFlags = PassWord::PassGroupUnk4 | PassWord::JobMaskQueue | PassWord::JobMaskSel80, words.pName = "Model(XluSeal)";
            break;
        case PassIndex::Xlu:
            words.itemMask = 0x80000000u, words.tableIndex = 0x14, words.pName = "Model(Xlu)", words.jobHintMode = 0;
            break;
        case PassIndex::OpaIndirect:
            words.itemMask = 8, words.tableIndex = 0x15, words.pName = "Model(OpaIndirect)";
            break;
        case PassIndex::XluIndirect:
            words.itemMask = 1, words.tableIndex = 0x15, words.pName = "Model(XluIndirect)", words.jobHintMode = 3;
            break;
        default:   // XluIndirectPtcl
            words.itemMask = 2, words.tableIndex = 0x15, words.pName = "Model(XluIndirectPtcl)", words.jobHintMode = 3;
            break;
        }
        InitPassKey(key, words, viewportVtable);
        if (index == PassIndex::Opa) key.passKind = 1;
        SetPassKeyRects(key, entry.targetBuffer.GetPhysicalArea(), entry.viewport);
        SetPassKeyChannels(key, config.channelByte, config.channelByte8);
        break;
    }
    }

    // the registration: the queue has records for the key and the pass is on
    const u32 registered = queue.registeredMask;
    key.registeredMask = registered;
    if (queue.recordCount <= 0 || (queue.presentMask & key.itemMask) == 0) return;
    if (!NN_UTIL_HAS_ANY(passEnable[index], PassEnableFlag::Register)) return;
    if (NN_UTIL_HAS_ANY(key.passFlags, PassWord::RegisterQueue)) queue.registeredMask = registered | key.itemMask;
    RenderPassEntry& passEntry = view.passes[index];
    passEntry.key = key;
    passEntry.flags = passEntry.flags | RenderPassEntryFlag::On;
    if (!NN_UTIL_HAS_ANY(jobFlags3b15, PipelineFlag3b15::Jobs) || !NN_UTIL_HAS_ANY(passEnable[index], PassEnableFlag::Jobs)) return;
    CutQueueJobs(&view, &queue, &passEntry.key);
}

u32 GetReflectionTargetFormat(const ReflectionTarget& target) {
    constexpr u32 kFormats[] = {0x23, 0x1e, 0x1a, 0x2c};
    return kFormats[target.formatIndex];
}

void RenderPipeline::CreateViewPasses(RmViewRecord& view, u64 viewportVtable) {
    const SunShadowModule& module = shadowModule;
    const DepthShadowParam& shadowParam = *module.pParam;
    const RenderPassConfig& config = *pPassConfig;
    const RenderOptions& options = *pOptions;
    const DeferredOptions& deferred = *pDeferredOptions;
    const u32 slot = view.viewSlot;

    // the sun shadow's cascades, when the view's shadow is its own
    if (shadowParam.createDepthShadow == 1 && shadowParam.depthShadow == 1 && (shadowParam.maskedLightShadowOnly & 1) == 0 &&
        (module.viewEnable & (1u << (slot & 31))) != 0) {
        const u32 own = slot < module.shadowCount ? slot : 0;
        u32 drawn = own;
        if ((module.overrideEnable & 1) && static_cast<s32>(slot) == module.overrideMaskView) {
            const u32 shadow = static_cast<u32>(module.overrideShadowView);
            drawn = shadow < module.shadowCount ? shadow : 0;
        }
        if (drawn == own) {
            const s32 cascades = module.pShadows[own].cascadeCount;
            for (s32 i = 1; i <= cascades; i++) InitPass(view, i, viewportVtable);
        }
    }
    if ((view.flags54dc & RmViewRecord::Flag54dc_StaticDepthShadow) &&
        NN_UTIL_HAS_ANY(module.flags, SunShadowModuleFlag::StaticDepthShadow) && shadowParam.staticDepthShadow == 1 &&
        (module.staticShadowFlags & 3))
        InitPass(view, PassIndex::StaticDepthShadow, viewportVtable);
    if (pReflection != nullptr && pProbeOptions->reflection == 1 &&
        (view.flags54d8 & RmViewRecord::Flag54d8_Reflection)) {
        InitPass(view, PassIndex::ReflectionOpa, viewportVtable);
        InitPass(view, PassIndex::ReflectionXlu, viewportVtable);
    }
    if (deferred.zPrePass == 1 && (view.flags54dc & RmViewRecord::Flag54dc_ZPrePass)) {
        InitPass(view, PassIndex::ZPrePass, viewportVtable);
        if ((options.gBuffer & 1) == 0) InitPass(view, PassIndex::ZPrePassBlend, viewportVtable);
        if (view.flags54dc & RmViewRecord::Flag54dc_Queue5) {
            const u32 setIndex = static_cast<u32>(view.queueSet) < queueSetCount ? static_cast<u32>(view.queueSet) : 0;
            ModelView& set = pQueueSets[setIndex];
            set.queues[0].registeredMask = set.queues[5].registeredMask;
        }
    }
    if (HasTargetChannels(*config.GetEntry(slot).pFormat)) {
        InitPass(view, PassIndex::GBufferOpa, viewportVtable);
        InitPass(view, PassIndex::GBufferOpa + 1, viewportVtable);
        InitPass(view, PassIndex::GBufferOpa + 2, viewportVtable);
    }
    if (deferred.deferredOpaAlphamask == 1 && preDeferredCount >= 1 && pShading != nullptr &&
        NN_UTIL_HAS_ANY(pShading->flags, ShadingSetFlag::PreDeferred)) {
        if (options.xlu == 1) InitPass(view, PassIndex::GBufferXluToOpa, viewportVtable);
        InitPass(view, PassIndex::PreDeferred, viewportVtable);
        InitPass(view, PassIndex::PreDeferredXlu, viewportVtable);
    }
    if (options.xlu == 1) InitPass(view, PassIndex::GBufferXlu, viewportVtable);
    if (deferred.deferredOpaAlphamask == 1 && preDeferredCount >= 1)
        InitPass(view, PassIndex::Deferred, viewportVtable);
    if (options.opaAlphamask == 1) {
        InitPass(view, PassIndex::Opa, viewportVtable);
        InitPass(view, PassIndex::AfterDepthSilhouette, viewportVtable);
    }
    if (pOutlineDepth != nullptr && deferred.outlineSilhouette == 1) {
        InitPass(view, PassIndex::OutlineZOnly, viewportVtable);
        InitPass(view, PassIndex::OutlineOpa, viewportVtable);
    }
    if (options.depthSilhouette == 1) InitPass(view, PassIndex::DepthSilhouette, viewportVtable);
    if (options.xluWater == 1) {
        InitPass(view, PassIndex::OpaWater, viewportVtable);
        InitPass(view, PassIndex::XluWater, viewportVtable);
    }
    if (options.xlu == 1) {
        InitPass(view, PassIndex::XluDepthFill, viewportVtable);
        InitPass(view, PassIndex::Xlu, viewportVtable);
    }
    if (options.xluSeal == 1) InitPass(view, PassIndex::XluSeal, viewportVtable);
    if (options.xluIndirect == 1) {
        InitPass(view, PassIndex::OpaIndirect, viewportVtable);
        InitPass(view, PassIndex::XluIndirect, viewportVtable);
        InitPass(view, PassIndex::XluIndirectPtcl, viewportVtable);
    }
    if (NN_UTIL_HAS_ANY(config.flags, RenderPassConfigFlag::ReducedPasses) &&
        NN_UTIL_HAS_ANY(config.GetEntry(slot).flags6, PassEntryEffectFlag::ReducedPass1e))
        InitPass(view, PassIndex::ReducedBuffer, viewportVtable);
    if (NN_UTIL_HAS_ANY(config.flags, RenderPassConfigFlag::ReducedPasses) && NN_UTIL_HAS_ANY(config.flags, RenderPassConfigFlag::ReducedQuat) &&
        NN_UTIL_HAS_ANY(config.GetEntry(slot).flags6, PassEntryEffectFlag::ReducedPass1f))
        InitPass(view, PassIndex::ReducedBufferQuat, viewportVtable);
    InitPass(view, PassIndex::AfterToneMapping, viewportVtable);

    // the probe set: its list of indices, then its two queues' records cut into jobs per listed index
    agl::env::CubeManager* pSet = pProbes;
    if (pSet != nullptr && pProbeOptions->envCubeMap == 1 && (view.flags54dc & RmViewRecord::Flag54dc_StaticDepthShadow)) {
        pSet->listCount = 0;
        s32 index = 0;
        for (s32 j = 0; j < pSet->entryCount; j++) {
            const agl::env::CubeEntry& probe = pSet->pEntries[j];
            if (probe.pUnit == nullptr || probe.faceBegin > 5 || probe.faceEnd <= probe.faceBegin) continue;
            const s32 end = nn::util::Min<s32>(probe.faceEnd, 6);
            s32 k = probe.faceBegin;
            do {
                const u32 at = static_cast<u32>(pSet->listCount++);
                pSet->pList[at < pSet->listLimit ? at : 0] = index++;
            } while (++k < end);
        }
        for (s32 i = 0; i < pSet->listCount * 2; i++) {
            const u32 key = static_cast<u32>(i) < pSet->keyCount ? static_cast<u32>(i) : 0;
            CutQueueJobs(&pSet->views, &pSet->queues[i & 1], &pSet->pKeys[key]);
        }
    }
    if (pListener != nullptr) pListener->OnViewEvent(RenderPipelineListener::Event_ViewPassesCreated, *this, view);
}

void SortRecordsByKey(ShapeListRecord** ppRecords, s32 count) {
    if (count < 2) return;
    sead::HeapSort(ppRecords, count, [](const ShapeListRecord* a, const ShapeListRecord* b) { return a->sortKey <=> b->sortKey; });
}

void RenderQueue::Finish() {
    bool hasClass10 = false;
    bool hasClass00 = false;
    for (s32 i = 0; i < recordCount; i++) {
        ShapeListRecord& record = *ppRecords[i];
        const ShapeListItem& item = *record.pItem;
        const u64 key = record.sortKey;
        const bool bit45 = NN_UTIL_HAS_ANY(flags, RenderQueueFlag::KeyBit45) && (record.state & RecordState_KeyBit45) != 0 &&
                           ((item.passedViewsSecond >> (itemBit & 31)) & 1) == 0;
        record.sortKey = (key & ~SortKey_BuildBits) | (bit45 ? SortKey_Bit45 : 0);
        const u64 keyClass = key >> SortKey_ClassShift;
        hasClass10 |= keyClass == SortKey_Class10;
        hasClass00 |= keyClass == SortKey_Class00;
        presentMask |= record.mask;
        if ((item.flags & ItemFlag_KeepsRequired) == 0) requiredMask &= ~record.mask;
        itemBits |= item.unk10;
    }
    flags = (flags & ~(RenderQueueFlag::HasKeyTop10 | RenderQueueFlag::HasKeyTop00)) |
            (hasClass10 ? RenderQueueFlag::HasKeyTop10 : RenderQueueFlag::None) |
            (hasClass00 ? RenderQueueFlag::HasKeyTop00 : RenderQueueFlag::None);
    if (sortMode >= 0 && sortMode <= SortMode_Last) SortRecordsByKey(ppRecords, recordCount);
}

void MaterialGroupList::Build(u16 viewBlockIndex) {
    std::array<u16, MaterialSetEntry::GroupIdMask + 1> groupOfId;   // only the ids of the records are read
    auto groupId = [](const ShapeListRecord& record) -> u16 {
        const ShapeListItem& item = *record.pItem;
        return item.pModel->pMaterialSet->pMaterials[item.materialIndex].groupId & MaterialSetEntry::GroupIdMask;
    };
    count = 0;
    for (const RenderQueue* pQueue : {pFirst, pSecond}) {
        for (s32 i = 0; i < pQueue->recordCount; i++) groupOfId[groupId(*pQueue->ppRecords[i])] = NoGroup;
    }
    for (const RenderQueue* pQueue : {pFirst, pSecond}) {
        for (s32 i = 0; i < pQueue->recordCount; i++) {
            ShapeListRecord& record = *pQueue->ppRecords[i];
            const ModelUnit& model = *record.pItem->pModel;
            const u16 id = groupId(record);
            const f32 depth = model.pLodBlocks[viewBlockIndex].record.viewDepth + model.pSphere[3];
            const u16 minKey = static_cast<u16>(record.sortKey >> 48);
            const u16 group = groupOfId[id];
            if (group == NoGroup) {
                // a new group (count stays when the list is full: the next new group takes the same index)
                const u16 index = static_cast<u16>(count);
                record.subIndex = index;
                groupOfId[id] = index;
                MaterialGroup& entry = pEntries[static_cast<u32>(count) < entryLimit ? count : 0];
                entry.index = index;
                entry.depth = depth;
                entry.minKey = minKey;
                if (count < capacity) ppList[count++] = &entry;
            } else {
                record.subIndex = group;
                MaterialGroup& entry = pEntries[group < entryLimit ? group : 0];
                if (!(entry.depth > depth)) entry.depth = depth;
                if (entry.minKey > minKey) entry.minKey = minKey;
            }
        }
    }
    if (count < 2) return;
    sead::HeapSort(ppList, count, [](const MaterialGroup* a, const MaterialGroup* b) {
        if (a->depth == b->depth) return std::partial_ordering(a->minKey <=> b->minKey);
        return a->depth <=> b->depth;
    });
}

void RenderPipeline::GatherQueueSet(s32 claim) {
    ModelView& set = pQueueSets[static_cast<u32>(claim) < queueSetCount ? claim : 0];
    set.materialGroups.Build(set.viewIndex);
    const bool config13 = NN_UTIL_HAS_ANY(pConfigPipeline->pPassConfig->flags, RenderPassConfigFlag::MotionBuffer);
    set.queueFlags = (set.queueFlags & ~ModelViewQueueFlag::PassConfig13) |
                     (config13 ? ModelViewQueueFlag::PassConfig13 : ModelViewQueueFlag{});
    for (s32 q = 0; q < RenderQueueCount; q++) {
        RenderQueue& queue = set.queues[q];
        if (queue.recordCount < 1) continue;
        queue.sortMode = sortModes[q];
        const s32 index = listCount++;
        if (index < listCapacity) ppList[index] = &queue;
    }
}

void RenderPipeline::SortQueueList() {
    sead::HeapSort(ppList, listCount, [](const RenderQueue* a, const RenderQueue* b) { return b->recordCount <=> a->recordCount; });
}

void RenderPipelineManager::BuildDrawQueues(nn::os::TlsSlot coreSlot) {
    // the setups
    const s32 count = pipelineCount;
    for (s32 i = 0; i < count; i++) {
        const u32 bit = 1u << (i & 31);
        const bool claimed = (setupStarted & bit) != 0;
        setupStarted |= bit;
        if (claimed) continue;
        ppPipelines[i]->SetupQueues();
        setupDone |= bit;
    }
    const u32 allPipelines = ~(0xffffffffu << (count & 31));
    nn::os::YieldThread();

    // the queue sets' gather
    for (s32 i = 0; i < pipelineCount; i++) {
        RenderPipeline& pipeline = *ppPipelines[i];
        GetCoreIndex(coreSlot);   // (read and not used)
        s32 claim = pipeline.gatherClaims++;
        bool gathered = claim == 0 && pipeline.gatherCount == 0;
        if (claim < pipeline.gatherCount) {
            s32 mine = 0;
            do {
                pipeline.GatherQueueSet(claim);
                mine++;
                claim = pipeline.gatherClaims++;
            } while (claim < pipeline.gatherCount);
            const s32 before = pipeline.gathersDone;
            pipeline.gathersDone += mine;
            if (pipeline.gatherCount - before == mine) {
                // this thread completed the pipeline's gather
                pipeline.flags3200 = pipeline.flags3200 & ~PipelineCullFlag::GatherPending;
                if (pipeline.listCount >= 2) pipeline.SortQueueList();
                gathered = true;
            }
        }
        if (gathered) gatherDone |= 1u << (i & 31);
    }
    nn::os::YieldThread();

    // the listed queues' finish, until every pipeline is set up and gathered
    for (;;) {
        const u32 setup = setupDone;
        const u32 gather = gatherDone;
        for (s32 i = 0; i < pipelineCount; i++) {
            const u32 bit = 1u << (i & 31);
            if ((setup & bit) == 0 || (gather & bit) == 0) continue;
            RenderPipeline& pipeline = *ppPipelines[i];
            GetCoreIndex(coreSlot);   // (read and not used)
            s32 claim = pipeline.finishClaims++;
            if (claim >= pipeline.listCount) continue;
            s32 mine = 0;
            do {
                RenderQueue& queue = *pipeline.ppList[claim];
                if (queue.recordCount >= 1) queue.Finish();
                mine++;
                claim = pipeline.finishClaims++;
            } while (claim < pipeline.listCount);
            pipeline.finishesDone += mine;
        }
        nn::os::YieldThread();
        for (s32 i = 0; i < pipelineCount; i++) {
            RenderPipeline& pipeline = *ppPipelines[i];
            RenderViewUpdateArg arg;
            arg.coreIndex = GetCoreIndex(coreSlot);
            pipeline.UpdateViews(arg);
        }
        nn::os::YieldThread();
        if (gather == allPipelines && setup == allPipelines) return;
        WaitForPipelines();
    }
}

}  // namespace gsys
