#include "agl/agl_DrawRecord.h"

#include <cmath>
#include <limits>

#include "agl/agl_DirtyWord.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "agl/agl_StageSlots.h"
#include "agl/agl_TextureSampling.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/gfx/gfx_Enum.h"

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

constexpr usize kVirtual_BlockBindStage = 0x50 / 8;

void BindBlockStage(const UniformBlock& block, void* pCmd, agl::ShaderStage stage, s32 slot, u64 address, u64 size) {
    void* pCode = engine::GetVirtual(&block, kVirtual_BlockBindStage);
    nn::gfx::CommandBuffer cmd(pCmd);
    const nn::gfx::ShaderStage gfxStage = ToGfxShaderStage(stage);
    if (pCode == engine::GetAddresses().pUniformBlockBindStage) {
        cmd.SetConstantBuffer(slot, gfxStage, nn::gfx::GpuAddress(address), size);
    } else if (pCode == engine::GetAddresses().pStorageBlockBindStage) {
        cmd.SetUnorderedAccessBuffer(slot, gfxStage, nn::gfx::GpuAddress(address), size);
    } else {
        engine::Fatal("a block of an unknown class");
    }
}

}  // namespace

void ApplyBlend(DrawHolder& holder, const DrawState& state) {
    nn::gfx::BlendDesc desc;
    desc.blendEnableMask = state.flags;
    desc.logicOp = static_cast<u32>(nn::gfx::LogicOp::Copy);
    for (s32 t = 0; t < DrawState::TargetCount; t++) {
        desc.targets[t] = {state.blend[t].srcColor, state.blend[t].dstColor, state.blend[t].srcAlpha,
                           state.blend[t].dstAlpha, state.blend[t].colorEquation, state.blend[t].alphaEquation};
    }
    nn::gfx::CommandBuffer(holder.pCommands).BindBlendDesc(desc);
}

void ApplyColorMask(DrawHolder& holder, const DrawState& state) {
    nn::gfx::CommandBuffer(holder.pCommands).BindChannelMasks(state.colorMask);
}

