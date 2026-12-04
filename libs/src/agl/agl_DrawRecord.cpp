#include "agl/agl_DrawRecord.h"

#include <cmath>
#include <limits>

#include "agl/agl_DirtyWord.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "agl/agl_StageSlots.h"
#include "agl/agl_TextureSampling.h"
#include "nvn/nvn_Enum.h"
#include "nvn/nvn_Procs.h"

namespace agl::record {

namespace {

constexpr u32 kBothFaces = static_cast<u32>(nvn::Face::FrontAndBack);
constexpr u32 kAllStages = 0xff;

const nvn::Procs& Nvn() { return nvn::GetProcs(); }

u32 ToUnsigned(f32 value) {
    if (!(value > 0.0f)) return 0;
    if (value >= 4294967296.0f) return std::numeric_limits<u32>::max();
    return static_cast<u32>(value);
}

void ResolveWhenDirty(u32& dirty, const ShaderProgram& program) {
    UpdateDirty(dirty, [&](u32 bits) { const_cast<ShaderProgram&>(program).Resolve(bits); });
}

constexpr usize kVirtual_BlockBindStage = 0x50 / 8;

void BindBlockStage(const UniformBlock& block, void* pCmd, nvn::ShaderStage stage, s32 slot, u64 address, u64 size) {
    void* pCode = engine::GetVirtual(&block, kVirtual_BlockBindStage);
    const u32 nvnStage = static_cast<u32>(stage);
    if (pCode == engine::GetAddresses().pUniformBlockBindStage) {
        Nvn().CommandBufferBindUniformBuffer(pCmd, nvnStage, slot, address, size);
    } else if (pCode == engine::GetAddresses().pStorageBlockBindStage) {
        Nvn().CommandBufferBindStorageBuffer(pCmd, nvnStage, slot, address, size);
    } else {
        engine::GetCalls().block_bind_stage(pCode, &block, pCmd, nvnStage, slot, address, size);
    }
}

}  // namespace

void ApplyBlend(DrawHolder& holder, const DrawState& state) {
    const nvn::Procs& nvn = Nvn();
    void* pCmd = holder.pCommands;

    u64 blend = 0;
    u32 color = 0;
    nvn.BlendStateSetDefaults(&blend);
    nvn.ColorStateSetDefaults(&color);
    for (s32 t = 0; t < DrawState::TargetCount; t++) {
        if ((state.flags >> t & 1u) == 0) continue;
        const DrawStateBlend& target = state.blend[t];
        nvn.ColorStateSetBlendEnable(&color, t, 1);
        nvn.BlendStateSetBlendTarget(&blend, t);
        nvn.BlendStateSetBlendFunc(&blend, target.srcColor, target.dstColor, target.srcAlpha, target.dstAlpha);
        nvn.BlendStateSetBlendEquation(&blend, target.colorEquation, target.alphaEquation);
        nvn.CommandBufferBindBlendState(pCmd, &blend);
    }
    nvn.ColorStateSetLogicOp(&color, static_cast<u32>(nvn::LogicOp::Copy));
    nvn.CommandBufferBindColorState(pCmd, &color);
}

void ApplyColorMask(DrawHolder& holder, const DrawState& state) {
    const nvn::Procs& nvn = Nvn();
    u32 channels = 0;
    for (s32 t = 0; t < DrawState::TargetCount; t++) {
        const u32 mask = state.colorMask >> (4 * t);
        nvn.ChannelMaskStateSetChannelMask(&channels, t, mask & 1u, mask >> 1 & 1u, mask >> 2 & 1u, mask >> 3 & 1u);
    }
    nvn.CommandBufferBindChannelMaskState(holder.pCommands, &channels);
}

void ApplyDepth(DrawHolder& holder, const DrawState& state) {
    const nvn::Procs& nvn = Nvn();
    void* pCmd = holder.pCommands;
    u64 depthStencil = 0;
    nvn.DepthStencilStateSetDepthTestEnable(&depthStencil, state.depthTest);
    nvn.DepthStencilStateSetDepthWriteEnable(&depthStencil, state.depthWrite);
    nvn.DepthStencilStateSetDepthFunc(&depthStencil, state.depthFunc);
    nvn.DepthStencilStateSetStencilTestEnable(&depthStencil, state.stencilTest);
    nvn.DepthStencilStateSetStencilFunc(&depthStencil, kBothFaces, state.stencilFunc);
    nvn.DepthStencilStateSetStencilOp(&depthStencil, kBothFaces, state.stencilFail, state.stencilDepthFail, state.stencilDepthPass);
    nvn.CommandBufferBindDepthStencilState(pCmd, &depthStencil);
    if (state.stencilTest == 1) {
        nvn.CommandBufferSetStencilValueMask(pCmd, kBothFaces, state.stencilValueMask);
        nvn.CommandBufferSetStencilMask(pCmd, kBothFaces, 0xff);
        nvn.CommandBufferSetStencilRef(pCmd, kBothFaces, state.stencilRef);
    }
}

void Apply(DrawHolder& holder, const DrawState& state) {
    const nvn::Procs& nvn = Nvn();
    void* pCmd = holder.pCommands;
    ApplyBlend(holder, state);
    nvn.CommandBufferSetBlendColor(pCmd, state.blendColor);
    ApplyColorMask(holder, state);
    ApplyDepth(holder, state);

    u32 polygon = 0;
    nvn.PolygonStateSetCullFace(&polygon, state.cullMode);
    nvn.PolygonStateSetFrontFace(&polygon, static_cast<u32>(nvn::FrontFace::Ccw));
    nvn.PolygonStateSetPolygonMode(&polygon, state.polygonMode);
    nvn.PolygonStateSetPolygonOffsetEnables(&polygon, (state.polygonOffset & 1u) != 0 ? 7u : 0u);   // points, lines and fills
    nvn.CommandBufferBindPolygonState(pCmd, &polygon);
    nvn.CommandBufferSetPolygonOffsetClamp(pCmd, state.polygonOffsetFactor, state.polygonOffsetUnits, state.polygonOffsetClamp);
    nvn.CommandBufferSetDepthClamp(pCmd, state.depthClamp);
}

void BindProgram(DrawHolder& holder, const ShaderProgram& program) {
    ResolveWhenDirty(program.createState.lock, program);
    if ((program.flags & ShaderProgram::Flag_Ready) == 0) return;
    const u32 stages = holder.recordingMode == 1 ? static_cast<u32>(nvn::ShaderStageBits_Compute) : kAllStages;
    Nvn().CommandBufferBindProgram(holder.pCommands, program.nvnProgram, stages);
    if (program.usesConstants == 0) return;
    const SystemConstants& constants = **static_cast<SystemConstants**>(engine::GetAddresses().pSystemConstants);
    ForEachStage(program.constantsLocation, [&](nvn::ShaderStage stage, s32 slot) {
        Nvn().CommandBufferBindUniformBuffer(holder.pCommands, static_cast<u32>(stage), slot, constants.address, constants.size);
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
    ForEachStage(location, [&](nvn::ShaderStage stage, s32 stageSlot) {
        Nvn().CommandBufferBindTexture(holder.pCommands, static_cast<u32>(stage), stageSlot, handle);
    });
    return true;
}

bool BindBlock(DrawHolder& holder, const UniformBlock& block, u32 location, s32 element) {
    if (location == LocationWord::kNone) return false;
    const s32 index = static_cast<s32>(block.GetElementCount() * block.GetCurrentCopy() + static_cast<u32>(element));
    const u64 address = block.GetBaseAddress() + static_cast<u64>(block.GetAlignedSize()) * static_cast<u64>(static_cast<s64>(index));
    ForEachStage(location, [&](nvn::ShaderStage stage, s32 slot) {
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
    Nvn().CommandBufferSetScissor(holder.pCommands, pixels.x, pixels.y, pixels.width, pixels.height);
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
    Nvn().CommandBufferSetScissor(holder.pCommands, pixels.x, pixels.y, pixels.width, pixels.height);
    Nvn().CommandBufferSetViewport(holder.pCommands, pixels.x, pixels.y, pixels.width, pixels.height);
    Nvn().CommandBufferSetDepthRange(holder.pCommands, viewport.bounds.depthNear, viewport.bounds.depthFar);
}

void SetViewport(DrawHolder& holder, const Viewport& viewport, const RenderBuffer& buffer) {
    auto [pixelX, pixelY, pixelWidth, pixelHeight] = CalcPixelRectangle(viewport, buffer);
    Nvn().CommandBufferSetScissor(holder.pCommands, pixelX, pixelY, pixelWidth, pixelHeight);
    // (the wide-screen save picture)
    engine::AdjustViewport(&pixelX, &pixelY, &pixelWidth, &pixelHeight);
    Nvn().CommandBufferSetViewport(holder.pCommands, pixelX, pixelY, pixelWidth, pixelHeight);
    Nvn().CommandBufferSetDepthRange(holder.pCommands, viewport.bounds.depthNear, viewport.bounds.depthFar);
}

void PopTarget(DrawHolder& holder) {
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
        void* pCode = engine::GetVirtual(&target, kVirtual_UpdateView);
        if (pCode != pEngineUpdate) {
            engine::GetCalls().render_target_update(pCode, &target);
            return;
        }
        void* pView = target.GetNvnTextureView();
        Nvn().TextureViewSetDefaults(pView);
        Nvn().TextureViewSetLevels(pView, target.GetMipLevel(), levels);
        Nvn().TextureViewSetLayers(pView, target.GetLayer(), 1);
    });
}

void ReportUse(void* pCmd, UseReport report, u64 address) {
    switch (report) {
    case UseReport::None:
        break;
    case UseReport::ClearBuffer:
        Nvn().CommandBufferClearBuffer(pCmd, address, sizeof(u32), 0);
        break;
    case UseReport::Value:
        Nvn().CommandBufferReportValue(pCmd, 0, address);
        break;
    case UseReport::Counter0:
        Nvn().CommandBufferReportCounter(pCmd, 0, address);
        break;
    case UseReport::Counter16:
        Nvn().CommandBufferReportCounter(pCmd, 0x10, address);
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
    if (isConditional) {
        Nvn().CommandBufferSetRenderEnableConditional(pCmd, 1, address);
        if (reportsFirst) ReportUse(pCmd, manager.useReport, address);
    }
    clear(pCmd);
    if (isConditional) {
        if (!reportsFirst) ReportUse(pCmd, manager.useReport, address);
        if ((manager.useFlags & RenderManager::UseFlag_EnableEach) != 0) Nvn().CommandBufferSetRenderEnable(pCmd, 1);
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

    const void* colorTextures[ColorCount] = {};
    const void* colorViews[ColorCount] = {};
    s32 count = 0;
    for (s32 i = 0; i < ColorCount; i++) {
        RenderTargetColor* pTarget = buffer.GetRenderTargetColor(i);
        if (pTarget == nullptr || !pTarget->HasTexture()) continue;
        colorTextures[i] = manager.GetTexture(pTarget->GetTextureId()).pNvnTexture;
        UpdateView(*pTarget, addresses.pColorTargetUpdate, 1);
        colorViews[i] = pTarget->GetNvnTextureView();
        count = i + 1;
    }
    const void* pDepthTexture = nullptr;
    const void* pDepthView = nullptr;
    RenderTargetDepth* pDepth = buffer.GetRenderTargetDepth();
    if (pDepth != nullptr && pDepth->HasTexture()) {
        pDepthTexture = manager.GetTexture(pDepth->GetTextureId()).pNvnTexture;
        UpdateView(*pDepth, addresses.pDepthTargetUpdate, 0);
        pDepthView = pDepth->GetNvnTextureView();
    }
    Nvn().CommandBufferSetRenderTargets(holder.pCommands, count, colorTextures, colorViews, pDepthTexture, pDepthView);

    bool isCleared = false;
    for (s32 i = 0; i < ColorCount; i++) {
        const RenderTargetColor* pTarget = buffer.GetRenderTargetColor(i);
        if (pTarget == nullptr) continue;
        isCleared |= ClearAtUse(holder, *pTarget, (keep >> i & 1u) != 0, [&](void* pCmd) {
            static constexpr f32 Black[4] = {};
            Nvn().CommandBufferClearColor(pCmd, i, Black, nvn::ClearColorMask_Rgba);
        });
    }
    if (pDepth != nullptr) {
        isCleared |= ClearAtUse(holder, *pDepth, (keep & KeepFlag::Depth) != 0, [&](void* pCmd) {
            constexpr u8 FirstStencilFormat = 0x5d;
            constexpr u8 StencilFormatCount = 2;
            const f32 depth = (flags & TargetFlag::ClearDepthToZero) != 0 ? 0.0f : 1.0f;
            const bool hasStencil = static_cast<u8>(pDepth->GetFormat() - FirstStencilFormat) < StencilFormatCount;
            Nvn().CommandBufferClearDepthStencil(pCmd, depth, 1, 0, hasStencil ? 0xff : 0);
        });
    }
    if (!isCleared) return;
    if ((manager.useFlags & RenderManager::UseFlag_Conditional) == 0) return;
    if ((manager.useFlags & RenderManager::UseFlag_EnableEach) != 0) return;
    Nvn().CommandBufferSetRenderEnable(holder.pCommands, 1);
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
    Nvn().CommandBufferSetRenderTargets(holder.pCommands, 1, &window.pColorTexture, nullptr, window.pDepthTexture, nullptr);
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
    void* pCmd = holder.pCommands;
    Nvn().CommandBufferSetScissor(pCmd, pixels.x, pixels.y, pixels.width, pixels.height);
    Nvn().CommandBufferSetViewport(pCmd, pixels.x, pixels.y, pixels.width, pixels.height);
    Nvn().CommandBufferSetDepthRange(pCmd, viewport.bounds.depthNear, viewport.bounds.depthFar);
    if ((flags & ClearFlag::Color) != 0) Nvn().CommandBufferClearColor(pCmd, index, value.pColor, nvn::ClearColorMask_Rgba);
    if ((flags & (ClearFlag::Depth | ClearFlag::Stencil)) == 0) return;
    Nvn().CommandBufferClearDepthStencil(pCmd, value.depth, (flags & ClearFlag::Depth) != 0 ? 1u : 0u, value.stencil,
                                         (flags & ClearFlag::Stencil) != 0 ? 0xff : 0);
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
    const u64 address = Nvn().BufferGetAddress(&indices.buffer);
    const s32 count = static_cast<s32>(indices.indexCount);
    if (instances >= 2) {
        Nvn().CommandBufferDrawElementsInstanced(holder.pCommands, primitive, indices.indexType, count, address, 0, 0,
                                                 static_cast<s32>(instances));
    } else {
        Nvn().CommandBufferDrawElements(holder.pCommands, primitive, indices.indexType, count, address);
    }
}

void BindVertexBuffers(DrawHolder& holder, const VertexArray& array) {
    for (s32 i = 0; i < array.bufferCount; i++) {
        const VertexBuffer* pBuffer = array.ppBuffers[i];
        if (pBuffer == nullptr) continue;
        const u64 address = Nvn().BufferGetAddress(&pBuffer->buffer);
        Nvn().CommandBufferBindVertexBuffer(holder.pCommands, i, address, static_cast<u32>(pBuffer->size));
    }
}

void BindVertexStates(DrawHolder& holder, const VertexArray& array) {
    Nvn().CommandBufferBindVertexAttribState(holder.pCommands, VertexArray::AttributeCount, array.attributeStates);
    Nvn().CommandBufferBindVertexStreamState(holder.pCommands, VertexArray::AttributeCount, array.streamStates);
}

namespace {

void RecordBarrier(DrawHolder& holder, const BarrierStages& stages) {
    u32 bits = stages.flags & BarrierStages::OrderMask;
    if (bits != 0) {
        if ((stages.flags & BarrierStages::ZCull) != 0) bits |= nvn::BarrierBits_InvalidateZcull;
        bits |= nvn::BarrierBits_InvalidateTexture;
        if ((GetRenderManager().barrierFlags & RenderManager::BarrierFlag_L2Cache) != 0) bits |= nvn::BarrierBits_InvalidateL2Cache;
    }
    Nvn().CommandBufferBarrier(holder.pCommands, bits);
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
    void* pCode = engine::GetVirtual(&block, kVirtual_Barrier);
    if (pCode != engine::GetAddresses().pStorageBlockBarrier) {
        engine::GetCalls().storage_block_barrier(pCode, const_cast<ShaderStorageBlock*>(&block), &holder, &option);
        return;
    }
    if (block.IsGpuWritten()) Nvn().CommandBufferBarrier(holder.pCommands, ShaderStorageBlock::GetBarrierBits(option));
}

void FlushForRead(DrawHolder& holder, const ShaderStorageBlock& block) {
    constexpr usize kVirtual_FlushForRead = 0x10 / 8;
    void* pCode = engine::GetVirtual(&block, kVirtual_FlushForRead);
    if (pCode != engine::GetAddresses().pStorageBlockFlush) {
        engine::GetCalls().storage_block_flush(pCode, &block, &holder, 0);
        return;
    }
    Barrier(holder, block, {0, ShaderStorageBlock::BarrierFlag_Indirect});
}

}  // namespace agl::record
