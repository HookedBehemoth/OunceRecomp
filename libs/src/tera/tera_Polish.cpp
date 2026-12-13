#include "tera/tera_Polish.h"
#include "agl/agl_CompressedCopy.h"

#include "agl/agl_DrawHolder.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureFormat.h"
#include "agl/agl_TextureLevels.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/os/os_Atomic.h"
#include "tera/tera_Height.h"

namespace tera {
namespace {

constexpr s32 kNotReady = -1;
constexpr s32 kNotYet = 0;
constexpr s32 kDone = 3;
constexpr s32 kFromParentMode = 3;
constexpr s32 kEdgesNone = 4;
constexpr u16 kLevelCountMask = 0xf00;    // descriptor flags: bits 8..11 the level count
constexpr u32 kLevelCountShift = 8;
constexpr u32 kLayerShift = 12;           // descriptor flags: bits 12..14 the layer count - 1
constexpr u32 kDependencyMask = 3u << Descriptor::kDependencyCountShift;
constexpr u32 kViewLevels = 3;            // the nodes above this level ask the views to update

void SetFlag(Resource& resource, ResourceFlag flag) {
    nn::os::AtomicRef<u32>(resource.flags).fetch_or(static_cast<u32>(flag));
}

void ClearFlag(Resource& resource, ResourceFlag flag) {
    nn::os::AtomicRef<u32>(resource.flags).fetch_and(~static_cast<u32>(flag));
}

// A compressed format's uncompressed one (sRGB kept); any other as it is
agl::TextureFormat GetDecodedFormat(agl::TextureFormat format) {
    using agl::TextureFormat;
    if (!agl::IsCompressed(format)) return format;
    switch (format) {
    case TextureFormat::BC4_Unorm: return TextureFormat::R8_Unorm;
    case TextureFormat::BC4_Snorm: return TextureFormat::R8_Snorm;
    case TextureFormat::BC5_Unorm: return TextureFormat::R8_G8_Unorm;
    case TextureFormat::BC5_Snorm: return TextureFormat::R8_G8_Snorm;
    case TextureFormat::BC6_Ufloat: return TextureFormat::R16_G16_B16_A16_Float;
    case TextureFormat::BC6_Sfloat: return TextureFormat::R16_G16_B16_A16_Snorm;
    default:
        return ((static_cast<u32>(format) - static_cast<u32>(TextureFormat::FirstCompressed)) & 1u) != 0
                   ? TextureFormat::R8_G8_B8_A8_UnormSrgb
                   : TextureFormat::R8_G8_B8_A8_Unorm;
    }
}

// The temporary texture's format for a compressed one: as GetDecodedFormat, linear
agl::TextureFormat GetTemporaryFormat(agl::TextureFormat format) {
    using agl::TextureFormat;
    if (format >= TextureFormat::BC7_Unorm && format < TextureFormat::EndCompressed) return TextureFormat::R8_G8_B8_A8_Unorm;
    if (format >= TextureFormat::FirstCompressed && format <= TextureFormat::BC3_UnormSrgb) return TextureFormat::R8_G8_B8_A8_Unorm;
    switch (format) {
    case TextureFormat::BC4_Unorm: return TextureFormat::R8_Unorm;
    case TextureFormat::BC4_Snorm: return TextureFormat::R8_Snorm;
    case TextureFormat::BC5_Unorm: return TextureFormat::R8_G8_Unorm;
    case TextureFormat::BC5_Snorm: return TextureFormat::R8_G8_Snorm;
    case TextureFormat::BC6_Ufloat: return TextureFormat::R16_G16_B16_A16_Float;
    case TextureFormat::BC6_Sfloat: return TextureFormat::R16_G16_B16_A16_Snorm;
    default: return format;
    }
}

s32 FinishPolish(Resource& resource) {
    resource.data->load_flags |= ResourceData::LoadFlag_GpuTexels;
    SetFlag(resource, ResourceFlag::kReady);
    ClearFlag(resource, ResourceFlag::kHeld);
    return kDone;
}

}  // namespace

s32 PolishTexture(void* /*pOwner*/, agl::DrawHolder& holder, const StreamNotice& notice) {
    const TerrainTextureKey& key = *static_cast<const TerrainTextureKey*>(notice.texture);
    Node* node = key.node;
    const Descriptor* desc = key.desc;
    Resource& resource = *node->FindResource(desc->slot);

    if ((resource.flags & static_cast<u32>(ResourceFlag::kPosted)) == 0 || (resource.flags & static_cast<u32>(ResourceFlag::kHeld)) == 0 ||
        (resource.state >> Resource::kStateShift) != 0) {
        ClearFlag(resource, ResourceFlag::kHeld);
        return kNotReady;
    }

    ResourceData* data = resource.data;
    const u32 loadFlags = data->load_flags;
    if ((loadFlags & ResourceData::LoadFlag_Uploaded) == 0) {
        Scene& scene = *key.scene;
        if ((scene.flags & static_cast<u32>(SceneFlag::kCreated)) == 0 || scene.root == nullptr) return kNotYet;
        const Descriptor& found = *scene.FindDescriptor(desc->id);
        if ((found.load_flags & kDependencyMask) != 0) {
            if (node->GetLevel() < kViewLevels) {
                for (DrawViewEntry& view : scene.views) nn::os::AtomicRef<u32>(view.update_request).exchange(1);
            }
            ResourceTypePolisher& type = *reinterpret_cast<ResourceTypePolisher*>(found.resource_type);
            if (!type.Polish(holder, data->GetGpuTexture(), node->resources)) return kNotYet;
        }
        return FinishPolish(resource);
    }

    if ((loadFlags & ResourceData::LoadFlag_FromParent) != 0 && node->parent != nullptr) {
        Node* parent = node->parent;
        const Resource* parentResource = parent->FindResource(desc->slot);
        if (parentResource == nullptr || !parentResource->IsReady()) return kNotYet;
        if ((loadFlags & ResourceData::LoadFlag_ParentCopied) == 0) {
            agl::TexelRegion region;
            region.width = -1;   // (the game leaves the rest as the stack has it)
            PolishFromParent(parent, holder, desc, node, kFromParentMode, node->GetChildIndex(), &region, nullptr);
            PolishEdges(node, holder, desc, kEdgesNone, 1);
            data->load_flags |= ResourceData::LoadFlag_ParentCopied;
            return kNotYet;
        }
        if ((loadFlags & ResourceData::LoadFlag_ReadBack) == 0) {
            ReadBackPolished(node, desc);
            data->load_flags |= ResourceData::LoadFlag_ReadBack;
            return kDone;
        }
    }

    // A compressed texture is drawn through an uncompressed one; one whose format can change is drawn as it is
    const agl::TextureFormat format = static_cast<agl::TextureFormat>(desc->format);
    const bool isEdited = (desc->load_flags & Descriptor::Flag_Edited) != 0;
    const agl::TextureFormat sourceFormat = isEdited ? GetDecodedFormat(format) : format;
    if (GetDecodedFormat(format) == sourceFormat) {
        if ((desc->flags & kLevelCountMask) != (1u << kLevelCountShift)) agl::record::DrawTextureLevels(data->GetGpuTexture(), holder);
        return FinishPolish(resource);
    }

    const u32 size = desc->texels + desc->border * 2u;
    const u32 layersMinusOne = (desc->flags >> kLayerShift) & 7u;
    const u32 levels = (desc->flags >> kLevelCountShift) & 0xfu;
    agl::DynamicTextureDesc tempDesc;
    tempDesc.pName = "tera::temp_for_compressed_in_polish";
    tempDesc.format = isEdited ? GetDecodedFormat(format) : GetTemporaryFormat(format);
    tempDesc.type = layersMinusOne != 0 ? 4u : 1u;
    tempDesc.width = size;
    tempDesc.height = size;
    tempDesc.depth = layersMinusOne + 1;
    tempDesc.mipLevels = levels;
    agl::DynamicTexture* pTemp = &agl::record::AllocateTexture(holder, tempDesc, engine::TexturePlace::TerrainPolish);

    agl::TexelRegion region;
    region.width = desc->texels + desc->border * 2;
    region.height = region.width;
    region.depth = static_cast<s32>(((desc->flags >> kLayerShift) & 7u) + 1);
    agl::WriteTexels(*pTemp, region, resource.data->height_texels, agl::TexelPath_Direct);
    if (levels != 1) agl::record::DrawTextureLevels(*pTemp, holder);

    constexpr u32 kOrder = nn::gfx::BarrierBit_OrderPrimitives | nn::gfx::BarrierBit_OrderFragments |
                           nn::gfx::BarrierBit_OrderIndirectData | nn::gfx::BarrierBit_InvalidateTexture |
                           nn::gfx::BarrierBit_InvalidateZcull;
    const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
    nn::gfx::CommandBuffer(holder.pCommands).Barrier(takesL2 ? kOrder | nn::gfx::BarrierBit_InvalidateL2Cache : kOrder);

    agl::record::CompressCommonLevels(*pTemp, holder, resource.data->GetGpuTexture());
    agl::record::FreeTexture(pTemp);
    return FinishPolish(resource);
}

}  // namespace tera