void ApplyDepth(DrawHolder& holder, const DrawState& state) {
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

void Apply(DrawHolder& holder, const DrawState& state) {
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    ApplyBlend(holder, state);
    cmd.GetBackend()->SetBlendColor(holder.pCommands, state.blendColor);
    ApplyColorMask(holder, state);
    ApplyDepth(holder, state);

    nn::gfx::PolygonDesc polygon;
    polygon.cullMode = state.cullMode;
    polygon.frontFace = static_cast<u32>(nn::gfx::FrontFace::Ccw);
    polygon.polygonMode = state.polygonMode;
    polygon.offsetEnables = (state.polygonOffset & 1u) != 0 ? 7u : 0u;   // points, lines and fills
    cmd.BindPolygonDesc(polygon);
    cmd.GetBackend()->SetPolygonOffsetClamp(holder.pCommands, state.polygonOffsetFactor, state.polygonOffsetUnits,
                                            state.polygonOffsetClamp);
    cmd.GetBackend()->SetDepthClamp(holder.pCommands, state.depthClamp != 0);
}

void BindProgram(DrawHolder& holder, const ShaderProgram& program) {
    ResolveWhenDirty(program.createState.lock, program);
    if ((program.flags & ShaderProgram::Flag_Ready) == 0) return;
    const u32 stages = holder.recordingMode == 1 ? static_cast<u32>(nn::gfx::ShaderStageBit_Compute) : kAllStages;
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    cmd.GetBackend()->BindProgram(holder.pCommands, program.nvnProgram, stages);
    if (program.usesConstants == 0) return;
    const SystemConstants& constants = **static_cast<SystemConstants**>(engine::GetAddresses().pSystemConstants);
    ForEachStage(program.constantsLocation, [&](agl::ShaderStage stage, s32 slot) {
        cmd.SetConstantBuffer(slot, ToGfxShaderStage(stage), nn::gfx::GpuAddress(constants.address), constants.size);
    });
}

bool ResolveProgram(u32& dirty, const ShaderProgram& program) {
    return UpdateDirty(dirty, [&](u32 bits) { const_cast<ShaderProgram&>(program).Resolve(bits); });
}

bool BindTexture(DrawHolder& holder, const ShaderProgram& program, u32 slot, TextureSampler& textureSampler) {
    ResolveWhenDirty(program.state.lock, program);
    return BindTextureAt(holder, static_cast<u32>(program.GetTextureLocation(slot)), textureSampler);
}

bool BindTextureAt(DrawHolder& holder, u32 location, TextureSampler& textureSampler) {
    if (location == LocationWord::kNone) return false;
    auto& sampler = reinterpret_cast<TextureSamplerData&>(textureSampler);   // (the same, typed)
    sampler.Refresh();
    if (!sampler.HasIds()) return false;
    const u64 handle = sampler.GetHandle();
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    ForEachStage(location, [&](agl::ShaderStage stage, s32 stageSlot) {
        cmd.GetBackend()->BindTexture(holder.pCommands, static_cast<u32>(stage), stageSlot, handle);
    });
    return true;
}

bool BindBlock(DrawHolder& holder, const UniformBlock& block, u32 location, s32 element) {
    if (location == LocationWord::kNone) return false;
    const s32 index = static_cast<s32>(block.GetElementCount() * block.GetCurrentCopy() + static_cast<u32>(element));
    const u64 address = block.GetBaseAddress() + static_cast<u64>(block.GetAlignedSize()) * static_cast<u64>(static_cast<s64>(index));
    ForEachStage(location, [&](agl::ShaderStage stage, s32 slot) {
        BindBlockStage(block, holder.pCommands, stage, slot, address, block.GetSize());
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
    case 1:
        left = bounds.y0;
        top = virtualHeight - bounds.x1;
        break;
    case 2:
        left = virtualWidth - bounds.y1;
        top = bounds.x0;
        break;
    case 3:
        left = virtualWidth - bounds.x1;
        top = virtualHeight - bounds.y1;
        break;
    case 4:
        left = virtualWidth - bounds.x1;
        break;
    case 5:
        top = virtualHeight - bounds.y1;
        break;
    }
    return {left, top};
}

bool IsTurned(const Viewport& viewport) { return viewport.bounds.mode == 1 || viewport.bounds.mode == 2; }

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
    const f32 bottom = std::fma(pArea[1], -2.0f, pArea[3]) - areaHeight * top / virtualHeight;
    const f32 y = bottom - height * areaHeight / virtualHeight;

    const s32 pixelX = static_cast<s32>(x);
    const s32 pixelY = static_cast<s32>(y);
    const u32 pixelWidth = ToUnsigned((x - std::trunc(x)) + width * areaWidth / virtualWidth);
    const u32 pixelHeight = ToUnsigned(bottom - std::trunc(y));
    return {pixelX, pixelY, pixelWidth, pixelHeight};
}

}  // namespace

void SetScissor(DrawHolder& holder, const Viewport& viewport, const RenderBuffer& buffer) {
    const PixelRectangle pixels = CalcPixelRectangle(viewport, buffer);
    nn::gfx::CommandBuffer(holder.pCommands).SetScissor(pixels.x, pixels.y, static_cast<s32>(pixels.width),
                                                           static_cast<s32>(pixels.height));
}

void DepthGridBlocks::Bind(DrawHolder& holder, const ShaderProgram& program, s32 view) const {
    constexpr u32 kUniform_Constants = 0;
    constexpr u32 kStorage_Grid = 0;
    constexpr u32 kStorage_View = 1;
    ResolveWhenDirty(program.state.lock, program);
    BindBlock(holder, constants, program.GetUniformBlockLocation(kUniform_Constants), 0);
    ResolveWhenDirty(program.state.lock, program);
    BindBlock(holder, grid, program.GetStorageBlockLocation(kStorage_Grid), 0);
    ResolveWhenDirty(program.state.lock, program);
    if (view == AllViews) return;
    BindBlock(holder, views[view].block, program.GetStorageBlockLocation(kStorage_View), 0);
}

void SetPlainViewport(DrawHolder& holder, const Viewport& viewport, const RenderBuffer& buffer) {
    const PixelRectangle pixels = CalcPixelRectangle(viewport, buffer);
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    cmd.SetScissor(pixels.x, pixels.y, static_cast<s32>(pixels.width), static_cast<s32>(pixels.height));
    cmd.SetViewport(pixels.x, pixels.y, static_cast<s32>(pixels.width), static_cast<s32>(pixels.height));
    cmd.SetDepthRange(viewport.bounds.depthNear, viewport.bounds.depthFar);
}

