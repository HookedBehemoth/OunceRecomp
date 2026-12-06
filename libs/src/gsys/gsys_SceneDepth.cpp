#include "gsys/gsys_SceneDepth.h"

#include "agl/agl_ComputeList.h"
#include "agl/agl_DepthBufferDraw.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_SceneDispatch.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace gsys {

namespace {

using engine::TexturePlace;

template <typename T>
agl::TextureSamplerData& GetSampler(T& storage) { return reinterpret_cast<agl::TextureSamplerData&>(storage); }

agl::RenderTargetColor& GetTarget(u8 (&storage)[0x108]) { return reinterpret_cast<agl::RenderTargetColor&>(storage); }

u32 GetTargetFlags(const agl::DepthLevel& level) {
    return (level.flags & agl::DepthLevel::Flag_GridOption) != 0 ? agl::record::TargetFlag::ClearDepthToZero : 0u;
}

agl::DynamicTextureDesc MakeDesc(const RenderPassConfigEntry& entry, const char* pName, agl::TextureFormat format) {
    agl::DynamicTextureDesc desc;
    desc.pName = pName;
    desc.format = format;
    desc.width = static_cast<u32>(entry.scissor[2] - entry.scissor[0]);
    desc.height = static_cast<u32>(entry.scissor[3] - entry.scissor[1]);
    return desc;
}

/// The camera's values for the programs that make the linear depth
void WriteCamera(const RenderPassConfig& config, RenderPassConfigEntry& entry, const sead::Frustum& frustum) {
    const f32 width = entry.scissorB[2] - entry.scissorB[0];
    const f32 height = entry.scissorB[3] - entry.scissorB[1];
    entry.nearZ = frustum.nearZ;
    entry.farZ = frustum.farZ;
    const f32 range = frustum.farZ - frustum.nearZ;
    const f32 invTan = 1.0f / frustum.tanHalfFovy;
    const f32 depthScale = (entry.flags4 & RenderPassConfigEntry::Flag4_EdgeAdjust) != 0 ? range / frustum.nearZ : 1.0f;

    agl::UniformBlock& block = entry.halfColorBlock;
    block.SetCurrentCopy((1u - block.GetCurrentCopy()) & 0xf);
    block.WriteMember(0, nn::util::Float4{width, height, 1.0f / width, 1.0f / height});
    block.WriteMember(1, nn::util::Float4{frustum.nearZ / range, config.linearScales[0] * invTan * depthScale,
                                          invTan * config.linearScales[1] * depthScale, 0.0f});
    block.FlushCurrentCopy();
}

bool HaveSameSize(const agl::RenderTarget& a, const agl::RenderTarget& b) {
    const auto shownSize = [](const agl::RenderTarget& target) {
        constexpr u16 k2dArray = 3;
        const u32 height = target.GetHeight();
        return agl::record::Size{static_cast<f32>(std::max<u32>(target.GetWidth(), 1)),
                                 static_cast<f32>(target.GetImageDimension() == k2dArray ? height : std::max<u32>(height, 1))};
    };
    const agl::record::Size sizeA = shownSize(a);
    const agl::record::Size sizeB = shownSize(b);
    return sizeA.width == sizeB.width && sizeA.height == sizeB.height;
}

void AllocateColor(agl::DrawHolder& holder, RenderPassConfigEntry& entry) {
    agl::record::FreeTexture(entry.pColorTexture);
    agl::DynamicTexture& texture =
        agl::record::AllocateTexture(holder, MakeDesc(entry, "gsys::RenderBuffer::color", entry.colorFormat), TexturePlace::SceneColor);
    entry.pColorTexture = &texture;
    agl::record::SetTargetTexture(GetTarget(entry.colorTarget), agl::record::GetShown(texture));
}

void AllocateMotion(const RenderPassConfig& config, agl::DrawHolder& holder, RenderPassConfigEntry& entry) {
    constexpr u32 kTextureOption = 2;   // (meaning U)
    constexpr s32 kMotionChannel = 2;
    agl::DynamicTextureDesc desc = MakeDesc(
        entry, "gsys::RenderBuffer::motion_buffer",
        (config.flags & RenderPassConfig::Flag_MotionFormat) != 0 ? agl::TextureFormat::R16_G16_B16_A16_Float
                                                                  : agl::TextureFormat::R16_G16_Float);
    desc.unk30 = kTextureOption;
    agl::record::FreeTexture(entry.pMotionTexture);
    agl::DynamicTexture& texture = agl::record::AllocateTexture(holder, desc, TexturePlace::MotionBuffer);
    entry.pMotionTexture = &texture;
    agl::record::SetTargetTexture(GetTarget(entry.motionTarget), agl::record::GetShown(texture));
    entry.channels[kMotionChannel] = reinterpret_cast<const RenderChannelObject*>(entry.motionTarget);
    agl::record::Sampler sampler(false);
    sampler.Set(&texture);
    agl::record::CopySampler(GetSampler(entry.blurTextureB), reinterpret_cast<const agl::TextureSamplerData&>(sampler.Get()));
}

}  // namespace

