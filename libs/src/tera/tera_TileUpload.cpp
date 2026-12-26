// The terrain textures on the GPU: their memory, their making and what is drawn with them
#include "tera/tera_TileUpload.h"

#include <cstring>

#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_TextureTexels.h"
#include "engine/engine_Deviation.h"
#include "nn/util/util_BitUtil.h"
#include "nn/util/util_MinMax.h"
#include "ounce/ounce_Texels.h"
#include "tera/tera_Height.h"

namespace tera {


namespace {

constexpr u32 kLevelCountShift = 8;   // Descriptor::flags
constexpr u32 kLayerCountShift = 12;
constexpr u32 kNoAlign = 4;
constexpr u32 kMinAlign = 8;
constexpr u32 kPageSize = 0x1000;
constexpr u32 kLevelCountMask = 0xf;
constexpr u32 kLayerCountMask = 0x7;

u32 GetLayerCount(const Descriptor& desc) { return ((desc.flags >> kLayerCountShift) & kLayerCountMask) + 1; }
u32 GetTexelCount(const Descriptor& desc) { return desc.texels + desc.border * 2u; }

// The GPU gets plain texels of compressed formats when they were decoded for the editor.
u32 GetGpuFormat(const Descriptor& desc) {
    return (desc.load_flags & Descriptor::Flag_Edited) != 0 ? BaseFormat(desc.format) : desc.format;
}

/// A texture as a descriptor describes it, without memory
agl::TextureData Describe(const Descriptor& desc) {
    using Shape = agl::DynamicTextureShape;
    using agl::DynamicTextureShapeFlag;
    const u32 size = GetTexelCount(desc);
    const u32 layers = GetLayerCount(desc);
    const bool isMinimal = (desc.load_flags & Descriptor::Flag_MinimalLayout) != 0;
    agl::TextureData texture;
    texture.format = static_cast<agl::TextureFormat>(GetGpuFormat(desc));
    texture.SetUpShape(layers > 1 ? Shape::Type_2dArray : Shape::Type_2d, size, size, layers, (desc.flags >> kLevelCountShift) & kLevelCountMask,
                       isMinimal ? DynamicTextureShapeFlag::MinimalLayout : DynamicTextureShapeFlag::None, 0);
    return texture;
}

/// Whether the texture's memory may hold its file's texels (a polish sets GpuTexels too, and its memory holds nothing)
bool MayHoldFileTexels(const ResourceData& data) {
    return NN_UTIL_HAS_ANY(data.load_flags, ResourceLoadFlag::GpuTexels) && !NN_UTIL_HAS_ANY(data.load_flags, ResourceLoadFlag::Uploaded);
}

}  // namespace

void Descriptor::UpdateTextureSize() {
    TextureSizeHook* hook = TextureSizeHook::s_pInstance;
    gpu_align = kNoAlign;
    gpu_size = 0;
    if ((load_flags & (Flag_GpuTexels | Flag_CpuCopy)) != 0) {
        const agl::DynamicTextureShape shape = Describe(*this).shape;
        gpu_align = nn::util::AlignUp<u32>(shape.alignment, kPageSize);
        gpu_size = static_cast<u32>(shape.size) + shape.secondSize;
        if (hook != nullptr) hook->ChangeGpuSize(&gpu_align, this);
        gpu_align = nn::util::AlignUp<u32>(gpu_align, kMinAlign);
    }

    cpu_align = kNoAlign;
    cpu_size = 0;
    if ((flags & Flag_CpuTexels) != 0 || (load_flags & Flag_CpuCopy) != 0) {
        const u32 size = GetTexelCount(*this);
        cpu_size = size * size * GetLayerCount(*this) * TextureFormatEntry(BaseFormat(format))->texel_bytes;
        if (hook != nullptr) hook->ChangeCpuSize(&cpu_align, this);
        cpu_align = nn::util::AlignUp<u32>(cpu_align, kMinAlign);
    }

    if (resource_type != nullptr) {
        resource_type->GetExtraSize(&extra_align, this);
    } else {
        extra_align = 0;
        extra_size = 0;
    }
}

void UploadTexels(const StreamLoad& load, const Descriptor& desc, const u8* texels) {
    if (BaseFormat(GetGpuFormat(desc)) != GetGpuFormat(desc)) return;

    agl::TextureData texture = Describe(desc);
    texture.PlaceInTile(*load.gpu_memory, load.data->tile_image);
    agl::TexelRegion region;
    region.width = region.height = static_cast<s32>(GetTexelCount(desc));
    region.depth = static_cast<s32>(GetLayerCount(desc));
    agl::WriteTexels(texture, region, texels, agl::TexelPath_Direct);

    const bool hasOneLevel = ((desc.flags >> kLevelCountShift) & kLevelCountMask) == 1;
    if (hasOneLevel) load.data->load_flags = load.data->load_flags | ResourceLoadFlag::GpuTexels;
    load.data->load_flags = load.data->load_flags | ResourceLoadFlag::Uploaded;
    if (texture.textureId != agl::TextureData::NoTexture) texture.Unregister();
}

ResourceData* ResourceData::Construct(void* memory, const Descriptor& desc, const agl::GPUMemAddress& gpu_memory, const u8* texels,
                                      u8* extra, ResourceLoadFlag flags) {
    ResourceData& data = *static_cast<ResourceData*>(memory);
    const auto clear = [&data](u64 begin, u64 end) { std::memset(reinterpret_cast<u8*>(&data) + begin, 0, end - begin); };
    clear(0, NN_OFFSETOF(ResourceData, tile_image));
    clear(NN_OFFSETOF(ResourceData, name_room), sizeof(ResourceData));
    data.virtuals = s_ResourceDataVirtuals;
    data.texture.pName = reinterpret_cast<const nn::util::ResString*>(&data.texture_name);
    data.texture.pTexture = &data.gfx_texture;
    data.texture.pView = &data.gfx_view;
    data.gfx_view.SetUserPtr(&data.texture);
    data.sampler.InitializeState();
    data.sampler.ShowDefault();
    data.point_sampler.InitializeState();
    data.point_sampler.ShowDefault();
    data.load_flags = flags & ~ResourceLoadFlag::TexelsWritten;
    data.Setup(desc, gpu_memory, texels, extra);
    // DEVIATION(texture-storage-handed-over)
    const bool isWritten = NN_UTIL_HAS_ANY(flags, ResourceLoadFlag::TexelsWritten);
    if (gpu_memory.pPool != nullptr && MayHoldFileTexels(data)) {
        ounce::HandOverTile(data.sampler, isWritten ? ounce::TileEvent::Loaded : ounce::TileEvent::Kept);
        OUNCE_DEVIATION(texture-storage-handed-over);
    }
    return &data;
}

void ResourceData::Setup(const Descriptor& desc, const agl::GPUMemAddress& gpu_memory, const u8* texels, u8* extra) {
    using enum agl::SamplerFilter;
    agl::TextureData gpuTexture = Describe(desc);
    if (gpu_memory.pPool != nullptr) {
        gpuTexture.PlaceInTile(gpu_memory, tile_image);
        sampler.Show(gpuTexture);
        sampler.SetWrap(agl::SamplerWrap::ClampToEdge);
        sampler.SetFilter(Linear, Linear, agl::SamplerMipFilter::Nearest);
        point_sampler.Show(gpuTexture);
        point_sampler.SetWrap(agl::SamplerWrap::ClampToEdge);
        point_sampler.SetFilter(Nearest, Nearest, agl::SamplerMipFilter::Nearest);
        texture_name.length = 0;
        texture_name.text[0] = texture_name.text[1] = '\0';
        texture.slot = nn::gfx::DescriptorSlot{static_cast<u64>(static_cast<s64>(sampler.textureId))};
    }
    height_texels = texels;
    height_bounds = extra;
    height_texels_size = desc.cpu_size;

    CpuImage image{};
    if (desc.resource_type != nullptr) {
        desc.resource_type->MakeImage(&image, this, &desc);
    } else {
        CpuImageHeader(&image, this, &desc);
    }
    height_image = image;
    if (gpuTexture.textureId != agl::TextureData::NoTexture) gpuTexture.Unregister();
}

void OnTextureMoved(void* /*owner*/, const StreamNotice& notice) {
    const TerrainTextureKey& key = *static_cast<const TerrainTextureKey*>(notice.texture);
    const Descriptor& desc = *key.desc;
    auto* texels = static_cast<u8*>(notice.cpu_memory);
    const u64 alignMask = desc.extra_align != 0 ? desc.extra_align - 1 : 0;
    auto* extra = reinterpret_cast<u8*>((reinterpret_cast<u64>(texels) + desc.cpu_size + alignMask) & ~alignMask);
    ResourceData& data = *key.node->FindResource(desc.slot)->data;
    data.Setup(desc, *notice.gpu_memory, texels, extra);
    // DEVIATION(texture-storage-handed-over)
    if (notice.gpu_memory->pPool != nullptr && MayHoldFileTexels(data)) {
        ounce::HandOverTile(data.sampler, ounce::TileEvent::Kept);
        OUNCE_DEVIATION(texture-storage-handed-over);
    }
}

}  // namespace tera
