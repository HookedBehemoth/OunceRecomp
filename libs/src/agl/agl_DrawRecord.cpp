#include "agl/agl_DrawRecord.h"

#include "agl/agl_OcclusionDepth.h"

#include <cstring>
#include <limits>

#include "agl/agl_DirtyWord.h"
#include "agl/agl_Layer.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "agl/agl_StageSlots.h"
#include "agl/agl_TextureSampling.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Matrix.h"
#include "sead/sead_Camera.h"
#include "sead/sead_Projection.h"
#include "nn/util/util_BitUtil.h"

namespace agl::record {

namespace {

constexpr u32 kAllStages = 0xff;

u32 ToUnsigned(f32 value) {
    if (!(value > 0.0f)) return 0;
    if (value >= 4294967296.0f) return std::numeric_limits<u32>::max();
    return static_cast<u32>(value);
}

void ResolveWhenDirty(u32& dirty, const ShaderProgram& program) {
    UpdateDirty(dirty, [&](u32 bits) { const_cast<ShaderProgram&>(program).Resolve(bits); });
}

void BindBlockStage(const UniformBlock& block, NvnCommandBufferObject* pCmd, agl::ShaderStage stage, s32 slot, u64 address, u64 size) {
    nn::gfx::CommandBuffer cmd(pCmd);
    const nn::gfx::ShaderStage gfxStage = ToGfxShaderStage(stage);
    if (block.HasUniformBind()) {
        // (uniform_block_bind marks the command buffer first, as UniformBlock::BindStageOfGame does)
        pCmd->reserved[0x10] = 1;
        cmd.SetConstantBuffer(slot, gfxStage, nn::gfx::GpuAddress(address), size);
    } else if (static_cast<const ShaderStorageBlock&>(block).HasStorageBind()) {
        cmd.SetUnorderedAccessBuffer(slot, gfxStage, nn::gfx::GpuAddress(address), size);
    } else {
        engine::Fatal("a block of an unknown class");   // DEVIATION(engine-classes-known-only)
    }
}

}  // namespace

void ApplyBlend(const DrawState& state, DrawHolder& holder) {
    nn::gfx::BlendDesc desc;
    desc.blendEnableMask = state.flags;
    desc.logicOp = static_cast<u32>(nn::gfx::LogicOp::Copy);
    for (s32 t = 0; t < DrawState::TargetCount; t++) {
        desc.targets[t] = {state.blend[t].srcColor, state.blend[t].dstColor, state.blend[t].srcAlpha,
                           state.blend[t].dstAlpha, state.blend[t].colorEquation, state.blend[t].alphaEquation};
    }
    nn::gfx::CommandBuffer(holder.pCommands).BindBlendDesc(desc);
}

void ApplyColorMask(const DrawState& state, DrawHolder& holder) {
    nn::gfx::CommandBuffer(holder.pCommands).BindChannelMasks(state.colorMask);
}

void ApplyDepth(const DrawState& state, DrawHolder& holder) {
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    nn::gfx::DepthStencilDesc desc;
    desc.depthTest = state.depthTest;
    desc.depthWrite = state.depthWrite;
    desc.depthFunc = state.depthFunc;
    desc.stencilTest = state.stencilTest;
    desc.stencilFunc = state.stencilFunc;
    desc.stencilFail = state.stencilFail;
    desc.stencilDepthFail = state.stencilDepthFail;
    desc.stencilDepthPass = state.stencilDepthPass;
    cmd.BindDepthStencilDesc(desc);
    if (state.stencilTest == 1) {
        constexpr u32 kBothFaces = static_cast<u32>(nn::gfx::Face::FrontAndBack);
        cmd.GetBackend()->SetStencilValueMask(holder.pCommands, kBothFaces, state.stencilValueMask);
        cmd.GetBackend()->SetStencilMask(holder.pCommands, kBothFaces, 0xff);
        cmd.GetBackend()->SetStencilRef(holder.pCommands, kBothFaces, static_cast<u32>(state.stencilRef));
    }
}

void Apply(const DrawState& state, DrawHolder& holder) {
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    ApplyBlend(state, holder);
    cmd.GetBackend()->SetBlendColor(holder.pCommands, state.blendColor);
    ApplyColorMask(state, holder);
    ApplyDepth(state, holder);

    nn::gfx::PolygonDesc polygon;
    polygon.cullMode = state.cullMode;
    polygon.frontFace = static_cast<u32>(nn::gfx::FrontFace::Cw);
    polygon.polygonMode = state.polygonMode;
    polygon.offsetEnables =
        (state.polygonOffset & DrawState::PolygonOffsetFlag_Enable) != 0 ? nn::gfx::PolygonOffsetEnable_All : 0u;
    cmd.BindPolygonDesc(polygon);
    cmd.GetBackend()->SetPolygonOffsetClamp(holder.pCommands, state.polygonOffsetFactor, state.polygonOffsetUnits,
                                            state.polygonOffsetClamp);
    cmd.GetBackend()->SetDepthClamp(holder.pCommands, state.depthClamp != 0);
}

void BindProgram(const ShaderProgram& program, DrawHolder& holder) {
    ResolveWhenDirty(program.createState.lock, program);
    if ((program.flags & ShaderProgram::Flag_Ready) == 0) return;
    const u32 stages = holder.recordingMode == 1 ? static_cast<u32>(nn::gfx::ShaderStageBit_Compute) : kAllStages;
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    cmd.GetBackend()->BindProgram(holder.pCommands, &program.nvnProgram, stages);
    if (program.usesConstants == 0) return;
    const SystemConstants& constants = *static_cast<SystemConstants*>(hr_pSystemConstants);
    ForEachStage(program.constantsLocation, [&](agl::ShaderStage stage, s32 slot) {
        cmd.SetConstantBuffer(slot, ToGfxShaderStage(stage), nn::gfx::GpuAddress(constants.address), constants.size);
    });
}

bool ResolveProgram(u32& dirty, const ShaderProgram& program) {
    return UpdateDirty(dirty, [&](u32 bits) { const_cast<ShaderProgram&>(program).Resolve(bits); });
}

bool BindTexture(const ShaderProgram& program, DrawHolder& holder, u32 slot, TextureSampler& textureSampler) {
    ResolveWhenDirty(program.state.lock, program);
    return BindTextureAt(holder, static_cast<u32>(program.GetTextureLocation(slot)), textureSampler);
}

bool BindTextureAt(DrawHolder& holder, u32 location, TextureSampler& sampler) {
    if (location == LocationWord::kNone) return false;
    sampler.Refresh();
    if (!sampler.HasIds()) return false;
    const u64 handle = sampler.GetHandle();
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    ForEachStage(location, [&](agl::ShaderStage stage, s32 stageSlot) {
        cmd.GetBackend()->BindTexture(holder.pCommands, static_cast<u32>(stage), stageSlot, handle);
    });
    return true;
}

bool BindBlock(const UniformBlock& block, DrawHolder& holder, u32 location, s32 element) {
    if (location == LocationWord::kNone) return false;
    const s32 index = static_cast<s32>(block.GetElementCount() * block.GetCurrentCopy() + static_cast<u32>(element));
    const u64 address = block.GetBaseAddress() + static_cast<u64>(block.GetAlignedSize()) * static_cast<u64>(static_cast<s64>(index));
    ForEachStage(location, [&](agl::ShaderStage stage, s32 slot) {
        BindBlockStage(block, holder.pCommands, stage, slot, address, block.GetSize());
    });
    return true;
}

bool BindBlockAt(const UniformBlock& block, DrawHolder& holder, const u32& location, s32 element) {
    return BindBlock(block, holder, location, element);
}

bool BindBlockRange(const UniformBlock& block, DrawHolder& holder, const u64& baseAddress, u32 location, u32 offset, u64 size) {
    if (location == LocationWord::kNone) return false;
    const u64 address = baseAddress + offset;
    ForEachStage(location, [&](agl::ShaderStage stage, s32 slot) {
        BindBlockStage(block, holder.pCommands, stage, slot, address, size);
    });
    return true;
}

ViewportCorner CalcTurnedCorner(const Viewport& viewport, const RenderBuffer& buffer) {
    const ViewportBounds& bounds = viewport.bounds;
    const f32 virtualWidth = buffer.GetVirtualWidth();
    const f32 virtualHeight = buffer.GetVirtualHeight();
    f32 left = bounds.x0;
    f32 top = bounds.y0;
    switch (bounds.mode) {
    case sead::DeviceRotation::kRot90:
        left = bounds.y0;
        top = virtualHeight - bounds.x1;
        break;
    case sead::DeviceRotation::kRot270:
        left = virtualWidth - bounds.y1;
        top = bounds.x0;
        break;
    case sead::DeviceRotation::kRot180:
        left = virtualWidth - bounds.x1;
        top = virtualHeight - bounds.y1;
        break;
    case sead::DeviceRotation::kFlipX:
        left = virtualWidth - bounds.x1;
        break;
    case sead::DeviceRotation::kFlipY:
        top = virtualHeight - bounds.y1;
        break;
    default:
        break;
    }
    return {left, top};
}

bool IsTurned(const Viewport& viewport) {
    return viewport.bounds.mode == sead::DeviceRotation::kRot90 ||
           viewport.bounds.mode == sead::DeviceRotation::kRot270;
}

namespace {

/// A viewport's rectangle in pixels
struct PixelRectangle {
    s32 x, y;
    u32 width, height;
};

PixelRectangle CalcPixelRectangle(const Viewport& viewport, const RenderBuffer& buffer) {
    const ViewportBounds& bounds = viewport.bounds;
    const f32* pArea = buffer.GetPhysicalArea();
    const f32 virtualWidth = buffer.GetVirtualWidth();
    const f32 virtualHeight = buffer.GetVirtualHeight();

    const auto [left, top] = CalcTurnedCorner(viewport, buffer);
    const f32 sizeX = bounds.x1 - bounds.x0;
    const f32 sizeY = bounds.y1 - bounds.y0;
    const bool isTurned = IsTurned(viewport);
    const f32 width = isTurned ? sizeY : sizeX;
    const f32 height = isTurned ? sizeX : sizeY;

    const f32 areaWidth = pArea[2] - pArea[0];
    const f32 areaHeight = pArea[3] - pArea[1];
    const f32 x = areaWidth * left / virtualWidth + pArea[0];
    const f32 bottom = nn::util::math::fma(pArea[1], -2.0f, pArea[3]) - areaHeight * top / virtualHeight;
    const f32 y = bottom - height * areaHeight / virtualHeight;

    const s32 pixelX = static_cast<s32>(x);
    const s32 pixelY = static_cast<s32>(y);
    const u32 pixelWidth = ToUnsigned((x - nn::util::math::trunc(x)) + width * areaWidth / virtualWidth);
    const u32 pixelHeight = ToUnsigned(bottom - nn::util::math::trunc(y));
    return {pixelX, pixelY, pixelWidth, pixelHeight};
}

}  // namespace

void SetScissor(const Viewport& viewport, DrawHolder& holder, const RenderBuffer& buffer) {
    const PixelRectangle pixels = CalcPixelRectangle(viewport, buffer);
    nn::gfx::CommandBuffer(holder.pCommands).SetScissor(pixels.x, pixels.y, static_cast<s32>(pixels.width),
                                                           static_cast<s32>(pixels.height));
}

void DepthGridBlocks::Bind(DrawHolder& holder, const ShaderProgram& program, s32 view) const {
    constexpr u32 kUniform_Constants = 0;
    constexpr u32 kStorage_Grid = 0;
    constexpr u32 kStorage_View = 1;
    ResolveWhenDirty(program.state.lock, program);
    BindBlock(constants, holder, program.GetUniformBlockLocation(kUniform_Constants), 0);
    ResolveWhenDirty(program.state.lock, program);
    BindBlock(grid, holder, program.GetStorageBlockLocation(kStorage_Grid), 0);
    ResolveWhenDirty(program.state.lock, program);
    if (view == AllViews) return;
    BindBlock(views[view].block, holder, program.GetStorageBlockLocation(kStorage_View), 0);
}

void SetViewportAlone(const Viewport& viewport, DrawHolder& holder, const RenderBuffer& buffer) {
    const PixelRectangle pixels = CalcPixelRectangle(viewport, buffer);
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    cmd.SetViewport(pixels.x, pixels.y, static_cast<s32>(pixels.width), static_cast<s32>(pixels.height));
    cmd.SetDepthRange(viewport.bounds.depthNear, viewport.bounds.depthFar);
}

void SetPlainViewport(const Viewport& viewport, DrawHolder& holder, const RenderBuffer& buffer) {
    const PixelRectangle pixels = CalcPixelRectangle(viewport, buffer);
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    cmd.SetScissor(pixels.x, pixels.y, static_cast<s32>(pixels.width), static_cast<s32>(pixels.height));
    cmd.SetViewport(pixels.x, pixels.y, static_cast<s32>(pixels.width), static_cast<s32>(pixels.height));
    cmd.SetDepthRange(viewport.bounds.depthNear, viewport.bounds.depthFar);
}

void SetViewport(const Viewport& viewport, DrawHolder& holder, const RenderBuffer& buffer) {
    auto [pixelX, pixelY, pixelWidth, pixelHeight] = CalcPixelRectangle(viewport, buffer);
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    cmd.SetScissor(pixelX, pixelY, static_cast<s32>(pixelWidth), static_cast<s32>(pixelHeight));
    // (the wide-screen save picture)
    engine::AdjustViewport(&pixelX, &pixelY, &pixelWidth, &pixelHeight);
    cmd.SetViewport(pixelX, pixelY, static_cast<s32>(pixelWidth), static_cast<s32>(pixelHeight));
    cmd.SetDepthRange(viewport.bounds.depthNear, viewport.bounds.depthFar);
}

void PopTarget(const RenderBuffer&, DrawHolder& holder) { PopTarget(holder); }

void PopTarget(DrawHolder& holder) {
    nn::gfx::CommandBuffer(holder.pCommands).EndRendering();
    if (holder.targetDepth > 0) holder.targetDepth--;
    holder.boundState = nullptr;
    const u8 savedFlags = holder.savedFlags;
    holder.savedFlags = static_cast<u8>(savedFlags & ~DrawHolder::SavedFlag_Label);
    holder.stateFlags = static_cast<u8>((holder.stateFlags & ~DrawHolder::StateFlag_Saved) | (savedFlags & DrawHolder::SavedFlag_State));
    if (holder.targetDepth <= 0) return;
    // (the one under it is pushed again as it begins)
    holder.targetDepth--;
    void* pBelow = holder.ppTargets[holder.targetDepth];
    if (pBelow != nullptr) BeginBuffer(holder, pBelow);
}

u64 GetViewportVirtuals() { return reinterpret_cast<u64>(engine::pViewportVtable) + kVirtualTableHeader; }

Viewport MakeViewport(f32 width, f32 height) {
    Viewport viewport;
    viewport.vtable = GetViewportVirtuals();
    viewport.bounds = CalcViewportBounds(width, height, agl::s_ViewportMode);
    return viewport;
}

Viewport MakeViewport(const RenderBuffer& buffer) { return MakeViewport(buffer.GetVirtualWidth(), buffer.GetVirtualHeight()); }

void PushTarget(DrawHolder& holder, RenderBuffer& target, const char* pName) {
    const auto push = [&](void* pTarget) {
        if (holder.targetDepth < holder.targetCapacity) holder.ppTargets[holder.targetDepth++] = pTarget;
    };
    void* pCurrent = holder.boundState;
    if ((holder.savedFlags & (DrawHolder::SavedFlag_Label | DrawHolder::SavedFlag_State)) != 0 && pCurrent != nullptr) {
        PopTarget(holder);
        push(pCurrent);
    }
    if (holder.targetDepth < DrawHolder::MaxTargets) holder.labels[holder.targetDepth] = pName;
    holder.boundState = &target;
    holder.savedFlags |= DrawHolder::SavedFlag_Label;
    holder.stateFlags |= DrawHolder::StateFlag_Saved;
    push(&target);
}

namespace {

/// The target's NVN view of its texture's level and layer, made again when it is out of date (the class's update, its
/// slot +0x18, is the one ported: RenderTargetColor::UpdateView, RenderTargetDepth::UpdateView)
template <class Target>
void UpdateView(Target& target) {
    UpdateDirty(target.GetViewUpdate(), [&](u32) {
        if (!target.HasOwnViewUpdate()) engine::Fatal("a render target of an unknown class");   // DEVIATION(engine-classes-known-only)
        target.UpdateView();
    });
}
void UpdateView(RenderTargetColor& target) { UpdateView<RenderTargetColor>(target); }
void UpdateView(RenderTargetDepth& target) { UpdateView<RenderTargetDepth>(target); }

void ReportUse(NvnCommandBufferObject* pCmd, UseReport report, u64 address) {
    nn::gfx::CommandBuffer cmd(pCmd);
    switch (report) {
    case UseReport::None:
        break;
    case UseReport::ClearBuffer:
        cmd.ClearBuffer(address, sizeof(u32), 0);
        break;
    case UseReport::Value:
        cmd.ReportValue(0, address);
        break;
    case UseReport::Counter0:
        cmd.ReportCounter(nn::gfx::CounterType::Timestamp, address);
        break;
    case UseReport::Counter16:
        cmd.ReportCounter(nn::gfx::CounterType::TimestampTop, address);
        break;
    }
}

u64 GetUseValue(const RenderManager& manager, u32 index) {
    const detail::MemoryPool& pool = *manager.useMemory.GetMemoryPool();
    u64 offset = index * sizeof(UseRecord);
    const detail::MemoryPoolHeap* pHeap = pool.GetHeap();
    if (pHeap != nullptr) {
        offset += static_cast<u64>(static_cast<const u8*>(manager.useMemory.GetMemory()) -
                                   static_cast<const u8*>(pHeap->GetStorage()));
    }
    return reinterpret_cast<const UseRecord*>(static_cast<const u8*>(pool.GetCpuAddress()) + offset)->value;
}

/// clear(), when the texture is cleared at its first use as a target and this is it. True when it was
template <typename F>
bool ClearAtUse(DrawHolder& holder, const RenderTarget& target, bool keep, F&& clear) {
    RenderManager& manager = GetRenderManager();
    RegisteredTexture& texture = manager.GetTexture(target.GetTextureId());
    if (keep) {
        if ((texture.flags & RegisteredTexture::Flag_ClearAtUse) != 0) texture.flags |= RegisteredTexture::Flag_Used;
        return false;
    }
    if ((manager.clearFlags & RenderManager::ClearFlag_AtUse) == 0) return false;
    if ((texture.flags & RegisteredTexture::Flag_ClearAtUse) == 0) return false;
    if ((texture.flags & RegisteredTexture::Flag_Used) != 0) return false;

    const u32 useIndex = texture.pHandle->pObject->useIndex;
    const bool isConditional = (manager.useFlags & RenderManager::UseFlag_Conditional) != 0;
    if (!isConditional) {
        texture.flags |= RegisteredTexture::Flag_Used;
    } else if (GetUseValue(manager, useIndex) == 0) {
        texture.flags |= RegisteredTexture::Flag_Used;
        return false;
    }

    NvnCommandBufferObject* pCmd = holder.pCommands;
    const u64 address = manager.useAddress + useIndex * sizeof(UseRecord);
    const bool reportsFirst = (manager.useFlags & RenderManager::UseFlag_ReportFirst) != 0;
    nn::gfx::CommandBuffer cmd(pCmd);
    if (isConditional) {
        cmd.SetRenderEnableConditional(1, address);
        if (reportsFirst) ReportUse(pCmd, manager.useReport, address);
    }
    clear(pCmd);
    if (isConditional) {
        if (!reportsFirst) ReportUse(pCmd, manager.useReport, address);
        if ((manager.useFlags & RenderManager::UseFlag_EnableEach) != 0) cmd.SetRenderEnable(true);
    }
    return true;
}

}  // namespace

void UpdateTargetView(RenderTargetColor& target) { UpdateView(target); }

void SetTargets(const RenderBuffer& buffer, DrawHolder& holder, u32 flags, u32 keep) {
    constexpr s32 ColorCount = RenderBuffer::ColorTargetCount;
    RenderManager& manager = GetRenderManager();

    nn::gfx::RenderingInfo rendering;
    for (s32 i = 0; i < ColorCount; i++) {
        RenderTargetColor* pTarget = buffer.GetRenderTargetColor(i);
        if (pTarget == nullptr || !pTarget->HasTexture()) continue;
        rendering.colorAttachments[i].pTexture = manager.GetTexture(pTarget->GetTextureId()).pNvnTexture;
        UpdateView(*pTarget);
        rendering.colorAttachments[i].pView = pTarget->GetNvnTextureView();
        rendering.colorAttachments[i].format = static_cast<u32>(pTarget->GetFormat());
        rendering.colorAttachmentCount = i + 1;
    }
    RenderTargetDepth* pDepth = buffer.GetRenderTargetDepth();
    if (pDepth != nullptr && pDepth->HasTexture()) {
        rendering.depthAttachment.pTexture = manager.GetTexture(pDepth->GetTextureId()).pNvnTexture;
        UpdateView(*pDepth);
        rendering.depthAttachment.pView = pDepth->GetNvnTextureView();
        rendering.depthAttachment.format = static_cast<u32>(pDepth->GetFormat());
    }
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    cmd.BeginRendering(rendering);

    bool isCleared = false;
    for (s32 i = 0; i < ColorCount; i++) {
        const RenderTargetColor* pTarget = buffer.GetRenderTargetColor(i);
        if (pTarget == nullptr) continue;
        isCleared |= ClearAtUse(holder, *pTarget, (keep >> i & 1u) != 0, [&](NvnCommandBufferObject* pCmd) {
            static constexpr f32 Black[4] = {};
            nn::gfx::CommandBuffer(pCmd).ClearColor(i, Black, nn::gfx::ClearColorMask_Rgba);
        });
    }
    if (pDepth != nullptr) {
        isCleared |= ClearAtUse(holder, *pDepth, (keep & KeepFlag::Depth) != 0, [&](NvnCommandBufferObject* pCmd) {
            const f32 depth = (flags & TargetFlag::ClearDepthToZero) != 0 ? 0.0f : 1.0f;
            const TextureFormat format = pDepth->GetFormat();
            const bool hasStencil = IsStencil(format);
            nn::gfx::CommandBuffer(pCmd).ClearDepthStencil(depth, 1, 0, hasStencil ? 0xffu : 0u);
        });
    }
    if (!isCleared) return;
    if ((manager.useFlags & RenderManager::UseFlag_Conditional) == 0) return;
    if ((manager.useFlags & RenderManager::UseFlag_EnableEach) != 0) return;
    cmd.SetRenderEnable(true);
}

namespace {

const char* GetTargetsName(const RenderBuffer& buffer) {
    bool isEmpty = buffer.GetRenderTargetDepth() == nullptr;
    for (s32 i = 0; i < RenderBuffer::ColorTargetCount; i++) isEmpty &= buffer.GetRenderTargetColor(i) == nullptr;
    return isEmpty ? "Empty" : engine::pEmptyString;
}

}  // namespace

void BeginTargets(RenderBuffer& buffer, DrawHolder& holder, u32 flags) {
    PushTarget(holder, buffer, GetTargetsName(buffer));
    SetTargets(buffer, holder, flags, 0);
}

void BeginTargets(RenderBuffer& buffer, DrawHolder& holder) { BeginTargets(buffer, holder, 0); }

void BeginTargets(RenderBuffer& buffer, DrawHolder& holder, const void*, u32 flags) { BeginTargets(buffer, holder, flags); }

void BeginBuffer(DrawHolder& holder, void* pBuffer) {
    if (!engine::HasVirtuals(pBuffer, engine::pWindowBufferVirtuals)) {
        BeginTargets(*static_cast<RenderBuffer*>(pBuffer), holder, 0);
        return;
    }
    struct WindowBuffer {
        u8 reserved00[0x20] = {};
        const NvnTextureObject* pColorTexture = nullptr;   // +0x20
        const NvnTextureObject* pDepthTexture = nullptr;   // +0x28
    };
    const auto& window = *static_cast<const WindowBuffer*>(pBuffer);
    PushTarget(holder, *static_cast<RenderBuffer*>(pBuffer), "sead");
    nn::gfx::RenderingInfo rendering;
    rendering.colorAttachmentCount = 1;
    rendering.colorAttachments[0].pTexture = window.pColorTexture;
    rendering.depthAttachment.pTexture = window.pDepthTexture;
    nn::gfx::CommandBuffer(holder.pCommands).BeginRendering(rendering);
}

void ClearTarget(const RenderBuffer& buffer, DrawHolder& holder, s32 index, u32 flags, const f32* pClearColor, s32 stencil,
                 const Viewport& viewport, f32 depth) {
    if (buffer.GetRenderTargetColor(index) == nullptr) flags &= ~ClearFlag::Color;
    RenderTargetDepth* pDepth = buffer.GetRenderTargetDepth();
    if (pDepth == nullptr) flags &= ~(ClearFlag::Depth | ClearFlag::Stencil);
    if (flags == 0) return;

    for (s32 i = 0; i < RenderBuffer::ColorTargetCount; i++) {
        RenderTargetColor* pColor = buffer.GetRenderTargetColor(i);
        if (pColor != nullptr) UpdateView(*pColor);
    }
    if (pDepth != nullptr) UpdateView(*pDepth);

    const PixelRectangle pixels = CalcPixelRectangle(viewport, buffer);
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    cmd.SetScissor(pixels.x, pixels.y, static_cast<s32>(pixels.width), static_cast<s32>(pixels.height));
    cmd.SetViewport(pixels.x, pixels.y, static_cast<s32>(pixels.width), static_cast<s32>(pixels.height));
    cmd.SetDepthRange(viewport.bounds.depthNear, viewport.bounds.depthFar);
    if ((flags & ClearFlag::Color) != 0) cmd.ClearColor(index, pClearColor, nn::gfx::ClearColorMask_Rgba);
    if ((flags & (ClearFlag::Depth | ClearFlag::Stencil)) == 0) return;
    cmd.ClearDepthStencil(depth, (flags & ClearFlag::Depth) != 0 ? 1u : 0u, stencil,
                          (flags & ClearFlag::Stencil) != 0 ? 0xffu : 0u);
}

void ClearBoundTarget(f32 depth, const RenderBuffer& buffer, DrawHolder& holder, s32 index, u32 flags, const f32* pColor, s32 stencil) {
    if (flags == 0) return;
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    if ((flags & ClearFlag::Color) != 0 && buffer.GetRenderTargetColor(index) != nullptr) {
        cmd.ClearColor(index, pColor, nn::gfx::ClearColorMask_Rgba);
    }
    if ((flags & (ClearFlag::Depth | ClearFlag::Stencil)) == 0 || buffer.GetRenderTargetDepth() == nullptr) return;
    cmd.ClearDepthStencil(depth, (flags & ClearFlag::Depth) != 0 ? 1u : 0u, stencil, (flags & ClearFlag::Stencil) != 0 ? 0xffu : 0u);
}

void SetUpTargets(RenderBuffer& buffer, DrawHolder& holder, const Viewport& viewport, u32 flags, u32 clearFlags,
                  const RenderBufferClearValues& values) {
    constexpr u32 kDepthShift = 7;   // (from the depth's and the stencil's bits to ClearFlag's)
    PushTarget(holder, buffer, GetTargetsName(buffer));
    SetTargets(buffer, holder, flags, clearFlags);
    for (s32 i = 0; i < RenderBuffer::ColorTargetCount; i++) {
        u32 clear = clearFlags >> i & ClearFlag::Color;
        if (i == 0) clear |= clearFlags >> kDepthShift & (ClearFlag::Depth | ClearFlag::Stencil);
        ClearTarget(buffer, holder, i, clear, values.colors[i], static_cast<s32>(values.stencil), viewport, values.depth);
    }
}

void BeginView(RenderBuffer* pBuffer, DrawHolder& holder, const Viewport* pViewport, bool clearsToZero) {
    if (pBuffer == nullptr) return;
    SetViewport(*pViewport, holder, *pBuffer);
    BeginTargets(*pBuffer, holder, clearsToZero ? TargetFlag::ClearDepthToZero : 0u);
}

void BeginView(const ViewTargets& view, DrawHolder& holder) {
    if (view.pBuffer == nullptr) return;
    const bool clearsToZero = (view.pOptions->flags & ViewTargets::Options::Flag_ClearDepthToZero) != 0;
    BeginView(view.pBuffer, holder, view.pViewport, clearsToZero);
}

void DrawIndices(const IndexStream& indices, DrawHolder& holder, u32 primitive, u32 instances) {
    if (indices.indexCount == 0) return;
    const u64 address = nn::gfx::Buffer::GetAddress(&indices.buffer);
    const s32 count = static_cast<s32>(indices.indexCount);
    // (the game's: instanced for more than one, else the plain call)
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    if (instances > 1) cmd.DrawElements(primitive, indices.indexType, address, count, static_cast<s32>(instances), 0, 0);
    else cmd.DrawElements(primitive, indices.indexType, address, count);
}

void BindVertexBuffers(const VertexArray& array, DrawHolder& holder) {
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    for (s32 i = 0; i < array.bufferCount; i++) {
        const VertexBuffer* pBuffer = array.ppBuffers[i];
        if (pBuffer == nullptr) continue;
        const u64 address = nn::gfx::Buffer::GetAddress(&pBuffer->buffer);
        cmd.SetVertexBuffer(i, nn::gfx::GpuAddress(address), 0, static_cast<u32>(pBuffer->size));
    }
}

void BindVertexStates(const VertexArray& array, DrawHolder& holder) {
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    cmd.GetBackend()->BindVertexAttribState(holder.pCommands, VertexArray::AttributeCount, array.attributeStates);
    cmd.GetBackend()->BindVertexStreamState(holder.pCommands, VertexArray::AttributeCount, array.streamStates);
}

namespace {

u32 GetOrderBits(const BarrierStages& stages) {
    u32 bits = stages.flags & BarrierStages::OrderMask;
    if (bits != 0) {
        if ((stages.flags & BarrierStages::ZCull) != 0) bits |= nn::gfx::BarrierBit_InvalidateZcull;
        bits |= nn::gfx::BarrierBit_InvalidateTexture;
        if ((GetRenderManager().barrierFlags & RenderManager::BarrierFlag_L2Cache) != 0) bits |= nn::gfx::BarrierBit_InvalidateL2Cache;
    }
    return bits;
}

static_assert(BarrierStages::Shader_Primitives == nn::gfx::BarrierBit_OrderPrimitives);

u32 GetShaderBits(const BarrierStages& stages) {
    constexpr u32 kShader = nn::gfx::BarrierBit_InvalidateShader;
    const u32 primitives = stages.shaderFlags & BarrierStages::Shader_Primitives;
    if ((stages.shaderFlags & BarrierStages::Shader_Indirect) == 0) {
        return primitives != 0 ? nn::gfx::BarrierBit_OrderPrimitives | kShader : 0u;
    }
    return nn::gfx::BarrierBit_OrderIndirectData | kShader | primitives;   // (Shader_Primitives is OrderPrimitives' bit)
}

void RecordBarrier(DrawHolder& holder, const BarrierStages& stages) {
    nn::gfx::CommandBuffer(holder.pCommands).Barrier(GetOrderBits(stages));
}

bool HasTarget(const RenderBuffer& buffer) {
    for (s32 i = 0; i < RenderBuffer::ColorTargetCount; i++) {
        if (buffer.GetRenderTargetColor(i) != nullptr) return true;
    }
    return buffer.GetRenderTargetDepth() != nullptr;
}

}  // namespace

void Barrier(const GPUMemAddress& address, DrawHolder& holder, const BarrierStages& stages) {
    if (address.pPool != nullptr) RecordBarrier(holder, stages);
}

void Barrier(DrawHolder& holder, u32 stages) {
    if (stages == 0) return;
    static_assert(BarrierStages::Primitives == nn::gfx::BarrierBit_OrderPrimitives);
    static_assert(BarrierStages::Fragments == nn::gfx::BarrierBit_OrderFragments);
    u32 bits = stages & (BarrierStages::Primitives | BarrierStages::Fragments);
    if ((stages & BarrierStages::IndirectData) != 0) bits |= nn::gfx::BarrierBit_OrderIndirectData;
    if ((stages & BarrierStages::ZCull) != 0) bits |= nn::gfx::BarrierBit_InvalidateZcull;
    bits |= nn::gfx::BarrierBit_InvalidateTexture;
    if ((GetRenderManager().barrierFlags & RenderManager::BarrierFlag_L2Cache) != 0) bits |= nn::gfx::BarrierBit_InvalidateL2Cache;
    nn::gfx::CommandBuffer(holder.pCommands).Barrier(bits);
}

void BarrierWithShaders(DrawHolder& holder, const BarrierStages& stages) {
    nn::gfx::CommandBuffer(holder.pCommands).Barrier(GetOrderBits(stages) | GetShaderBits(stages));
}

void Dispatch(DrawHolder& holder, u32 groupsX, u32 groupsY, u32 groupsZ) {
    nn::gfx::CommandBuffer(holder.pCommands).Dispatch(static_cast<s32>(groupsX), static_cast<s32>(groupsY), static_cast<s32>(groupsZ));
}

void DispatchIndirect(DrawHolder& holder, const UniformBlock& block, s32 element, u64 offset) {
    nn::gfx::CommandBuffer(holder.pCommands).DispatchIndirect(block.GetElementGpuAddress(static_cast<u32>(element)) + offset);
}

void SetPointSize(const void*, DrawHolder& holder, f32 size) { nn::gfx::CommandBuffer(holder.pCommands).SetPointSize(size); }

void SetLineWidth(const void*, DrawHolder& holder, f32 width) { nn::gfx::CommandBuffer(holder.pCommands).SetLineWidth(width); }

void EnablePrimitiveRestart(const void*, DrawHolder& holder) {
    constexpr u32 kRestartIndex = 0xffff;
    nn::gfx::CommandBuffer(holder.pCommands).SetPrimitiveRestart(true, kRestartIndex);
}

void DisablePrimitiveRestart(const void*, DrawHolder& holder) {
    nn::gfx::CommandBuffer(holder.pCommands).SetPrimitiveRestart(false, 0);
}

void DebugFont::BeginOwn(DrawHolder& holder) const {
    constexpr u32 kGraphicsStages = nn::gfx::ToNvnShaderStageBits(nn::gfx::ShaderStageBit_AllGraphics | nn::gfx::ShaderStageBit_Task |
                                                                 nn::gfx::ShaderStageBit_Mesh);
    static_assert(kGraphicsStages == 0xdf);
    if (Has(DebugFontFlag::BufferFull)) return;
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    cmd.GetBackend()->BindProgram(holder.pCommands, &nvnProgram, kGraphicsStages);
}

namespace {

/// A character's glyph: printable ASCII from glyph 0, the others by a search of the font's codes, '?' when it has none
u32 FindGlyph(const char16_t* pCodes, char16_t code) {
    constexpr u32 kFirstWide = 0x5e;
    constexpr u32 kEnd = 0xe88;
    constexpr u32 kNoGlyph = '?' - ' ';
    u32 low = kFirstWide, high = kEnd, middle = (kFirstWide + kEnd) / 2;
    for (;;) {
        const char16_t found = pCodes[middle];
        if (code == found) return middle;
        if (code > found) {
            if (low == middle) return kNoGlyph;
            low = middle;
        } else {
            if (high == middle) return kNoGlyph;
            high = middle;
        }
        middle = (low + high) / 2;
    }
}

}  // namespace

void DebugFont::Print(DrawHolder& holder, sead::ProjectionRoot& projection, const sead::CameraRoot& camera,
                      const nn::util::MatrixRowMajor4x3f& model, const nn::util::Float4& color, const char16_t* pText, s32 length) {
    constexpr s32 kMaxCharacters = 0x80;
    constexpr u32 kBlockAlignment = 0x100;
    constexpr u32 kMatrixSize = sizeof(nn::util::MatrixRowMajor4x4f);
    constexpr char16_t kFirstPrintable = ' ';
    constexpr char16_t kAsciiEnd = 0x7f;
    struct FragmentBlock {
        nn::util::Float4 color;
        u64 textureHandle;
    };
    static_assert(sizeof(FragmentBlock) == 0x18);

    if (Has(DebugFontFlag::BufferFull)) return;
    const s32 count = length < kMaxCharacters ? length : kMaxCharacters;
    const u32 vertexSize = static_cast<u32>(count) * 4 + kMatrixSize;
    const u32 blockSize = nn::util::AlignUp(vertexSize, kBlockAlignment);
    const u32 takenSize = blockSize + kBlockAlignment;   // (the fragment block after it)
    u32 written = __atomic_fetch_add(&writtenSize, takenSize, __ATOMIC_RELAXED);
    const u32 size = bufferSize;
    u32 offset = written % size;
    if (offset + takenSize > size) {   // (not across the ring's end: taken again from its start)
        written = __atomic_fetch_add(&writtenSize, takenSize, __ATOMIC_RELAXED);
        offset = written % size;
    }
    if (written + takenSize - inUseFrom > size) {
        flags = DebugFontFlag::BufferFull;
        return;
    }
    if (length < 1) return;

    u8* pBlock = pBufferMemory + offset;
    u32* pGlyphs = reinterpret_cast<u32*>(pBlock + kMatrixSize);   // glyph | pen x << 16, a quad each
    s32 glyphCount = 0;
    u32 x = 0;
    for (s32 i = 0; i < count; i++) {
        const char16_t code = pText[i];
        u32 glyph;
        if (code >= kAsciiEnd) {
            glyph = FindGlyph(pGlyphCodes, code);
        } else {
            if (code < kFirstPrintable) continue;
            glyph = code - kFirstPrintable;
        }
        pGlyphs[glyphCount++] = glyph | x << 16;
        x += code < kAsciiEnd ? 8 : 16;
    }
    if (glyphCount == 0) return;

    const nn::util::MatrixRowMajor4x4f& device = projection.GetDeviceProjectionMatrix(GetGraphicsDepthMode());
    const nn::util::MatrixRowMajor4x4f matrix = nn::util::MatrixMultiply(nn::util::MatrixMultiply(device, camera.viewMatrix), model);
    std::memcpy(pBlock, &matrix, sizeof matrix);
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    cmd.GetBackend()->BindUniformBuffer(holder.pCommands, nn::gfx::ToNvnShaderStage(nn::gfx::ShaderStage_Vertex), 0,
                                        nn::gfx::Buffer::GetAddress(&nvnBuffer) + offset, blockSize);
    const s32 fragmentOffset = static_cast<s32>(offset + blockSize);
    const FragmentBlock fragment = {color, textureHandle};
    std::memcpy(pBufferMemory + fragmentOffset, &fragment, sizeof fragment);
    cmd.GetBackend()->BindUniformBuffer(holder.pCommands, nn::gfx::ToNvnShaderStage(nn::gfx::ShaderStage_Pixel), 0,
                                        nn::gfx::Buffer::GetAddress(&nvnBuffer) + fragmentOffset, sizeof fragment);
    cmd.DrawArrays(nn::gfx::DrawPrimitive::Quads, 0, glyphCount * 4);
}

void DebugTextDrawer::DrawStep(const lyr::LayerStep* const& pStep) const {
    SetViewport(*pStep->pViewport, *pStep->pHolder, *pStep->GetTarget());
    const DebugFontBase& font = GetDebugFont();
    font.Begin(*pStep->pHolder);
    font.End(*pStep->pHolder);
}

void BeginDraw(TextWriter& writer) {
    writer.pFont->Begin(*writer.pHolder);
    writer.beginsEachPrint = false;
}

void Barrier(const RenderBuffer& buffer, DrawHolder& holder, const BarrierStages& stages) {
    if (!HasTarget(buffer)) return;
    nn::gfx::CommandBuffer(holder.pCommands).Barrier(GetOrderBits(stages) | GetShaderBits(stages));
}

const PrimitiveShapeMeshes& GetShapeMeshes() {
    return *static_cast<const PrimitiveShapeMeshes*>(hr_pPrimitiveMeshes);
}

const PrimitiveShapeVertexArrays& GetShapeVertexArrays() {
    return *static_cast<const PrimitiveShapeVertexArrays*>(hr_pPrimitiveVertexArrays);
}

void Barrier(const ShaderStorageBlock& block, DrawHolder& holder, const ShaderStorageBlock::BarrierOption& option) {
    block.CallBarrier(holder, option);
}

void FlushForRead(DrawHolder& holder, const ShaderStorageBlock& block) { block.CallFlushForRead(holder); }

}  // namespace agl::record
