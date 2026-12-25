#include "nn/gfx/gfx_Texture.h"

#include <algorithm>
#include <iterator>

#include "engine/engine_Deviation.h"
#include "engine/engine_System.h"
#include "gpu_object_api.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Device.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/util/util_BitUtil.h"

namespace nn::gfx {

namespace {

/// The NVN objects lie right after the gfx objects' heads
static_assert(sizeof(Texture) == 0x10);
static_assert(sizeof(TextureView) == 0x18);

/// nn::gfx GpuAccess bits the builder reads
constexpr u32 GpuAccess_ColorBuffer = 1u << 7;
constexpr u32 GpuAccess_DepthStencil = 1u << 8;
constexpr u32 GpuAccess_ScanBuffer = 1u << 10;

/// NVN's texture flags (NVNtextureFlags)

/// What a linear texture's stride is a multiple of: a render target's, another's
constexpr u64 LinearRenderTargetStrideAlignment = 0x80;
constexpr u64 LinearStrideAlignment = 0x20;

// f_812c3320: an image format (nn::gfx's, sorted) as NVN's; 0: none (the engine's table)
nvn::Format ToNvnFormat(s32 format) {
    static constexpr s32 Table[][2] = {
        {513, 1}, {514, 2}, {515, 3}, {516, 4}, {769, 57}, {1281, 59}, {1537, 152}, {1793, 60},
        {2049, 149}, {2305, 13}, {2306, 14}, {2307, 15}, {2308, 16}, {2561, 6}, {2562, 7}, {2563, 8},
        {2564, 9}, {2565, 5}, {2567, 50}, {2817, 37}, {2818, 38}, {2819, 39}, {2820, 40}, {2822, 56},
        {3073, 154}, {3078, 156}, {3333, 64}, {3585, 61}, {3587, 62}, {3845, 63}, {4609, 18}, {4610, 19},
        {4611, 20}, {4612, 21}, {4613, 17}, {4871, 53}, {5123, 11}, {5124, 12}, {5125, 10}, {5127, 52},
        {5377, 42}, {5378, 43}, {5379, 44}, {5380, 45}, {5381, 41}, {5639, 54}, {5891, 23}, {5892, 24},
        {5893, 22}, {6147, 35}, {6148, 36}, {6149, 34}, {6403, 47}, {6404, 48}, {6405, 46}, {6657, 66},
        {6662, 70}, {6913, 67}, {6918, 71}, {7169, 68}, {7174, 72}, {7425, 73}, {7426, 74}, {7681, 75},
        {7682, 76}, {7941, 79}, {7946, 80}, {8193, 77}, {8198, 78}, {11521, 121}, {11526, 135}, {11777, 122},
        {11782, 136}, {12033, 123}, {12038, 137}, {12289, 124}, {12294, 138}, {12545, 125}, {12550, 139}, {12801, 126},
        {12806, 140}, {13057, 127}, {13062, 141}, {13313, 128}, {13318, 142}, {13569, 129}, {13574, 143}, {13825, 130},
        {13830, 144}, {14081, 131}, {14086, 145}, {14337, 132}, {14342, 146}, {14593, 133}, {14598, 147}, {14849, 134},
        {14854, 148}, {15105, 151},
    };
    const auto* pEnd = std::end(Table);
    const auto* pFound = std::lower_bound(std::begin(Table), pEnd, format,
                                          [](const s32 (&entry)[2], s32 key) { return entry[0] < key; });
    if (pFound == pEnd || format < (*pFound)[0]) return nvn::Format::None;
    return static_cast<nvn::Format>((*pFound)[1]);
}

// f_812c33e0: an image dimension as NVN's texture target (the engine's table)
u32 ToNvnTarget(u8 dimension) {
    static constexpr u32 Table[] = {0, 1, 2, 8, 3, 4, 5, 6, 9, 7};
    return Table[dimension];
}

// An nn::gfx channel mapping (zero, one, R, G, B, A) as NVN's swizzle: the same numbers (the engine's table)
u32 ToNvnSwizzle(u8 channel) {
    static constexpr u32 Table[] = {0, 1, 2, 3, 4, 5};
    return Table[channel];
}

[[noreturn]] void UnexpectedStorageDimension() {
    engine::Fatal("gfx: SetUpTextureBuilder: a storage dimension out of nn::gfx's");   // nn::detail::UnexpectedDefaultImpl
    __builtin_unreachable();
}

// f_812be1d0: the image dimension of a storage dimension, with layers or not, with samples or not
u8 GetImageDimension(u8 storageDimension, bool isArray, bool isMultisample) {
    switch (storageDimension) {
    case 3:
        return ImageDimension_3d;
    case 2:
        if (isArray) return isMultisample ? ImageDimension_2dMultisampleArray : ImageDimension_2dArray;
        return isMultisample ? ImageDimension_2dMultisample : ImageDimension_2d;
    case 1:
        return isArray ? ImageDimension_1dArray : ImageDimension_1d;
    default:
        UnexpectedStorageDimension();
    }
}

// f_812be130: the bytes of a row of texels of a channel format (the high bits of an image format): the block-compressed
// formats (0x1a..0x3a) count blocks of the width, of the format's width for 0x27..0x3a, else 4 (the engine's tables)
u32 GetRowBytes(u32 width, s32 channelFormat) {
    static constexpr u32 BlockWidths[] = {16, 8, 16, 8, 8, 4, 4, 5, 5, 6, 6, 8, 8, 8, 10, 10, 10, 10, 12, 12};
    static constexpr u32 BlockBytes[] = {8,  16, 16, 8,  16, 16, 16, 8,  16, 8,  8,  8,  16, 32, 32, 32, 32,
                                         8,  8,  16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 2};
    constexpr u32 FirstCompressed = 0x1a;
    constexpr u32 FirstSized = 0x27;
    const u32 format = static_cast<u32>(channelFormat);
    const u32 compressed = format - FirstCompressed;
    u32 units = width;
    if (compressed <= 0x20) {
        const u32 sized = format - FirstSized;
        const u32 blockWidth = sized <= 0x13 ? BlockWidths[sized] : 4;
        units = (width + blockWidth - 1) / blockWidth;
    }
    if (compressed < 0x22) return BlockBytes[compressed] * units;
    u32 bytes = format == 0x18 ? 0xc : 0x10;
    if (format < 0x18) bytes = 8;
    if (format < 0x15) bytes = 4;
    if (format < 0xb) bytes = 2;
    if (channelFormat < 3) bytes = 1;
    return bytes * units;
}

}  // namespace

// gfx_texture_builder_set_info
void SetUpTextureBuilder(NvnTextureBuilderObject* pBuilder, const TextureInfoData& info) {
    ResourceBackend& backend = GetResourceBackend();
    const s32 arrayLength = info.arrayLength;
    const u8 dimension = GetImageDimension(info.storageDimension, arrayLength > 1, info.sampleCount > 1);
    const u32 target = ToNvnTarget(dimension);
    backend.TextureBuilderSetDefaults(pBuilder);
    backend.TextureBuilderSetWidth(pBuilder, info.width);
    // (a 1D array's layers are its height, a 2D array's its depth)
    backend.TextureBuilderSetHeight(pBuilder, dimension == ImageDimension_1dArray ? arrayLength : info.height);
    const bool isLayered2d = dimension == ImageDimension_2dArray || dimension == ImageDimension_2dMultisampleArray;
    backend.TextureBuilderSetDepth(pBuilder, isLayered2d ? arrayLength : info.depth);
    backend.TextureBuilderSetLevels(pBuilder, info.mipCount);
    if (info.sampleCount > 1) backend.TextureBuilderSetSamples(pBuilder, info.sampleCount);
    backend.TextureBuilderSetTarget(pBuilder, target);
    backend.TextureBuilderSetFormat(pBuilder, ToNvnFormat(static_cast<s32>(info.format)));

    const u32 renderTarget = info.gpuAccessFlags & (GpuAccess_ColorBuffer | GpuAccess_DepthStencil);
    const bool isLinear = info.tileMode == TextureInfoData::TileMode_Linear;
    constexpr nvn::TextureFlags kCompressibleImage = nvn::TextureFlags::Image | nvn::TextureFlags::Compressible;
    nvn::TextureFlags flags = (!isLinear && renderTarget != 0) ? kCompressibleImage : nvn::TextureFlags::Image;
    if ((info.gpuAccessFlags & GpuAccess_ScanBuffer) != 0) flags = flags | nvn::TextureFlags::Display;
    if (NN_UTIL_HAS_ANY(info.flags, TextureInfoFlag::Sparse)) flags = flags | nvn::TextureFlags::Sparse;
    // (a bit NVN's header has no name for)
    if (NN_UTIL_HAS_ANY(info.flags, TextureInfoFlag::NvnFlag11)) flags = flags | static_cast<nvn::TextureFlags>(1u << 11);
    if (isLinear) {
        const u64 rowBytes = GetRowBytes(static_cast<u32>(info.width), static_cast<s32>(info.format) >> 8);
        const u64 alignment = renderTarget != 0 ? LinearRenderTargetStrideAlignment : LinearStrideAlignment;
        flags = flags | (renderTarget != 0 ? nvn::TextureFlags::LinearRenderTarget : nvn::TextureFlags::Linear);
        backend.TextureBuilderSetStride(pBuilder, static_cast<s64>(nn::util::AlignUp(rowBytes, alignment)));
    }
    backend.TextureBuilderSetFlags(pBuilder, flags);
    if (NN_UTIL_HAS_ANY(info.flags, TextureInfoFlag::PackagedLayout)) {
        backend.TextureBuilderSetPackagedTextureLayout(pBuilder, &info.packagedLayout);
    }
}

// gfx_texture_storage_size_get
void GetTextureStorageSize(u64* pSize, u64* pAlignment, const Device* pDevice, const TextureInfoData& info) {
    ResourceBackend& backend = GetResourceBackend();
    NvnTextureBuilderObject builder = {};   // (zeroed, as the engine's are before their device is set)
    backend.TextureBuilderSetDevice(&builder, pDevice->pNvnDevice);
    SetUpTextureBuilder(&builder, info);
    *pSize = backend.TextureBuilderGetStorageSize(&builder);
    *pAlignment = backend.TextureBuilderGetStorageAlignment(&builder);
}

// gfx_texture_initialize
void Texture::Initialize(const Device* pDevice, const TextureInfoData& info, const MemoryPool* pPool, s64 offset,
                         u64 /*size*/) {
    ResourceBackend& backend = GetResourceBackend();
    NvnTextureBuilderObject builder = {};
    backend.TextureBuilderSetDevice(&builder, pDevice->pNvnDevice);
    SetUpTextureBuilder(&builder, info);
    backend.TextureBuilderSetStorage(&builder, pPool->GetHandle(), offset);
    // (a texture the shaders read, GpuAccess bit 5, goes on to f_812c5950 with the pool, the offset and the size: it
    // does nothing)
    m_pNvnTexture = reinterpret_cast<NvnTextureObject*>(this + 1);   // (TextureObject's storage)
    backend.TextureInitialize(m_pNvnTexture, &builder);
    m_Flags = static_cast<u8>(m_Flags & ~1u);
    m_State = 1;
}

// texdata_finalize_texture
void Texture::Finalize(const Device* /*pDevice*/) {
    GetResourceBackend().TextureFinalize(m_pNvnTexture);
    m_pNvnTexture = nullptr;
    m_State = 0;
}

TextureViewInfoData TextureViewInfoData::MakeDefault() {
    TextureViewInfoData info = {};
    info.dimension = ImageDimension_2d;
    constexpr ChannelMapping kIdentity[] = {ChannelMapping_Red, ChannelMapping_Green, ChannelMapping_Blue, ChannelMapping_Alpha};
    std::copy_n(kIdentity, 4, info.channelMapping);
    info.levelCount = 1;
    info.layerCount = 1;
    return info;
}

// gfx_texture_view_initialize
void TextureView::Initialize(const Device* /*pDevice*/, const TextureViewInfoData& info) {
    m_pNvnTexture = info.pTexture->GetNvnTexture();
    m_pNativeView = reinterpret_cast<vk::TextureView*>(this + 1);   // (TextureViewObject's storage)
    vk::TextureView& view = *m_pNativeView;
    view = {};
    view.SetLevels(info.baseLevel, info.levelCount);
    if (info.dimension != ImageDimension_3d) view.SetLayers(info.baseLayer, info.layerCount);
    view.SetFormat(ToNvnFormat(static_cast<s32>(info.format)));   // (f_812c5960)
    const auto channel = [&](s32 i) { return static_cast<NvnTextureSwizzle>(ToNvnSwizzle(info.channelMapping[i])); };
    view.SetSwizzle(channel(0), channel(1), channel(2), channel(3));
    view.SetDepthStencilMode(info.depthStencilMode != 0 ? NvnTextureDepthStencilMode::Stencil : NvnTextureDepthStencilMode::Depth);
    view.SetTarget(static_cast<NvnTextureTarget>(ToNvnTarget(info.dimension)));
    m_Flags = static_cast<u8>(m_Flags & ~1u);
    m_State = 1;
}

// texdata_finalize_view
void TextureView::Finalize(const Device* /*pDevice*/) {
    m_State = 0;
    m_pNvnTexture = nullptr;
    m_pNativeView = nullptr;
}

void Texture::WriteTexels(const NvnTextureObject* pNativeTexture, const vk::TextureView* pView, const CopyRegion* pRegion, const u8* pTexels) {
    if (g_pBeforeCommand != nullptr) g_pBeforeCommand();
    vk::WriteTexels(reinterpret_cast<const nvn_tex*>(pNativeTexture), pView, reinterpret_cast<const NVNcopyRegion&>(*pRegion), pTexels);
}

void Texture::ReadTexels(const NvnTextureObject* pNativeTexture, const vk::TextureView* pView, const CopyRegion* pRegion, u8* pTexels) {
    if (g_pBeforeCommand != nullptr) g_pBeforeCommand();
    vk::ReadTexels(reinterpret_cast<const nvn_tex*>(pNativeTexture), pView, reinterpret_cast<const NVNcopyRegion&>(*pRegion), pTexels);
}

void RegisterTexture(s32 id, const NvnTextureObject* pTexture, const vk::TextureView* pView) {
    vk::RegisterTexture(id, reinterpret_cast<const nvn_tex*>(pTexture), pView);
}

void RegisterSampler(s32 id, const SamplerState& sampler) { vk::RegisterSampler(id, sampler); }

}  // namespace nn::gfx