void SetViewport(DrawHolder& holder, const Viewport& viewport, const RenderBuffer& buffer) {
    auto [pixelX, pixelY, pixelWidth, pixelHeight] = CalcPixelRectangle(viewport, buffer);
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    cmd.SetScissor(pixelX, pixelY, static_cast<s32>(pixelWidth), static_cast<s32>(pixelHeight));
    // (the wide-screen save picture)
    engine::AdjustViewport(&pixelX, &pixelY, &pixelWidth, &pixelHeight);
    cmd.SetViewport(pixelX, pixelY, static_cast<s32>(pixelWidth), static_cast<s32>(pixelHeight));
    cmd.SetDepthRange(viewport.bounds.depthNear, viewport.bounds.depthFar);
}

void PopTarget(DrawHolder& holder) {
    nn::gfx::CommandBuffer(holder.pCommands).EndRendering();
    if (holder.targetDepth > 0) holder.targetDepth--;
    holder.boundState = 0;
    const u8 savedFlags = holder.savedFlags;
    holder.savedFlags = static_cast<u8>(savedFlags & ~DrawHolder::SavedFlag_Label);
    holder.stateFlags = static_cast<u8>((holder.stateFlags & ~DrawHolder::StateFlag_Saved) | (savedFlags & DrawHolder::SavedFlag_State));
    if (holder.targetDepth <= 0) return;
    // (the one under it is pushed again as it begins)
    holder.targetDepth--;
    void* pBelow = holder.ppTargets[holder.targetDepth];
    if (pBelow != nullptr) BeginBuffer(holder, pBelow);
}

u64 GetViewportVirtuals() { return reinterpret_cast<u64>(engine::GetAddresses().pViewportVtable) + kVirtualTableHeader; }

Viewport MakeViewport(f32 width, f32 height) {
    Viewport viewport;
    viewport.vtable = GetViewportVirtuals();
    viewport.bounds = CalcViewportBounds(width, height, *static_cast<const s32*>(engine::GetAddresses().pViewportMode));
    return viewport;
}

Viewport MakeViewport(const RenderBuffer& buffer) { return MakeViewport(buffer.GetVirtualWidth(), buffer.GetVirtualHeight()); }

void PushTarget(DrawHolder& holder, RenderBuffer& target, const char* pName) {
    const auto push = [&](void* pTarget) {
        if (holder.targetDepth < holder.targetCapacity) holder.ppTargets[holder.targetDepth++] = pTarget;
    };
    auto* pCurrent = reinterpret_cast<void*>(holder.boundState);
    if ((holder.savedFlags & (DrawHolder::SavedFlag_Label | DrawHolder::SavedFlag_State)) != 0 && pCurrent != nullptr) {
        PopTarget(holder);
        push(pCurrent);
    }
    if (holder.targetDepth < DrawHolder::MaxTargets) holder.labels[holder.targetDepth] = pName;
    holder.boundState = reinterpret_cast<u64>(&target);
    holder.savedFlags |= DrawHolder::SavedFlag_Label;
    holder.stateFlags |= DrawHolder::StateFlag_Saved;
    push(&target);
}

namespace {

constexpr usize kVirtual_UpdateView = 0x18 / 8;

/// The target's NVN view of its texture's level and layer, made again when it is out of date
void UpdateView(RenderTarget& target, void* pEngineUpdate, s32 levels) {
    UpdateDirty(target.GetViewUpdate(), [&](u32) {
        if (engine::GetVirtual(&target, kVirtual_UpdateView) != pEngineUpdate) engine::Fatal("a render target of an unknown class");
        void* pView = target.GetNvnTextureView();
        nn::gfx::TextureView::SetDefaults(pView);
        nn::gfx::TextureView::SetLevels(pView, target.GetMipLevel(), levels);
        nn::gfx::TextureView::SetLayers(pView, target.GetLayer(), 1);
    });
}

void ReportUse(void* pCmd, UseReport report, u64 address) {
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
        cmd.ReportCounter(0, address);
        break;
    case UseReport::Counter16:
        cmd.ReportCounter(0x10, address);
        break;
    }
}

