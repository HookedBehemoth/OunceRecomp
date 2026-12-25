
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_ViewCreate.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"

// The debug readback's part of a view's start: the lines that the GPU wrote in an earlier frame are told on

namespace gsys {

namespace {

constexpr f32 kUnit = 65535.0f;
constexpr f32 kPlaces = 16.0f;
constexpr u32 kSetupBit1 = 1u << 1;
constexpr u32 kSetupBit2 = 1u << 2;
constexpr u32 kSetupBit3 = 1u << 3;

/// An element of the block's current copy: its only member
u8* GetElementData(const agl::UniformBlock& block, s32 element) {
    return block.GetCpuAddress() + static_cast<s64>(static_cast<s32>(block.GetAlignedSize())) * element +
           block.GetLayout()->pMembers[0].offset;
}

const GpuDebugBlock& ReadElement(const agl::UniformBlock& block, s32 element) {
    const u8* pData = GetElementData(block, element);
    block.AskCpuRead(sizeof(GpuDebugBlock));
    return *reinterpret_cast<const GpuDebugBlock*>(pData);
}

template <typename T>
void SetBit(T& flags, u32 bit, bool isOn) {
    flags = static_cast<T>(isOn ? flags | bit : flags & ~bit);
}

/// The depth (negative) of a part of the target's range
f32 GetDepth(const GpuDebugTarget& target, u32 part) {
    return static_cast<f32>(part) / -kUnit * (target.frustum.farZ - target.frustum.nearZ) - target.frustum.nearZ;
}

void SetPlace(f32 (&out)[2], const GpuDebugTarget& target, u32 packed) {
    out[0] = static_cast<f32>(packed >> 16) / kUnit * kPlaces;
    out[1] = GetDepth(target, packed & 0xffff);
}

}  // namespace

void ViewWorkEndD8::ReadValues(View& view) {
    constexpr f32 kTurn = 6.2831855f;
    view.readback.InvalidateElement(0);
    for (s32 y = 0; y < height; ++y) {
        for (s32 x = 0; x < width; ++x) {
            f32 value = reinterpret_cast<const f32*>(GetElementData(view.readback, 0))[width * y + x];
            if (kind == Kind_Angle) value = (value < 0.0f ? value + kTurn : value) / kTurn;
            view.pValues[view.stride * y + x] = value;
        }
    }
}

void ViewWorkEndD8::Update() {
    constexpr s32 kKindUnk1 = 1;
    constexpr s32 kStateUnk1 = 1;
    if (!NN_UTIL_HAS_ANY(flags, ViewWorkEndD8Flag::On)) return;
    for (s32 i = 0; i < viewCount; ++i) ReadValues(pViews[i]);
    for (s32 i = 0; i < viewCount; ++i) {
        pViews[i].block.SetCurrentCopy(pViews[i].block.GetNextCopy());
        pViews[i].readback.SetCurrentCopy(pViews[i].readback.GetNextCopy());
    }
    constants.FlipCopy();
    struct Constants {
        f32 unk00;
        u32 unk04;
        u32 unk08;
    };
    *reinterpret_cast<Constants*>(GetElementData(constants, 0)) = {100.0f, unk14c, unk150};
    constants.FlushElement(0);
    if (kind != kKindUnk1) state = kStateUnk1;
}

void ViewWorkEnd::ReadLines(GpuDebugTarget& target) {
    const f32 range = target.frustum.farZ - target.frustum.nearZ;
    const s32 count = static_cast<s32>(nn::util::Min(static_cast<u32>(target.blockCount), target.requestCount));
    for (s32 i = 0; i < count; ++i) {
        const GpuDebugRequest& request = target.pRequests[i];
        const agl::ShaderStorageBlock& blocks = target.blocks;
        blocks.InvalidateElement(static_cast<u32>(i));
        const GpuDebugBlock& block = ReadElement(blocks, i);
        const s32 samples = static_cast<s32>(block.sampleCount);
        const f32 part = static_cast<f32>(block.total) / kUnit;
        const f32 mean = part > 0.0f ? part / static_cast<f32>(samples) : 0.0f;
        for (s32 j = 0; j < lineCount; ++j) {
            const GpuDebugLine& line = block.lines[j];
            GpuDebugEvent event;
            event.unk00[0] = request.unk00[0];
            event.unk00[1] = request.unk00[1];
            event.unk10 = request.unk10;
            event.line = request.lines[j < GpuDebugBlock::LineCount ? j : 0];
            SetPlace(event.begin, target, line.begin);
            SetPlace(event.end, target, line.end);
            event.nearestDepth = GetDepth(target, block.nearestDepth);
            event.farthestDepth = GetDepth(target, block.farthestDepth);
            event.value = samples >= 1 ? static_cast<f32>(line.value) / 255.0f * kPlaces / static_cast<f32>(samples) : 0.0f;
            event.meanDepth = -target.frustum.nearZ - range * mean;
            event.sampleCount = samples;
            event.pTarget = &target;
            for (s32 k = 0; k < 3; ++k) event.viewInfo[k] = target.viewInfo[k];
            lineCallback.invoke(event);
        }
    }
}

void ViewWorkEnd::ResetLines(GpuDebugTarget& target) {
    GpuDebugBlock block;
    for (s32 i = lineCount > 0 ? lineCount : 0; i < GpuDebugBlock::LineCount; ++i) block.lines[i].end = 0;
    for (s32 i = 0; i < target.blockCount; ++i) {
        nn::util::CopyMemory(GetElementData(target.blocks, i), &block, sizeof(block));
        target.blocks.FlushElement(static_cast<u32>(i));
    }
}

void ViewWorkEnd::BeginView(RmViewRecord& view) {
    SetBit(view.flags, RmViewRecord::Flag_Unk2, NN_UTIL_HAS_ANY(flags, ViewWorkEndFlag::Unk11));
    SetBit(view.viewFlags, RmViewRecord::ViewFlag_KeepTextures, NN_UTIL_HAS_ANY(flags, ViewWorkEndFlag::KeepTextures));
    SetBit(view.viewFlags, RmViewRecord::ViewFlag_Unk2, NN_UTIL_HAS_ANY(flags, ViewWorkEndFlag::Unk19));
    view.debugMode = debugMode == 3 ? 2 : debugMode == 2 ? 1 : 0;
    view.debugColor = {static_cast<f32>(colorBytes[3]) / 255.0f, static_cast<f32>(colorBytes[2]) / 255.0f,
                       static_cast<f32>(colorBytes[1]) / 255.0f, static_cast<f32>(colorBytes[0]) / 255.0f};
    constexpr ViewWorkEndFlag kPairFlags[3] = {ViewWorkEndFlag::NoOpaPolygonOffset, ViewWorkEndFlag::NoXluPolygonOffset,
                                               ViewWorkEndFlag::NoRevPolygonOffset};
    for (s32 i = 0; i < 3; ++i) {
        if (!NN_UTIL_HAS_ANY(flags, kPairFlags[i])) continue;
        view.splitDistances[2 * i] = 0.0f;
        view.splitDistances[2 * i + 1] = 0.0f;
    }

    GpuDebugView& debugView = pDebugViews[view.viewSlot < debugViewCount ? view.viewSlot : 0];
    const u8 next = static_cast<u8>(debugView.targetIndex + 1);
    debugView.targetIndex = next < debugView.targetCount ? next : 0;
    GpuDebugTarget& target = debugView.pTargets[debugView.targetIndex < debugView.targetCount ? debugView.targetIndex : 0];
    if (target.blockCount > 0) {
        if (target.requestCount != 0) ReadLines(target);
        ResetLines(target);
    }
    if (pUnkD8 != nullptr) pUnkD8->Update();

    debugView.block.SetCurrentCopy(debugView.targetIndex);
    const GpuDebugBlock empty;
    nn::util::CopyMemory(GetElementData(debugView.block, 0), &empty, sizeof(empty));
    debugView.block.FlushCurrentCopy();

    SetBit(view.setupFlags, kSetupBit1,
           NN_UTIL_HAS_ANY(flags, ViewWorkEndFlag::SetupBit1) || NN_UTIL_HAS_ANY(debugView.flags, GpuDebugViewFlag::Pick));
    SetBit(view.setupFlags, kSetupBit2, NN_UTIL_HAS_ANY(flags, ViewWorkEndFlag::SetupBit2));
    SetBit(view.setupFlags, kSetupBit3, NN_UTIL_HAS_ANY(flags, ViewWorkEndFlag::SetupBit3));
    view.pBlocks538[2] = NN_UTIL_HAS_ANY(flags, ViewWorkEndFlag::DefaultDebugBlock) ? GetDefaultBlock() : &debugView.block;
}

void ViewWorkEnd::WriteView(const RmViewRecord& view, const RenderPipelineDeferred& deferred) {
    GpuDebugView& debugView = pDebugViews[view.viewSlot < debugViewCount ? view.viewSlot : 0];
    GpuDebugTarget& target = debugView.pTargets[debugView.targetIndex < debugView.targetCount ? debugView.targetIndex : 0];
    // the camera's frustum, but for its engine word and its padding
    const sead::Frustum& source = view.pCameras->frustum;
    nn::util::CopyMemory(&target.frustum.sidePlanes, &source.sidePlanes,
                         NN_OFFSETOF(sead::Frustum, pad26a) - NN_OFFSETOF(sead::Frustum, sidePlanes));
    target.viewInfo[0] = view.viewSlot;
    const RenderPassConfig& config = *deferred.pPassConfig;
    const RenderPassConfigEntry& entry = config.pEntries[view.viewSlot < config.entryCount ? view.viewSlot : 0u];
    const f32(&area)[4] = entry.targetBuffer.GetPhysicalArea();
    target.viewInfo[1] = static_cast<u32>(static_cast<s32>(area[2] - area[0]));
    target.viewInfo[2] = static_cast<u32>(static_cast<s32>(area[3] - area[1]));
    target.blockCount = 0;
    if (static_cast<s32>(target.requestCount) > 0) {
        const sead::Frustum& frustum = target.frustum;
        const f32 distance = debugDistance;
        const bool isFlipped = NN_UTIL_HAS_ANY(frustum.flags, sead::FrustumFlag::ProjectionSign);
        f32 numerator = 0.0f;
        f32 denominator = 0.0f;
        if (!NN_UTIL_HAS_ANY(frustum.flags, sead::FrustumFlag::Perspective)) {
            const f32 from = isFlipped ? frustum.farZ : frustum.nearZ;
            const f32 to = isFlipped ? frustum.nearZ : frustum.farZ;
            numerator = from - distance;
            denominator = from - to;
        } else {
            const f32 ratio = frustum.nearZ / frustum.farZ;
            numerator = isFlipped ? -nn::util::math::fma(-distance, ratio, frustum.nearZ) : frustum.nearZ - distance;
            denominator = (1.0f - ratio) * -distance;
        }
        const f32 depth = numerator / denominator;
        nn::util::CopyMemory(target.depthBlock.GetMemberData(0), &depth, sizeof(depth));
        target.depthBlock.FlushElement(0);
    }
    // (the engine then calls an empty function of pUnkD8, when there is one)
}

}  // namespace gsys
