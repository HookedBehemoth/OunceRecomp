#include "agl/agl_WindowBlit.h"

#include "agl/agl_GameLayer.h"
#include <algorithm>

#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureDraw.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/os/os_Mutex.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Queue.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/gfx/gfx_Texture.h"

namespace agl {

namespace {

constexpr u32 kFormatRgba8Srgb = 0x38;   // NVN's
constexpr u16 kTextureArray = 3;

/// agl's own programs, and the list of the scaled draws' ones
struct Programs {
    u8 reserved00[0x10] = {};
    const ShaderProgram* const* ppPrograms = nullptr;   // +0x10
};

/// Rows of a color matrix
struct ColorRows {
    f32 rows[3][4];
};

constexpr s32 kProgramDebug = 8;
constexpr s32 kProgramScrgb = 62;
constexpr s32 kProgramConvert = 64;
constexpr s32 kProgramHdr10 = 65;
constexpr u32 kConstant_Matrix = 0x19;
constexpr f32 kScrgbWhite = 80.0f;   // the brightness of 1

// Rec. 709 to Rec. 2020 (Plain), and what WindowBlit::Mode_Wide takes
constexpr ColorRows kHdr10 = {{{0.627404f, 0.329282f, 0.0433136f, 0.0f}, {0.069097f, 0.91954f, 0.0113612f, 0.0f}, {0.0163916f, 0.0880132f, 0.895595f, 0.0f}}};
constexpr ColorRows kHdr10Wide = {{{0.753833f, 0.1985977f, 0.0475692f, 0.0f}, {0.0457448f, 0.941778f, 0.0124788f, 0.0f}, {-0.0012104f, 0.0176011f, 0.9836083f, 0.0f}}};
constexpr ColorRows kScrgb = {{{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}}};
constexpr ColorRows kScrgbWide = {{{1.2249389f, -0.2249377f, -2.4e-06f, 0.0f}, {-0.0420559f, 1.0420564f, 1.3e-06f, 0.0f}, {-0.0196379f, -0.0786366f, 1.0982733f, 0.0f}}};

const Programs& GetPrograms(const void* pSlot) { return **static_cast<const Programs* const*>(pSlot); }

ColorRows Scale(const ColorRows& matrix, f32 scale) {
    ColorRows scaled = matrix;
    for (auto& row : scaled.rows) {
        for (s32 i = 0; i < 3; ++i) row[i] *= scale;
    }
    return scaled;
}

/// The texture through one of the programs that change its colors
void DrawConverted(DrawHolder& holder, const record::TextureDraw& draw, s32 index, const ColorRows* pMatrix) {
    const ShaderProgramVariations& variations = *GetPrograms(engine::GetAddresses().pAglPrograms).ppPrograms[index]->pVariations;
    const ShaderProgram& program = *variations.GetVariation(draw.isOtherVariation == 1 ? variations.pOptions[0].stride : 0u);
    record::BindProgram(holder, program);
    if (pMatrix != nullptr) record::SetConstant(holder, program, kConstant_Matrix, pMatrix, sizeof *pMatrix);
    record::DrawTexture(holder, program, draw);
}

struct DebugArguments {
    s32 isHdr = 0;
    s32 isPlain = 0;
};

void DrawDebug(DrawHolder& holder, const DebugArguments& arguments) {
    constexpr f32 kLines = 80.0f;
    constexpr u32 kTriangles = 4;
    const ShaderProgram& program = *GetPrograms(engine::GetAddresses().pScaledDrawPrograms).ppPrograms[kProgramDebug];
    const f32 step = 1.0f / kLines;
    record::BindProgram(holder, program);
    record::SetConstant(holder, program, 0, &arguments.isHdr, sizeof arguments.isHdr);
    record::SetConstant(holder, program, 1, &arguments.isPlain, sizeof arguments.isPlain);
    record::SetConstant(holder, program, 2, &step, sizeof step);
    nn::gfx::CommandBuffer(holder.pCommands).DrawArrays(kTriangles, 0, 3);
}

/// An NVNtextureView
struct TextureView {
    u8 storage[0x80] = {};
};

constexpr usize kTextureData = 0x8;   // (a target's texture data is behind its functions)

void* GetTextureData(RenderTargetColor& source) { return reinterpret_cast<u8*>(&source) + kTextureData; }

bool HasMemory(RenderTargetColor& source) {
    return static_cast<const record::BarrierTarget*>(GetTextureData(source))->pPool != nullptr;
}

void WaitForSource(void* pCmd) {
    constexpr u32 kTargetBarrier = 0x12;
    constexpr u32 kL2Cache = 0x100;
    const bool takesL2 = (GetRenderManager().barrierFlags & RenderManager::BarrierFlag_L2Cache) != 0;
    nn::gfx::CommandBuffer(pCmd).Barrier(takesL2 ? kTargetBarrier | kL2Cache : kTargetBarrier);
}

void SetState(DrawHolder& holder) {
    DrawState state;
    record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    record::Apply(holder, state);
}

/// The whole source, on the window's rectangle
Viewport MakeViewport(f32 width, f32 height) {
    const engine::Addresses& addresses = engine::GetAddresses();
    Viewport viewport;
    viewport.vtable = record::GetViewportVirtuals();
    viewport.bounds.mode = *static_cast<const u32*>(addresses.pViewportMode);
    const bool isTurned = viewport.bounds.mode == 1 || viewport.bounds.mode == 2;
    if (isTurned) std::swap(width, height);
    viewport.bounds.x0 = 0.0f;
    viewport.bounds.y0 = 0.0f;
    viewport.bounds.x1 = width;
    viewport.bounds.y1 = height;
    viewport.bounds.depthNear = 0.0f;
    viewport.bounds.depthFar = 1.0f;
    return viewport;
}

void SetTarget(void* pCmd, const BlitWindow& window, bool isSrgb) {
    nn::gfx::RenderingInfo rendering;
    rendering.colorAttachmentCount = 1;
    rendering.colorAttachments[0].pTexture = *window.GetTexture();
    TextureView view;
    if (isSrgb) {
        nn::gfx::TextureView::SetDefaults(&view);
        nn::gfx::TextureView::SetFormat(&view, kFormatRgba8Srgb);
        rendering.colorAttachments[0].pView = &view;
        rendering.colorAttachments[0].format = kFormatRgba8Srgb;
    }
    nn::gfx::CommandBuffer(pCmd).BeginRendering(rendering);
}

}  // namespace

void WindowBlit::Draw(DrawHolder& target, BlitWindow& window) const {
    const engine::Addresses& addresses = engine::GetAddresses();
    window.isDrawn = 1;
    DrawHolder holder;
    holder.pCommands = target.pCommands;
    holder.pList = nullptr;
    if (HasMemory(*pSource)) WaitForSource(holder.pCommands);
    SetState(holder);

    const f32 width = static_cast<f32>(std::max<u32>(pSource->GetWidth(), 1));
    const bool keepsHeight = pSource->GetImageDimension() == kTextureArray;
    const f32 height = static_cast<f32>(keepsHeight ? pSource->GetHeight() : std::max<u32>(pSource->GetHeight(), 1));
    const f32 area[4] = {static_cast<f32>(window.x0), static_cast<f32>(window.y0), static_cast<f32>(window.x1),
                         static_cast<f32>(window.y1)};
    Viewport viewport = MakeViewport(width, height);
    RenderBuffer buffer;
    buffer.SetVirtualSize(width, height);
    buffer.SetPhysicalArea(std::min(area[0], area[2]), std::min(area[1], area[3]), std::max(area[0], area[2]),
                           std::max(area[1], area[3]));
    record::SetViewport(holder, viewport, buffer);

    record::Sampler sampler(false);
    sampler.Set(GetTextureData(*pSource));
    SetTarget(holder.pCommands, window, (mode & Mode_Mask) == Mode_SrgbView && window.format == BlitWindow::Format_Rgba8);
    holder.labels[0] = addresses.pEmptyString;
    holder.savedFlags |= DrawHolder::SavedFlag_State;
    holder.stateFlags |= DrawHolder::StateFlag_Saved;

    record::TextureDraw draw;
    draw.pSampler = reinterpret_cast<TextureSamplerData*>(&sampler.Get());
    draw.pViewport = &viewport;
    draw.pScale = static_cast<const f32*>(addresses.pBlitUnkA);      // 1, 1
    draw.pPosition = static_cast<const f32*>(addresses.pBlitUnkB);   // 0, 0
    draw.isOtherVariation = isFlipped == 1 ? 1 : 0;
    draw.unk24 = window.x1;
    draw.unk28 = window.y1;
    const bool isWide = (mode & Mode_Wide) != 0;
    const f32 white = static_cast<f32>(brightness);
    switch (window.format) {
    case BlitWindow::Format_Rgba8:
        if (debugKind != 0) {
            DrawDebug(holder, (mode & Mode_Mask) == Mode_Convert ? DebugArguments{0, 0} : DebugArguments{0, 1});
        } else if ((mode & Mode_Mask) == Mode_Convert) {
            DrawConverted(holder, draw, kProgramConvert, nullptr);
        } else {
            record::CopyTexture(holder, draw);
        }
        break;
    case BlitWindow::Format_Rgb10a2:
        if (debugKind != 0) {
            DrawDebug(holder, {1, 0});
        } else {
            const ColorRows matrix = Scale(isWide ? kHdr10Wide : kHdr10, white);
            DrawConverted(holder, draw, kProgramHdr10, &matrix);
        }
        break;
    case BlitWindow::Format_Rgba16f: {
        const ColorRows matrix = Scale(isWide ? kScrgbWide : kScrgb, white / kScrgbWhite);
        DrawConverted(holder, draw, kProgramScrgb, &matrix);
        break;
    }
    default: break;
    }
    holder.savedFlags &= static_cast<u8>(~DrawHolder::SavedFlag_State);
    holder.stateFlags &= static_cast<u8>(~DrawHolder::StateFlag_Saved);
    if ((holder.savedFlags & DrawHolder::SavedFlag_Label) != 0) holder.stateFlags |= DrawHolder::StateFlag_Saved;
    void* pOverlay = *static_cast<void* const*>(addresses.pBlitOverlay);
    if (pOverlay != nullptr) DrawBlitOverlay(pOverlay, holder, &window);
    nn::gfx::CommandBuffer(holder.pCommands).EndRendering();
}

void BlitWindow::SetPresentInterval(u8 interval) {
    if (presentInterval == interval) return;
    presentInterval = interval;
    if (pNvnWindow != nullptr) nn::gfx::GetResourceBackend().WindowSetPresentInterval(pNvnWindow, interval);
}

void BlitWindow::SetNumActiveTextures(u8 count) {
    numActiveTextures = count;
    nn::gfx::GetResourceBackend().WindowSetNumActiveTextures(pNvnWindow, count);
}

void BlitWindow::AcquireTexture(u32& waitIndex, u32& recordIndex, u32 ringCount) {
    waitIndex = recordIndex;
    recordIndex = ringCount != 0 ? (recordIndex + 1) % ringCount : 0u;
    s32 index = static_cast<s32>(texture);
    nn::gfx::GetResourceBackend().WindowAcquireTexture(pNvnWindow, pAcquireSync, &index);
    texture = static_cast<u32>(index);
}

void BlitWindow::ApplyCropIfDirty() {
    if (cropDirty != 1) return;
    nn::gfx::GetResourceBackend().WindowSetCrop(pNvnWindow, x0, y0, x1, y1);
    cropDirty = 0;
}

void BlitWindow::RecreateIfDirty() {
    constexpr u64 kForever = ~0ull;
    constexpr u32 kTarget2D = 1;
    constexpr u32 kFlagDisplay = 1;

    if (formatDirty != 1) return;
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    nn::gfx::Sync::Wait(pAcquireSync, kForever);

    GraphicsDevice& device = GetGraphicsDevice();
    nn::os::LockMutex(&device.queueMutex);
    nn::gfx::Queue::Finish(device.pQueue);
    gfx.WindowFinalize(pNvnWindow);

    const u32 count = std::min<u32>(numTextures, TextureCount);
    for (u32 i = 0; i < count; ++i) gfx.TextureFinalize(pTextures[i]);

    nn::gfx::TextureDesc desc{};
    desc.target = kTarget2D;
    desc.width = static_cast<u32>(width);
    desc.height = static_cast<u32>(height);
    desc.depth = 1;
    desc.levels = 1;
    desc.format = format;
    desc.flags = kFlagDisplay;

    u64 offset = 0;
    for (u32 i = 0; i < count; ++i) {
        u64 size = 0;
        u64 align = 0;
        gfx.TextureCalcSizes(device.pGfxDevice, desc, &size, &align, nullptr, nullptr);
        const u64 aligned = align > 1 ? ((size + align - 1) / align) * align : size;
        gfx.TextureInit(pTextures[i], device.pGfxDevice, desc, pMemoryPool, static_cast<s64>(offset));
        offset += aligned;
    }

    nn::gfx::WindowDesc winDesc{};
    winDesc.pNativeWindow = pNativeWindow;
    winDesc.ppTextures = pTextures;
    winDesc.numTextures = static_cast<s32>(numTextures);
    winDesc.numActiveTextures = static_cast<s32>(numTextures);
    winDesc.presentInterval = presentInterval;
    gfx.WindowInit(pNvnWindow, device.pGfxDevice, winDesc);
    gfx.WindowSetNumActiveTextures(pNvnWindow, numActiveTextures);
    gfx.WindowSetCrop(pNvnWindow, x0, y0, x1, y1);
    formatDirty = 0;
    nn::os::UnlockMutex(&device.queueMutex);
}

void BlitWindow::InitBuffers(void* pHeap) {
    constexpr u32 kTarget2D = 1;
    constexpr u32 kFlagDisplay = 1;
    constexpr u32 kPoolFlags = 0x21;
    constexpr u64 kPageAlign = 0x1000;
    constexpr usize kPoolSize = 0x100;
    constexpr usize kTextureSize = 0x80;
    constexpr usize kSyncSize = 0x40;
    constexpr usize kWindowSize = 0x280;

    auto alignUp = [](u64 size, u64 align) -> u64 { return align > 1 ? ((size + align - 1) / align) * align : size; };

    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    GraphicsDevice& device = GetGraphicsDevice();
    const engine::Calls& calls = engine::GetCalls();

    nn::gfx::TextureDesc desc{};
    desc.target = kTarget2D;
    desc.width = static_cast<u32>(width);
    desc.height = static_cast<u32>(height);
    desc.depth = 1;
    desc.levels = 1;
    desc.flags = kFlagDisplay;

    u64 maxTextureSize = 0;
    for (s32 i = 0; i < formatCount; ++i) {
        desc.format = *ppFormats[i];
        u64 size = 0;
        u64 align = 0;
        gfx.TextureCalcSizes(device.pGfxDevice, desc, &size, &align, nullptr, nullptr);
        maxTextureSize = std::max(maxTextureSize, alignUp(size, align));
    }

    const u32 count = numTextures < 4 ? numTextures : TextureCount;
    const u64 poolSize = alignUp(maxTextureSize * numTextures, kPageAlign);
    pMemoryPool = calls.heap_alloc(kPoolSize, pHeap, 8);
    void* pStorage = calls.heap_alloc(poolSize, pHeap, static_cast<s32>(kPageAlign));
    gfx.MemoryPoolInit(pMemoryPool, device.pGfxDevice, kPoolFlags, pStorage, poolSize);

    desc.format = format;
    u64 offset = 0;
    for (u32 i = 0; i < count; ++i) {
        const u32 slot = i < TextureCount ? i : 0u;
        pTextures[slot] = calls.heap_alloc(kTextureSize, pHeap, 8);
        u64 size = 0;
        u64 align = 0;
        gfx.TextureCalcSizes(device.pGfxDevice, desc, &size, &align, nullptr, nullptr);
        gfx.TextureInit(pTextures[slot], device.pGfxDevice, desc, pMemoryPool, static_cast<s64>(offset));
        offset += alignUp(size, align);
    }

    pAcquireSync = calls.heap_alloc(kSyncSize, pHeap, 8);
    gfx.SyncInit(pAcquireSync, device.pGfxDevice);
    pNvnWindow = calls.heap_alloc(kWindowSize, pHeap, 8);

    nn::gfx::WindowDesc winDesc{};
    winDesc.pNativeWindow = pNativeWindow;
    winDesc.ppTextures = pTextures;
    winDesc.numTextures = static_cast<s32>(numTextures);
    winDesc.numActiveTextures = static_cast<s32>(numTextures);
    winDesc.presentInterval = presentInterval;
    gfx.WindowInit(pNvnWindow, device.pGfxDevice, winDesc);

    s32 acquired = static_cast<s32>(texture);
    gfx.WindowAcquireTexture(pNvnWindow, pAcquireSync, &acquired);
    texture = static_cast<u32>(acquired);

    x0 = 0;
    y0 = 0;
    x1 = static_cast<s32>(desc.width);
    y1 = static_cast<s32>(desc.height);
}

}  // namespace agl