u64 GetUseValue(const RenderManager& manager, u32 index) {
    const detail::MemoryPool& pool = *manager.pUsePool;
    u64 offset = index * sizeof(UseRecord);
    const detail::MemoryPoolHeap* pHeap = pool.GetHeap();
    if (pHeap != nullptr) offset += static_cast<u64>(manager.pUseMemory - static_cast<const u8*>(pHeap->GetStorage()));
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

    void* pCmd = holder.pCommands;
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

u64 ReadUseValue(const RenderTarget& target) {
    RenderManager& manager = GetRenderManager();
    const RegisteredTexture& texture = manager.GetTexture(target.GetTextureId());
    if ((texture.flags & RegisteredTexture::Flag_ClearAtUse) == 0 || texture.pHandle == nullptr) return 0;
    return GetUseValue(manager, texture.pHandle->pObject->useIndex);
}

void UpdateTargetView(RenderTargetColor& target) { UpdateView(target, engine::GetAddresses().pColorTargetUpdate, 1); }

void SetTargets(DrawHolder& holder, const RenderBuffer& buffer, u32 flags, u32 keep) {
    constexpr s32 ColorCount = RenderBuffer::ColorTargetCount;
    const engine::Addresses& addresses = engine::GetAddresses();
    RenderManager& manager = GetRenderManager();

    nn::gfx::RenderingInfo rendering;
    for (s32 i = 0; i < ColorCount; i++) {
        RenderTargetColor* pTarget = buffer.GetRenderTargetColor(i);
        if (pTarget == nullptr || !pTarget->HasTexture()) continue;
        rendering.colorAttachments[i].pTexture = manager.GetTexture(pTarget->GetTextureId()).pNvnTexture;
        UpdateView(*pTarget, addresses.pColorTargetUpdate, 1);
        rendering.colorAttachments[i].pView = pTarget->GetNvnTextureView();
        rendering.colorAttachments[i].format = pTarget->GetFormat();
        rendering.colorAttachmentCount = i + 1;
    }
    RenderTargetDepth* pDepth = buffer.GetRenderTargetDepth();
    if (pDepth != nullptr && pDepth->HasTexture()) {
        rendering.depthAttachment.pTexture = manager.GetTexture(pDepth->GetTextureId()).pNvnTexture;
        UpdateView(*pDepth, addresses.pDepthTargetUpdate, 0);
        rendering.depthAttachment.pView = pDepth->GetNvnTextureView();
        rendering.depthAttachment.format = pDepth->GetFormat();
    }
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    cmd.BeginRendering(rendering);

    bool isCleared = false;
    for (s32 i = 0; i < ColorCount; i++) {
        const RenderTargetColor* pTarget = buffer.GetRenderTargetColor(i);
        if (pTarget == nullptr) continue;
        isCleared |= ClearAtUse(holder, *pTarget, (keep >> i & 1u) != 0, [&](void* pCmd) {
            static constexpr f32 Black[4] = {};
            nn::gfx::CommandBuffer(pCmd).ClearColor(i, Black, nn::gfx::ClearColorMask_Rgba);
        });
    }
    if (pDepth != nullptr) {
        isCleared |= ClearAtUse(holder, *pDepth, (keep & KeepFlag::Depth) != 0, [&](void* pCmd) {
            constexpr u8 FirstStencilFormat = 0x5d;
            constexpr u8 StencilFormatCount = 2;
            const f32 depth = (flags & TargetFlag::ClearDepthToZero) != 0 ? 0.0f : 1.0f;
            const bool hasStencil = static_cast<u8>(pDepth->GetFormat() - FirstStencilFormat) < StencilFormatCount;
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
    return isEmpty ? "Empty" : static_cast<const char*>(engine::GetAddresses().pEmptyString);
}

}  // namespace

void BeginTargets(DrawHolder& holder, RenderBuffer& buffer, u32 flags) {
    PushTarget(holder, buffer, GetTargetsName(buffer));
    SetTargets(holder, buffer, flags, 0);
}

void BeginBuffer(DrawHolder& holder, void* pBuffer) {
    if (!engine::HasVirtuals(pBuffer, engine::GetAddresses().pWindowBufferVirtuals)) {
        BeginTargets(holder, *static_cast<RenderBuffer*>(pBuffer), 0);
        return;
    }
    struct WindowBuffer {
        u8 reserved00[0x20] = {};
        const void* pColorTexture = nullptr;   // +0x20: NVN's
        const void* pDepthTexture = nullptr;   // +0x28
    };
    const auto& window = *static_cast<const WindowBuffer*>(pBuffer);
    PushTarget(holder, *static_cast<RenderBuffer*>(pBuffer), "sead");
    nn::gfx::RenderingInfo rendering;
    rendering.colorAttachmentCount = 1;
    rendering.colorAttachments[0].pTexture = window.pColorTexture;
    rendering.depthAttachment.pTexture = window.pDepthTexture;
    nn::gfx::CommandBuffer(holder.pCommands).BeginRendering(rendering);
}

void ClearTarget(DrawHolder& holder, const RenderBuffer& buffer, s32 index, u32 flags, const ClearValue& value,
                 const Viewport& viewport) {
    if (buffer.GetRenderTargetColor(index) == nullptr) flags &= ~ClearFlag::Color;
    RenderTargetDepth* pDepth = buffer.GetRenderTargetDepth();
    if (pDepth == nullptr) flags &= ~(ClearFlag::Depth | ClearFlag::Stencil);
    if (flags == 0) return;

    const engine::Addresses& addresses = engine::GetAddresses();
    for (s32 i = 0; i < RenderBuffer::ColorTargetCount; i++) {
        RenderTargetColor* pColor = buffer.GetRenderTargetColor(i);
        if (pColor != nullptr) UpdateView(*pColor, addresses.pColorTargetUpdate, 1);
    }
    if (pDepth != nullptr) UpdateView(*pDepth, addresses.pDepthTargetUpdate, 0);

    const PixelRectangle pixels = CalcPixelRectangle(viewport, buffer);
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    cmd.SetScissor(pixels.x, pixels.y, static_cast<s32>(pixels.width), static_cast<s32>(pixels.height));
    cmd.SetViewport(pixels.x, pixels.y, static_cast<s32>(pixels.width), static_cast<s32>(pixels.height));
    cmd.SetDepthRange(viewport.bounds.depthNear, viewport.bounds.depthFar);
    if ((flags & ClearFlag::Color) != 0) cmd.ClearColor(index, value.pColor, nn::gfx::ClearColorMask_Rgba);
    if ((flags & (ClearFlag::Depth | ClearFlag::Stencil)) == 0) return;
    cmd.ClearDepthStencil(value.depth, (flags & ClearFlag::Depth) != 0 ? 1u : 0u, value.stencil,
                          (flags & ClearFlag::Stencil) != 0 ? 0xffu : 0u);
}

void SetUpTargets(DrawHolder& holder, RenderBuffer& buffer, const Viewport& viewport, u32 flags, u32 clearFlags,
                  const RenderBufferClearValues& values) {
    constexpr u32 kDepthShift = 7;   // (from the depth's and the stencil's bits to ClearFlag's)
    PushTarget(holder, buffer, GetTargetsName(buffer));
    SetTargets(holder, buffer, flags, clearFlags);
    for (s32 i = 0; i < RenderBuffer::ColorTargetCount; i++) {
        u32 clear = clearFlags >> i & ClearFlag::Color;
        if (i == 0) clear |= clearFlags >> kDepthShift & (ClearFlag::Depth | ClearFlag::Stencil);
        ClearTarget(holder, buffer, i, clear, {values.colors[i], values.depth, static_cast<s32>(values.stencil)}, viewport);
    }
}

void BeginView(DrawHolder& holder, const ViewTargets& view) {
    if (view.pBuffer == nullptr) return;
    const bool clearsToZero = (view.pOptions->flags & ViewTargets::Options::Flag_ClearDepthToZero) != 0;
    SetViewport(holder, *view.pViewport, *view.pBuffer);
    BeginTargets(holder, *view.pBuffer, clearsToZero ? TargetFlag::ClearDepthToZero : 0u);
}

void DrawIndices(DrawHolder& holder, const IndexStream& indices, u32 primitive, u32 instances) {
    if (indices.indexCount == 0) return;
    const u64 address = nn::gfx::Buffer::GetAddress(&indices.buffer);
    const s32 count = static_cast<s32>(indices.indexCount);
    nn::gfx::CommandBuffer(holder.pCommands).DrawElements(primitive, indices.indexType, address, count,
                                                             static_cast<s32>(std::max(instances, 1u)), 0, 0);
}

void BindVertexBuffers(DrawHolder& holder, const VertexArray& array) {
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    for (s32 i = 0; i < array.bufferCount; i++) {
        const VertexBuffer* pBuffer = array.ppBuffers[i];
        if (pBuffer == nullptr) continue;
        const u64 address = nn::gfx::Buffer::GetAddress(&pBuffer->buffer);
        cmd.SetVertexBuffer(i, nn::gfx::GpuAddress(address), 0, static_cast<u32>(pBuffer->size));
    }
}

void BindVertexStates(DrawHolder& holder, const VertexArray& array) {
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    cmd.GetBackend()->BindVertexAttribState(holder.pCommands, VertexArray::AttributeCount, array.attributeStates);
    cmd.GetBackend()->BindVertexStreamState(holder.pCommands, VertexArray::AttributeCount, array.streamStates);
}

namespace {

void RecordBarrier(DrawHolder& holder, const BarrierStages& stages) {
    u32 bits = stages.flags & BarrierStages::OrderMask;
    if (bits != 0) {
        if ((stages.flags & BarrierStages::ZCull) != 0) bits |= nn::gfx::BarrierBit_InvalidateZcull;
        bits |= nn::gfx::BarrierBit_InvalidateTexture;
        if ((GetRenderManager().barrierFlags & RenderManager::BarrierFlag_L2Cache) != 0) bits |= nn::gfx::BarrierBit_InvalidateL2Cache;
    }
    nn::gfx::CommandBuffer(holder.pCommands).Barrier(bits);
}

bool HasTarget(const RenderBuffer& buffer) {
    for (s32 i = 0; i < RenderBuffer::ColorTargetCount; i++) {
        if (buffer.GetRenderTargetColor(i) != nullptr) return true;
    }
    return buffer.GetRenderTargetDepth() != nullptr;
}

}  // namespace

void Barrier(DrawHolder& holder, const BarrierTarget& target, const BarrierStages& stages) {
    if (target.pPool != nullptr) RecordBarrier(holder, stages);
}

void Barrier(DrawHolder& holder, const BarrierStages& stages) { RecordBarrier(holder, stages); }

void Barrier(DrawHolder& holder, const RenderBuffer& buffer, const BarrierStages& stages) {
    if (HasTarget(buffer)) RecordBarrier(holder, stages);
}

const PrimitiveShapeMeshes& GetShapeMeshes() {
    return **static_cast<const PrimitiveShapeMeshes* const*>(engine::GetAddresses().pPrimitiveMeshes);
}

const PrimitiveShapeVertexArrays& GetShapeVertexArrays() {
    return **static_cast<const PrimitiveShapeVertexArrays* const*>(engine::GetAddresses().pPrimitiveVertexArrays);
}

const ShaderProgram& GetSystemProgram(s32 index) {
    struct Programs {
        u8 reserved00[0x10] = {};
        const ShaderProgram* const* ppPrograms = nullptr;   // +0x10
    };
    static_assert(NN_OFFSETOF(Programs, ppPrograms) == 0x10);
    return *(**static_cast<const Programs* const*>(engine::GetAddresses().pAglPrograms)).ppPrograms[index];
}

void Barrier(DrawHolder& holder, const ShaderStorageBlock& block, const ShaderStorageBlock::BarrierOption& option) {
    constexpr usize kVirtual_Barrier = 0x58 / 8;
    if (engine::GetVirtual(&block, kVirtual_Barrier) != engine::GetAddresses().pStorageBlockBarrier) {
        engine::Fatal("a storage block of an unknown class");
    }
    if (block.IsGpuWritten()) nn::gfx::CommandBuffer(holder.pCommands).Barrier(ShaderStorageBlock::GetBarrierBits(option));
}

void FlushForRead(DrawHolder& holder, const ShaderStorageBlock& block) {
    constexpr usize kVirtual_FlushForRead = 0x10 / 8;
    if (engine::GetVirtual(&block, kVirtual_FlushForRead) != engine::GetAddresses().pStorageBlockFlush) {
        engine::Fatal("a storage block of an unknown class");
    }
    Barrier(holder, block, {0, ShaderStorageBlock::BarrierFlag_Indirect});
}

}  // namespace agl::record
