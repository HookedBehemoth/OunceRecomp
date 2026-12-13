#include <utility>

#include "agl/agl_WindowBlit.h"
#include "nn/util/util_Memory.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_OcclusionDepth.h"

#include "agl/agl_GameLayer.h"

#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureDraw.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/os/os_Mutex.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_Queue.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/gfx/gfx_Texture.h"

namespace agl {

namespace {

constexpr u32 kFormatRgba8Srgb = 0x38;   // NVN's

/// Rows of a color matrix
struct ColorRows {
    f32 rows[3][4];
};

constexpr u32 kConstant_Matrix = 0x19;
constexpr f32 kScrgbWhite = 80.0f;   // the brightness of 1

// Rec. 709 to Rec. 2020 (Plain), and what WindowBlit::Mode_Wide takes
constexpr ColorRows kHdr10 = {{{0.627404f, 0.329282f, 0.0433136f, 0.0f}, {0.069097f, 0.91954f, 0.0113612f, 0.0f}, {0.0163916f, 0.0880132f, 0.895595f, 0.0f}}};
constexpr ColorRows kHdr10Wide = {{{0.753833f, 0.1985977f, 0.0475692f, 0.0f}, {0.0457448f, 0.941778f, 0.0124788f, 0.0f}, {-0.0012104f, 0.0176011f, 0.9836083f, 0.0f}}};
constexpr ColorRows kScrgb = {{{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}}};
constexpr ColorRows kScrgbWide = {{{1.2249389f, -0.2249377f, -2.4e-06f, 0.0f}, {-0.0420559f, 1.0420564f, 1.3e-06f, 0.0f}, {-0.0196379f, -0.0786366f, 1.0982733f, 0.0f}}};

ColorRows Scale(const ColorRows& matrix, f32 scale) {
    ColorRows scaled = matrix;
    for (auto& row : scaled.rows) {
        for (s32 i = 0; i < 3; ++i) row[i] *= scale;
    }
    return scaled;
}

/// The texture through one of the programs that change its colors
void DrawConverted(DrawHolder& holder, const record::TextureDraw& draw, SystemShaderProgram index, const ColorRows* pMatrix) {
    const ShaderProgramVariations& variations = record::GetSystemProgramVariations(index);
    const ShaderProgram& program = *variations.GetVariation(draw.isOtherVariation == 1 ? variations.pOptions[0].stride : 0u);
    record::BindProgram(program, holder);
    if (pMatrix != nullptr) record::SetConstant(holder, program, kConstant_Matrix, pMatrix, sizeof *pMatrix);
    record::DrawTexture(holder, program, draw);
}

struct DebugArguments {
    u8 isHdr = 0;
    u8 isPlain = 0;
};

void DrawDebug(DrawHolder& holder, const DebugArguments& arguments) {
    constexpr u16 kLines = 80;
    DebugBlit blit;
    blit.isOn = true;
    blit.isHdr = arguments.isHdr;
    blit.isPlain = arguments.isPlain;
    blit.lineCount = kLines;
    DrawDebugBlit(holder, blit);
}

/// An NVNtextureView
struct TextureView {
    u8 storage[0x80] = {};
};

constexpr usize kTextureData = 0x8;   // (a target's texture data is behind its functions)

void* GetTextureData(RenderTargetColor& source) { return reinterpret_cast<u8*>(&source) + kTextureData; }

bool HasMemory(RenderTargetColor& source) {
    return static_cast<const TextureData*>(GetTextureData(source))->memory.pPool != nullptr;
}

void WaitForSource(void* pCmd) {
    constexpr u32 kTargetBarrier = nn::gfx::BarrierBit_OrderFragments | nn::gfx::BarrierBit_InvalidateTexture;
    const bool takesL2 = (GetRenderManager().barrierFlags & RenderManager::BarrierFlag_L2Cache) != 0;
    nn::gfx::CommandBuffer(pCmd).Barrier(takesL2 ? kTargetBarrier | nn::gfx::BarrierBit_InvalidateL2Cache : kTargetBarrier);
}

void SetState(DrawHolder& holder) {
    DrawState state;
    record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~DrawState::Flag_BlendTarget0;
    record::Apply(state, holder);
}

/// The whole source, on the window's rectangle
Viewport MakeViewport(f32 width, f32 height) {
    Viewport viewport;
    viewport.vtable = record::GetViewportVirtuals();
    viewport.bounds.mode = agl::s_ViewportMode;
    const bool isTurned =
        viewport.bounds.mode == sead::DeviceRotation::kRot90 || viewport.bounds.mode == sead::DeviceRotation::kRot270;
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
    window.isDrawn = 1;
    DrawHolder holder;
    holder.pCommands = target.pCommands;
    holder.pList = nullptr;
    if (HasMemory(*pSource)) WaitForSource(holder.pCommands);
    SetState(holder);

    const f32 width = static_cast<f32>(nn::util::Max<u32>(pSource->GetWidth(), 1));
    const bool keepsHeight = pSource->GetImageDimension() == DynamicTextureShape::Type_1dArray;
    const f32 height = static_cast<f32>(keepsHeight ? pSource->GetHeight() : nn::util::Max<u32>(pSource->GetHeight(), 1));
    const f32 area[4] = {static_cast<f32>(window.x0), static_cast<f32>(window.y0), static_cast<f32>(window.x1),
                         static_cast<f32>(window.y1)};
    Viewport viewport = MakeViewport(width, height);
    RenderBuffer buffer;
    buffer.SetVirtualSize(width, height);
    buffer.SetPhysicalArea(nn::util::Min(area[0], area[2]), nn::util::Min(area[1], area[3]), nn::util::Max(area[0], area[2]),
                           nn::util::Max(area[1], area[3]));
    record::SetViewport(viewport, holder, buffer);

    record::Sampler sampler(false);
    sampler.Set(GetTextureData(*pSource));
    SetTarget(holder.pCommands, window, (mode & Mode_Mask) == Mode_SrgbView && window.format == BlitWindow::Format_Rgba8);
    holder.labels[0] = engine::pEmptyString;
    holder.savedFlags |= DrawHolder::SavedFlag_State;
    holder.stateFlags |= DrawHolder::StateFlag_Saved;

    record::TextureDraw draw;
    draw.pSampler = reinterpret_cast<TextureSamplerData*>(&sampler.Get());
    draw.pViewport = &viewport;
    draw.pScale = engine::pBlitUnkA;      // 1, 1
    draw.pPosition = engine::pBlitUnkB;   // 0, 0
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
            DrawConverted(holder, draw, SystemShaderProgram::TextureSrgbGamma, nullptr);
        } else {
            record::CopyTexture(holder, draw);
        }
        break;
    case BlitWindow::Format_Rgb10a2:
        if (debugKind != 0) {
            DrawDebug(holder, {1, 0});
        } else {
            const ColorRows matrix = Scale(isWide ? kHdr10Wide : kHdr10, white);
            DrawConverted(holder, draw, SystemShaderProgram::TexturePerceptualQuantizer, &matrix);
        }
        break;
    case BlitWindow::Format_Rgba16f: {
        const ColorRows matrix = Scale(isWide ? kScrgbWide : kScrgb, white / kScrgbWhite);
        DrawConverted(holder, draw, SystemShaderProgram::TextureColorSpace, &matrix);
        break;
    }
    default: break;
    }
    holder.savedFlags &= static_cast<u8>(~DrawHolder::SavedFlag_State);
    holder.stateFlags &= static_cast<u8>(~DrawHolder::StateFlag_Saved);
    if ((holder.savedFlags & DrawHolder::SavedFlag_Label) != 0) holder.stateFlags |= DrawHolder::StateFlag_Saved;
    void* pOverlay = static_cast<void*>(hr_pBlitOverlay);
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