void PrepareSceneDepth(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot, u32 options, const sead::Frustum& frustum) {
    using Entry = RenderPassConfigEntry;
    constexpr s32 kPreToneDepth = 8;
    constexpr s32 kMotionChannel = 2;
    Entry& entry = config.GetEntry(viewSlot);
    const bool isPerspective = (frustum.flags & sead::Frustum::Flag_Perspective) != 0;
    entry.flags = isPerspective ? entry.flags & ~Entry::Flag_Orthographic : entry.flags | Entry::Flag_Orthographic;
    WriteCamera(config, entry, frustum);

    auto& depth = agl::DepthBufferDraw::Get(entry.depthBuffer);
    depth.flags &= ~(agl::DepthBufferDraw::Flag_EdgeAdjust | agl::DepthBufferDraw::Flag_BlurAdjust);
    if ((entry.flags4 & Entry::Flag4_EdgeAdjust) != 0) depth.flags |= agl::DepthBufferDraw::Flag_EdgeAdjust;
    if ((entry.flags4 & Entry::Flag4_BlurAdjust) != 0) depth.flags |= agl::DepthBufferDraw::Flag_BlurAdjust;
    depth.AllocateRaw(holder, 0, (options & SceneDepthOption::GridOption) != 0);
    agl::RenderTargetDepth& depthTarget = depth.levels[0].GetDepthTarget();
    if (HaveSameSize(depthTarget, GetTarget(entry.preToneColorTarget))) {
        entry.preToneChannels[kPreToneDepth] = reinterpret_cast<const RenderChannelObject*>(&depthTarget);
    }

    if ((entry.flags & Entry::Flag_ToneMappedTarget) != 0) AllocateColor(holder, entry);
    agl::record::SetSamplerTexture(entry.blurTextureA, agl::record::GetShown(GetTarget(entry.colorTarget)));
    if ((config.flags & RenderPassConfig::Flag_MotionBuffer) != 0) {
        AllocateMotion(config, holder, entry);
    } else {
        entry.channels[kMotionChannel] = nullptr;
    }
    const bool hasLinear = (options & SceneDepthOption::LinearDepth) != 0;
    entry.flags = (hasLinear ? entry.flags | Entry::Flag_LinearDepth : entry.flags & ~Entry::Flag_LinearDepth) | Entry::Flag_HasSceneDepth;
}