    const u32 count = nn::util::Min<u32>(numTextures, TextureCount);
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

namespace {

/// The size rounded up to the alignment as the display's set-up rounds it: a size already a multiple stays, one whose
/// next multiple passes 2^64 becomes the alignment's largest multiple (an alignment of 0 makes 0 of any other size)
u64 AlignUpSaturated(u64 size, u64 alignment) {
    u64 quotient = alignment != 0 ? size / alignment : 0;
    if (size - quotient * alignment == 0) return size;
    quotient += 1;
    if (static_cast<u64>((static_cast<unsigned __int128>(alignment) * quotient) >> 64) != 0) {
        quotient = alignment != 0 ? ~u64{0} / alignment : 0;
    }
    return quotient * alignment;
}

}  // namespace

// display_buffers_pool_init
void BlitWindow::InitBuffers(void* pHeap) {
    constexpr u32 kTarget2d = 1;            // NVN_TEXTURE_TARGET_2D
    constexpr u32 kTextureFlagDisplay = 1;  // NVN_TEXTURE_FLAGS_DISPLAY
    constexpr u32 kPoolFlags = nn::gfx::MemoryPoolProperty_CpuInvisible | nn::gfx::MemoryPoolProperty_GpuCached;
    constexpr u64 kPage = 0x1000;
    constexpr usize kPoolObjectSize = 0x100;
    constexpr usize kTextureObjectSize = 0x80;
    constexpr usize kSyncSize = 0x40;
    constexpr usize kWindowSize = 0x280;
    constexpr usize kBuilderSize = 0x80;     // an NVNtextureBuilder, an NVNwindowBuilder

    engine::BeginPoolRole(engine::PoolRole::Images, "display_buffers_pool_init");
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    GraphicsDevice& device = GetGraphicsDevice();
    const u32 textureWidth = static_cast<u32>(width);
    const u32 textureHeight = static_cast<u32>(height);
    void* const pNvnDevice = device.pNvnDevice;
    alignas(8) u8 builders[TextureCount][kBuilderSize];
    auto setUpBuilder = [&](void* pBuilder, u32 textureFormat) {
        gfx.TextureBuilderSetDevice(pBuilder, pNvnDevice);
        gfx.TextureBuilderSetDefaults(pBuilder);
        gfx.TextureBuilderSetSize2D(pBuilder, static_cast<s32>(textureWidth), static_cast<s32>(textureHeight));
        gfx.TextureBuilderSetTarget(pBuilder, kTarget2d);
        gfx.TextureBuilderSetFormat(pBuilder, textureFormat);
        gfx.TextureBuilderSetFlags(pBuilder, kTextureFlagDisplay);
    };
    // (the storage alignment as a signed word, widened)
    auto storageSize = [&](const void* pBuilder) {
        const u64 size = gfx.TextureBuilderGetStorageSize(pBuilder);
        const s32 alignment = static_cast<s32>(gfx.TextureBuilderGetStorageAlignment(pBuilder));
        return AlignUpSaturated(size, static_cast<u64>(static_cast<s64>(alignment)));
    };

    // the largest texture of the formats the window may take, each described in the first builder
    u64 largest = 0;
    const u32* const* ppFormat = ppFormats;
    for (u64 left = static_cast<u64>(static_cast<s64>(formatCount)); left != 0; --left, ++ppFormat) {
        setUpBuilder(builders[0], **ppFormat);
        const u64 size = storageSize(builders[0]);
        largest = largest > size ? largest : size;
    }
    const u32 builderCount = numTextures < 4 ? numTextures : TextureCount;
    for (u32 i = 0; i < builderCount; ++i) setUpBuilder(builders[i], format);

    // one pool for every texture of the window (all of numTextures), in whole pages
    pMemoryPool = engine::heap_alloc(kPoolObjectSize, pHeap, 8);
    const u64 total = largest * numTextures;
    u64 poolSize = total;
    if ((total & (kPage - 1)) != 0) poolSize = total < ~(kPage - 1) ? (total & ~(kPage - 1)) + kPage : ~(kPage - 1);
    alignas(8) u8 builder[kBuilderSize];
    gfx.MemoryPoolBuilderSetDefaults(builder);
    gfx.MemoryPoolBuilderSetDevice(builder, device.pNvnDevice);
    gfx.MemoryPoolBuilderSetFlags(builder, kPoolFlags);
    void* pStorage = engine::heap_new(poolSize, pHeap, static_cast<s32>(kPage));
    gfx.MemoryPoolBuilderSetStorage(builder, pStorage, poolSize);
    gfx.MemoryPoolInitialize(pMemoryPool, builder);

    u64 offset = 0;
    for (u32 i = 0; i < builderCount; ++i) {
        void* pTexture = engine::heap_alloc(kTextureObjectSize, pHeap, 8);
        const u32 slot = i < TextureCount ? i : 0u;
        pTextures[slot] = pTexture;
        gfx.TextureBuilderSetStorage(builders[i], pMemoryPool, static_cast<s64>(offset));
        offset += storageSize(builders[i]);
        gfx.TextureInitialize(pTextures[slot], builders[i]);
    }

    pAcquireSync = engine::heap_alloc(kSyncSize, pHeap, 8);
    // (the backend reads the NVN device at the pointer it is given: the device's, as the game passes it)
    gfx.SyncInit(pAcquireSync, &device.pNvnDevice);
    pNvnWindow = engine::heap_alloc(kWindowSize, pHeap, 8);
    nn::gfx::WindowDesc windowDesc{};
    windowDesc.pNativeWindow = pNativeWindow;
    windowDesc.ppTextures = pTextures;
    windowDesc.numTextures = numTextures;
    windowDesc.numActiveTextures = numTextures;
    windowDesc.presentInterval = presentInterval;
    // (its builder's defaults, device, native window, textures, active textures and interval, as the game sets them)
    gfx.WindowInit(pNvnWindow, &device.pNvnDevice, windowDesc);
    gfx.WindowAcquireTexture(pNvnWindow, pAcquireSync, reinterpret_cast<s32*>(&texture));

    x0 = 0;
    y0 = 0;
    x1 = static_cast<s32>(textureWidth);
    y1 = static_cast<s32>(textureHeight);
    engine::EndPoolRole();
}

void DrawDebugBlit(DrawHolder& holder, const DebugBlit& blit) {
    if (!blit.isOn) return;
    constexpr u32 kConstant_IsHdr = 0;
    constexpr u32 kConstant_IsPlain = 1;
    constexpr u32 kConstant_Step = 2;
    const f32 step = blit.lineCount == 0 ? 1.0f : 1.0f / static_cast<f32>(blit.lineCount);
    const ShaderProgram& program = record::GetSystemProgram(SystemShaderProgram::DevColorBars);
    record::BindProgram(program, holder);
    record::SetConstantWord(program, holder, kConstant_IsHdr, blit.isHdr);
    record::SetConstantWord(program, holder, kConstant_IsPlain, blit.isPlain);
    record::SetConstantFloat(program, holder, kConstant_Step, step);
    nn::gfx::CommandBuffer(holder.pCommands).DrawArrays(nn::gfx::DrawPrimitive::Triangles, 0, 3);
}

void WindowFrameBuffer::Bind(DrawHolder& holder) {
    // (the push takes it as a render buffer: the same frame buffer root)
    record::PushTarget(holder, *reinterpret_cast<RenderBuffer*>(this), "sead");
    nn::gfx::CommandBuffer(holder.pCommands).SetRenderTargets(1, &pColorTexture, nullptr, pDepthTexture, nullptr);
}

void WindowFrameBuffer::CopyToWindow(DrawHolder& holder, BlitWindow& window) const {
    constexpr u32 kCopy_Linear = 1;
    const auto windowWidth = static_cast<s32>(window.width);
    const auto windowHeight = static_cast<s32>(window.height);
    window.isDrawn = 1;
    nn::gfx::CopyRegion to;
    to.width = windowWidth;
    to.height = windowHeight;
    to.depth = 1;
    nn::gfx::CopyRegion from;
    from.width = static_cast<s32>(physicalArea[2] - physicalArea[0]);
    from.height = static_cast<s32>(physicalArea[3] - physicalArea[1]);
    from.depth = 1;
    nn::gfx::CommandBuffer(holder.pCommands).CopyTextureToTexture(pColorTexture, nullptr, &from, *window.GetTexture(), nullptr, &to,
                                                                  kCopy_Linear);
}

void WindowFrameBuffer::Clear(DrawHolder& holder, u32 flags, const f32* pColor, f32 depth, s32 stencil) {
    nn::gfx::CommandBuffer commands(holder.pCommands);
    if ((flags & Clear_Color) != 0) commands.ClearColor(0, pColor, nn::gfx::ClearColorMask_Rgba);
    if ((flags & (Clear_Depth | Clear_Stencil)) == 0) return;
    commands.ClearDepthStencil(depth, (flags & Clear_Depth) != 0 ? 1u : 0u, stencil, (flags & Clear_Stencil) != 0 ? 1u : 0u);
}

WindowFrameBuffer* CreateWindowFrameBuffer(void* pHeap, const f32* pVirtualSize, u32 width, u32 height) {
    constexpr u32 kTarget2d = 1;                 // NVN_TEXTURE_TARGET_2D
    constexpr u32 kColorFormat = 0x25;           // NVN_FORMAT_RGBA8
    constexpr u32 kDepthFormat = 0x35;
    constexpr u32 kTextureFlags = 8;
    constexpr u32 kPoolFlags = 0xa1;
    constexpr u64 kPage = 0x1000;
    constexpr usize kPoolObjectSize = 0x100;
    constexpr usize kTextureObjectSize = 0x80;
    constexpr usize kBuilderSize = 0x80;

    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    void* const pNvnDevice = GetGraphicsDevice().pNvnDevice;
    alignas(8) u8 colorBuilder[kBuilderSize];
    gfx.TextureBuilderSetDevice(colorBuilder, pNvnDevice);
    gfx.TextureBuilderSetDefaults(colorBuilder);
    gfx.TextureBuilderSetSize2D(colorBuilder, static_cast<s32>(width), static_cast<s32>(height));
    gfx.TextureBuilderSetTarget(colorBuilder, kTarget2d);
    gfx.TextureBuilderSetFormat(colorBuilder, kColorFormat);
    gfx.TextureBuilderSetFlags(colorBuilder, kTextureFlags);
    alignas(8) u8 depthBuilder[kBuilderSize];
    nn::util::CopyMemory(depthBuilder, colorBuilder, kBuilderSize);
    gfx.TextureBuilderSetFormat(depthBuilder, kDepthFormat);

    void* pPool = engine::heap_alloc(kPoolObjectSize, pHeap, 8);
    void* pColorTexture = engine::heap_alloc(kTextureObjectSize, pHeap, 8);
    void* pDepthTexture = engine::heap_alloc(kTextureObjectSize, pHeap, 8);
    // (the colour texture's size rounded to the depth texture's alignment, a signed word widened)
    auto colorSize = [&]() {
        const u64 size = gfx.TextureBuilderGetStorageSize(colorBuilder);
        const s32 alignment = static_cast<s32>(gfx.TextureBuilderGetStorageAlignment(depthBuilder));
        return AlignUpSaturated(size, static_cast<u64>(static_cast<s64>(alignment)));
    };
    const u64 colorBytes = colorSize();
    const u64 total = gfx.TextureBuilderGetStorageSize(depthBuilder) + colorBytes;
    u64 poolSize = total;
    if ((total & (kPage - 1)) != 0) poolSize = total < ~(kPage - 1) ? (total & ~(kPage - 1)) + kPage : ~(kPage - 1);
    alignas(8) u8 poolBuilder[kBuilderSize];
    gfx.MemoryPoolBuilderSetDefaults(poolBuilder);
    gfx.MemoryPoolBuilderSetDevice(poolBuilder, pNvnDevice);
    gfx.MemoryPoolBuilderSetFlags(poolBuilder, kPoolFlags);
    void* pStorage = engine::heap_new(poolSize, pHeap, static_cast<s32>(kPage));
    gfx.MemoryPoolBuilderSetStorage(poolBuilder, pStorage, poolSize);
    gfx.MemoryPoolInitialize(pPool, poolBuilder);

    auto registerTexture = [&](const void* pTexture) {
        GraphicsDevice& device = GetGraphicsDevice();
        nn::os::LockMutex(&device.texturePoolMutex);
        const s32 id = __atomic_fetch_add(&device.nextTextureId, 1, __ATOMIC_SEQ_CST);
        gfx.RegisterTexture(device.texturePool, id, pTexture, nullptr);
        nn::os::UnlockMutex(&device.texturePoolMutex);
    };
    gfx.TextureBuilderSetStorage(colorBuilder, pPool, 0);
    const u64 depthOffset = colorSize();
    gfx.TextureInitialize(pColorTexture, colorBuilder);
    registerTexture(pColorTexture);
    gfx.TextureBuilderSetStorage(depthBuilder, pPool, static_cast<s64>(depthOffset));
    gfx.TextureInitialize(pDepthTexture, depthBuilder);
    registerTexture(pDepthTexture);

    auto* pBuffer = static_cast<WindowFrameBuffer*>(engine::heap_alloc(sizeof(WindowFrameBuffer), pHeap, 8));
    constexpr usize kVtableHeader = 0x10;   // (a vtable symbol's address to its first function)
    pBuffer->pVirtuals = engine::pWindowFrameBufferVtable + kVtableHeader;
    pBuffer->virtualSize[0] = pVirtualSize[0];
    pBuffer->virtualSize[1] = pVirtualSize[1];
    pBuffer->physicalArea[0] = 0.0f;
    pBuffer->physicalArea[1] = 0.0f;
    pBuffer->physicalArea[2] = static_cast<f32>(width);
    pBuffer->physicalArea[3] = static_cast<f32>(height);
    pBuffer->pColorTexture = pColorTexture;
    pBuffer->pDepthTexture = pDepthTexture;
    return pBuffer;
}

}  // namespace agl