namespace {

/// By a job beside the list. The copy is cleared in the list first
void CopyBesideList(const RenderPassConfig& config, agl::DrawHolder& holder, RenderPassConfigEntry& entry, agl::DynamicTexture& source,
                    agl::DynamicTexture& copy) {
    constexpr s32 kOwnNumber = -1;
    constexpr u32 kDepthCopyKind = 4;
    constexpr u32 kDrawnThenRead = 0x12;
    entry.depthEvent.Begin();
    agl::record::LocalDepthTarget target;
    target.SetTexture(&copy);
    agl::record::LocalBuffer buffer;
    buffer.SetSize(agl::record::GetSize(target.Get()));
    buffer.buffer.SetRenderTargetDepth(&target.Get());
    agl::record::BeginTargets(holder, buffer.buffer, GetTargetFlags(agl::DepthBufferDraw::Get(entry.depthBuffer).levels[0]));

    agl::DrawHolder job;
    agl::BeginComputeList(job, &holder, (config.flags & RenderPassConfig::Flag_DepthCopyList) != 0 ? kDepthCopyKind : 0u, 0, kOwnNumber);
    agl::GpuEventManager& manager = agl::GpuEventManager::Get();
    const u32 value = static_cast<u32>(agl::GpuEventManager::TakeValue());
    const u16 event = static_cast<u16>(manager.TakeEvent());
    manager.Signal(holder, event, value);
    manager.Wait(job, event, value);
    // The console copies in order after it draws. Vulkan needs both barriers (as games/oot/patches/depth_copy.c put them)
    nn::gfx::CommandBuffer(job.pCommands).Barrier(kDrawnThenRead);
    CopyTexture(job, source, copy, 0, 0);
    nn::gfx::CommandBuffer(job.pCommands).Barrier(kDrawnThenRead);
    entry.depthEvent.Signal(job);
    agl::EndComputeList(job);
    agl::record::PopTarget(holder);
}

/// In the list. The copy is the view's depth from here on, the depth drawn before is kept
void CopyInList(agl::DrawHolder& holder, RenderPassConfigEntry& entry, agl::DynamicTexture& source, agl::DynamicTexture& copy,
                bool movesFormat) {
    constexpr u32 kDepthThenTextures = 0x92;
    constexpr u32 kL2Cache = 0x100;
    auto& depth = agl::DepthBufferDraw::Get(entry.depthBuffer);
    agl::DepthLevel& level = depth.levels[0];
    level.kinds[agl::DepthLevel::Raw].pSavedTexture = level.kinds[agl::DepthLevel::Raw].pTexture;
    depth.SetTexture(0, agl::DepthLevel::Raw, copy);
    agl::record::BeginTargets(holder, reinterpret_cast<agl::RenderBuffer&>(entry.targetViewport), GetTargetFlags(level));
    CopyTexture(holder, source, copy, 0, 0);
    agl::record::PopTarget(holder);
    if (agl::record::GetShown(level.GetDepthTarget()).memory.pPool != nullptr) {
        const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
        nn::gfx::CommandBuffer(holder.pCommands).Barrier(takesL2 ? kDepthThenTextures | kL2Cache : kDepthThenTextures);
    }
    if (!movesFormat) return;
    entry.flags |= RenderPassConfigEntry::Flag_DepthTargetChanged;
    auto& target = reinterpret_cast<agl::RenderTarget&>(entry.pFormat->depthTarget);
    agl::record::SetTargetTexture(target, agl::record::GetShown(copy));
}

}  // namespace

void CopySoftEdgeDepth(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot, bool staysInList, bool movesFormat) {
    constexpr u32 kTextureOption = 4;   // (meaning U)
    RenderPassConfigEntry& entry = config.GetEntry(viewSlot);
    agl::DepthLevel::Kind& raw = agl::DepthBufferDraw::Get(entry.depthBuffer).levels[0].kinds[agl::DepthLevel::Raw];
    agl::DynamicTextureDesc desc = MakeDesc(entry, "gsys::RenderBuffer::SoftEdgeDepth", raw.format);
    desc.unk30 = kTextureOption;
    agl::DynamicTexture& copy = agl::record::AllocateTexture(holder, desc, TexturePlace::SoftEdgeDepth);
    entry.pDepthCopy = &copy;
    agl::record::CopySampler(GetSampler(entry.softEdgeDepth), raw.samplers[agl::DepthLevel::Sampler_A]);
    agl::record::SetSamplerTexture(entry.softEdgeDepth, agl::record::GetShown(copy));

    auto& source = *static_cast<agl::DynamicTexture*>(raw.pTexture);
    if (staysInList) {
        CopyInList(holder, entry, source, copy, movesFormat);
    } else {
        CopyBesideList(config, holder, entry, source, copy);
    }
}

}  // namespace gsys
