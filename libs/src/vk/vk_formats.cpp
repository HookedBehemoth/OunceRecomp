// NVN texture formats (nvn::Format) as Vulkan formats. An ASTC format is the texture store's BC7 for it
// (ounce/tex/src/plan.rs astc_target; sRGB for sRGB), for a texture the game loads and one it makes alike, so copies
// between them fit texel for texel.
#include "vk_image.h"

#include <cstdio>

namespace hsd {

bool nvn_astc(nvn::Format format) { return format >= nvn::Format::RgbaAstc4x4 && format <= nvn::Format::RgbaAstc12x12Srgb; }

FormatInfo vk_format(nvn::Format format) {
    if (nvn_astc(format)) return {format >= nvn::Format::RgbaAstc4x4Srgb ? VK_FORMAT_BC7_SRGB_BLOCK : VK_FORMAT_BC7_UNORM_BLOCK, 4, 4};
    switch (format) {
    case nvn::Format::R8: return {VK_FORMAT_R8_UNORM, 1, 1};
    case nvn::Format::R8sn: return {VK_FORMAT_R8_SNORM, 1, 1};
    case nvn::Format::R8ui: return {VK_FORMAT_R8_UINT, 1, 1};
    case nvn::Format::R8i: return {VK_FORMAT_R8_SINT, 1, 1};
    case nvn::Format::R16f: return {VK_FORMAT_R16_SFLOAT, 1, 1};
    case nvn::Format::R16: return {VK_FORMAT_R16_UNORM, 1, 1};
    case nvn::Format::R16sn: return {VK_FORMAT_R16_SNORM, 1, 1};
    case nvn::Format::R16ui: return {VK_FORMAT_R16_UINT, 1, 1};
    case nvn::Format::R16i: return {VK_FORMAT_R16_SINT, 1, 1};
    case nvn::Format::R32f: return {VK_FORMAT_R32_SFLOAT, 1, 1};
    case nvn::Format::R32ui: return {VK_FORMAT_R32_UINT, 1, 1};
    case nvn::Format::R32i: return {VK_FORMAT_R32_SINT, 1, 1};
    case nvn::Format::Rg8: return {VK_FORMAT_R8G8_UNORM, 1, 1};
    case nvn::Format::Rg8sn: return {VK_FORMAT_R8G8_SNORM, 1, 1};
    case nvn::Format::Rg8ui: return {VK_FORMAT_R8G8_UINT, 1, 1};
    case nvn::Format::Rg8i: return {VK_FORMAT_R8G8_SINT, 1, 1};
    case nvn::Format::Rg16f: return {VK_FORMAT_R16G16_SFLOAT, 1, 1};
    case nvn::Format::Rg16: return {VK_FORMAT_R16G16_UNORM, 1, 1};
    case nvn::Format::Rg16sn: return {VK_FORMAT_R16G16_SNORM, 1, 1};
    case nvn::Format::Rg16ui: return {VK_FORMAT_R16G16_UINT, 1, 1};
    case nvn::Format::Rg16i: return {VK_FORMAT_R16G16_SINT, 1, 1};
    case nvn::Format::Rg32f: return {VK_FORMAT_R32G32_SFLOAT, 1, 1};
    case nvn::Format::Rg32ui: return {VK_FORMAT_R32G32_UINT, 1, 1};
    case nvn::Format::Rg32i: return {VK_FORMAT_R32G32_SINT, 1, 1};
    case nvn::Format::Rgb32f: return {VK_FORMAT_R32G32B32_SFLOAT, 1, 1};
    case nvn::Format::Rgbx8: return {VK_FORMAT_R8G8B8A8_UNORM, 1, 1};
    case nvn::Format::Rgbx8sn: return {VK_FORMAT_R8G8B8A8_SNORM, 1, 1};
    case nvn::Format::Rgbx8ui: return {VK_FORMAT_R8G8B8A8_UINT, 1, 1};
    case nvn::Format::Rgbx8i: return {VK_FORMAT_R8G8B8A8_SINT, 1, 1};
    case nvn::Format::Rgba16f: return {VK_FORMAT_R16G16B16A16_SFLOAT, 1, 1};
    case nvn::Format::Rgbx16f: return {VK_FORMAT_R16G16B16A16_SFLOAT, 1, 1};
    case nvn::Format::Rgbx16: return {VK_FORMAT_R16G16B16A16_UNORM, 1, 1};
    case nvn::Format::Rgbx16sn: return {VK_FORMAT_R16G16B16A16_SNORM, 1, 1};
    case nvn::Format::Rgbx16ui: return {VK_FORMAT_R16G16B16A16_UINT, 1, 1};
    case nvn::Format::Rgbx16i: return {VK_FORMAT_R16G16B16A16_SINT, 1, 1};
    case nvn::Format::Rgbx32f: return {VK_FORMAT_R32G32B32A32_SFLOAT, 1, 1};
    case nvn::Format::Rgbx32ui: return {VK_FORMAT_R32G32B32A32_UINT, 1, 1};
    case nvn::Format::Rgbx32i: return {VK_FORMAT_R32G32B32A32_SINT, 1, 1};
    case nvn::Format::Rgb8: return {VK_FORMAT_R8G8B8_UNORM, 1, 1};
    case nvn::Format::Rgb8sn: return {VK_FORMAT_R8G8B8_SNORM, 1, 1};
    case nvn::Format::Rgb8ui: return {VK_FORMAT_R8G8B8_UINT, 1, 1};
    case nvn::Format::Rgb8i: return {VK_FORMAT_R8G8B8_SINT, 1, 1};
    case nvn::Format::Rgba8: return {VK_FORMAT_R8G8B8A8_UNORM, 1, 1};
    case nvn::Format::Rgba8sn: return {VK_FORMAT_R8G8B8A8_SNORM, 1, 1};
    case nvn::Format::Rgba8ui: return {VK_FORMAT_R8G8B8A8_UINT, 1, 1};
    case nvn::Format::Rgba8i: return {VK_FORMAT_R8G8B8A8_SINT, 1, 1};
    case nvn::Format::Rgbx8Srgb: return {VK_FORMAT_R8G8B8A8_SRGB, 1, 1};
    case nvn::Format::Rgba8Srgb: return {VK_FORMAT_R8G8B8A8_SRGB, 1, 1};
    case nvn::Format::Rgb5: return {VK_FORMAT_B5G5R5A1_UNORM_PACK16, 1, 1};
    case nvn::Format::Rgba16: return {VK_FORMAT_R16G16B16A16_UNORM, 1, 1};
    case nvn::Format::Rgba16sn: return {VK_FORMAT_R16G16B16A16_SNORM, 1, 1};
    case nvn::Format::Rgba16ui: return {VK_FORMAT_R16G16B16A16_UINT, 1, 1};
    case nvn::Format::Rgba16i: return {VK_FORMAT_R16G16B16A16_SINT, 1, 1};
    case nvn::Format::Rgba32f: return {VK_FORMAT_R32G32B32A32_SFLOAT, 1, 1};
    case nvn::Format::Rgba32ui: return {VK_FORMAT_R32G32B32A32_UINT, 1, 1};
    case nvn::Format::Rgba32i: return {VK_FORMAT_R32G32B32A32_SINT, 1, 1};
    case nvn::Format::Stencil8: return {VK_FORMAT_S8_UINT, 1, 1};
    case nvn::Format::Depth16: return {VK_FORMAT_D16_UNORM, 1, 1};
    case nvn::Format::Depth24: return {VK_FORMAT_X8_D24_UNORM_PACK32, 1, 1};
    case nvn::Format::Depth32f: return {VK_FORMAT_D32_SFLOAT, 1, 1};
    case nvn::Format::Depth24Stencil8: return {VK_FORMAT_D24_UNORM_S8_UINT, 1, 1};
    case nvn::Format::Depth32fStencil8: return {VK_FORMAT_D32_SFLOAT_S8_UINT, 1, 1};
    case nvn::Format::Rgba4: return {VK_FORMAT_A4B4G4R4_UNORM_PACK16, 1, 1};
    case nvn::Format::Rgb5a1: return {VK_FORMAT_A1R5G5B5_UNORM_PACK16, 1, 1};
    case nvn::Format::Rgb565: return {VK_FORMAT_B5G6R5_UNORM_PACK16, 1, 1};
    case nvn::Format::Bgr565: return {VK_FORMAT_R5G6B5_UNORM_PACK16, 1, 1};
    case nvn::Format::Rgb10a2: return {VK_FORMAT_A2B10G10R10_UNORM_PACK32, 1, 1};
    case nvn::Format::Rgb10a2ui: return {VK_FORMAT_A2B10G10R10_UINT_PACK32, 1, 1};
    case nvn::Format::R11g11b10f: return {VK_FORMAT_B10G11R11_UFLOAT_PACK32, 1, 1};
    case nvn::Format::Rgb9e5f: return {VK_FORMAT_E5B9G9R9_UFLOAT_PACK32, 1, 1};
    case nvn::Format::RgbaDxt1: return {VK_FORMAT_BC1_RGBA_UNORM_BLOCK, 1, 1};
    case nvn::Format::RgbaDxt1Srgb: return {VK_FORMAT_BC1_RGBA_SRGB_BLOCK, 1, 1};
    case nvn::Format::RgbaDxt3: return {VK_FORMAT_BC2_UNORM_BLOCK, 1, 1};
    case nvn::Format::RgbaDxt3Srgb: return {VK_FORMAT_BC2_SRGB_BLOCK, 1, 1};
    case nvn::Format::RgbaDxt5: return {VK_FORMAT_BC3_UNORM_BLOCK, 1, 1};
    case nvn::Format::RgbaDxt5Srgb: return {VK_FORMAT_BC3_SRGB_BLOCK, 1, 1};
    case nvn::Format::Rgtc1Unorm: return {VK_FORMAT_BC4_UNORM_BLOCK, 1, 1};
    case nvn::Format::Rgtc1Snorm: return {VK_FORMAT_BC4_SNORM_BLOCK, 1, 1};
    case nvn::Format::Rgtc2Unorm: return {VK_FORMAT_BC5_UNORM_BLOCK, 1, 1};
    case nvn::Format::Rgtc2Snorm: return {VK_FORMAT_BC5_SNORM_BLOCK, 1, 1};
    case nvn::Format::BptcUnorm: return {VK_FORMAT_BC7_UNORM_BLOCK, 1, 1};
    case nvn::Format::BptcUnormSrgb: return {VK_FORMAT_BC7_SRGB_BLOCK, 1, 1};
    case nvn::Format::BptcSfloat: return {VK_FORMAT_BC6H_SFLOAT_BLOCK, 1, 1};
    case nvn::Format::BptcUfloat: return {VK_FORMAT_BC6H_UFLOAT_BLOCK, 1, 1};
    case nvn::Format::Bgrx8: return {VK_FORMAT_B8G8R8A8_UNORM, 1, 1};
    case nvn::Format::Bgrx8Srgb: return {VK_FORMAT_B8G8R8A8_SRGB, 1, 1};
    default: return {VK_FORMAT_UNDEFINED, 1, 1};
    }
}

bool is_depth_format(VkFormat f) {
    return f == VK_FORMAT_D16_UNORM || f == VK_FORMAT_D32_SFLOAT || f == VK_FORMAT_D32_SFLOAT_S8_UINT ||
           f == VK_FORMAT_D24_UNORM_S8_UINT || f == VK_FORMAT_X8_D24_UNORM_PACK32 || f == VK_FORMAT_S8_UINT;
}
bool has_stencil(VkFormat f) {
    return f == VK_FORMAT_D32_SFLOAT_S8_UINT || f == VK_FORMAT_D24_UNORM_S8_UINT || f == VK_FORMAT_S8_UINT;
}

// Bytes per block and block size of an NVN format's image: the texture code's table; ASTC's image is BC7
int nvn_block_size(nvn::Format format, int* bw, int* bh) {
    const vk::FormatBlock block = vk::GetFormatBlock((nvn::Format)format);
    int w = block.width, h = block.height, bpb = block.bytes;
    if (nvn_astc(format)) bpb = 16, w = h = 4;
    if (bw) *bw = w;
    if (bh) *bh = h;
    return bpb;
}

/// A core format's name without VK_FORMAT_ (logs, the display-list viewer's names); an extension's: its number
const char* format_name(VkFormat f) {
    static const char* const names[] = {
    "UNDEFINED", "R4G4_UNORM_PACK8", "R4G4B4A4_UNORM_PACK16", "B4G4R4A4_UNORM_PACK16", "R5G6B5_UNORM_PACK16",
    "B5G6R5_UNORM_PACK16", "R5G5B5A1_UNORM_PACK16", "B5G5R5A1_UNORM_PACK16", "A1R5G5B5_UNORM_PACK16", "R8_UNORM",
    "R8_SNORM", "R8_USCALED", "R8_SSCALED", "R8_UINT", "R8_SINT", "R8_SRGB", "R8G8_UNORM", "R8G8_SNORM",
    "R8G8_USCALED", "R8G8_SSCALED", "R8G8_UINT", "R8G8_SINT", "R8G8_SRGB", "R8G8B8_UNORM", "R8G8B8_SNORM",
    "R8G8B8_USCALED", "R8G8B8_SSCALED", "R8G8B8_UINT", "R8G8B8_SINT", "R8G8B8_SRGB", "B8G8R8_UNORM", "B8G8R8_SNORM",
    "B8G8R8_USCALED", "B8G8R8_SSCALED", "B8G8R8_UINT", "B8G8R8_SINT", "B8G8R8_SRGB", "R8G8B8A8_UNORM",
    "R8G8B8A8_SNORM", "R8G8B8A8_USCALED", "R8G8B8A8_SSCALED", "R8G8B8A8_UINT", "R8G8B8A8_SINT", "R8G8B8A8_SRGB",
    "B8G8R8A8_UNORM", "B8G8R8A8_SNORM", "B8G8R8A8_USCALED", "B8G8R8A8_SSCALED", "B8G8R8A8_UINT", "B8G8R8A8_SINT",
    "B8G8R8A8_SRGB", "A8B8G8R8_UNORM_PACK32", "A8B8G8R8_SNORM_PACK32", "A8B8G8R8_USCALED_PACK32",
    "A8B8G8R8_SSCALED_PACK32", "A8B8G8R8_UINT_PACK32", "A8B8G8R8_SINT_PACK32", "A8B8G8R8_SRGB_PACK32",
    "A2R10G10B10_UNORM_PACK32", "A2R10G10B10_SNORM_PACK32", "A2R10G10B10_USCALED_PACK32",
    "A2R10G10B10_SSCALED_PACK32", "A2R10G10B10_UINT_PACK32", "A2R10G10B10_SINT_PACK32", "A2B10G10R10_UNORM_PACK32",
    "A2B10G10R10_SNORM_PACK32", "A2B10G10R10_USCALED_PACK32", "A2B10G10R10_SSCALED_PACK32", "A2B10G10R10_UINT_PACK32",
    "A2B10G10R10_SINT_PACK32", "R16_UNORM", "R16_SNORM", "R16_USCALED", "R16_SSCALED", "R16_UINT", "R16_SINT",
    "R16_SFLOAT", "R16G16_UNORM", "R16G16_SNORM", "R16G16_USCALED", "R16G16_SSCALED", "R16G16_UINT", "R16G16_SINT",
    "R16G16_SFLOAT", "R16G16B16_UNORM", "R16G16B16_SNORM", "R16G16B16_USCALED", "R16G16B16_SSCALED", "R16G16B16_UINT",
    "R16G16B16_SINT", "R16G16B16_SFLOAT", "R16G16B16A16_UNORM", "R16G16B16A16_SNORM", "R16G16B16A16_USCALED",
    "R16G16B16A16_SSCALED", "R16G16B16A16_UINT", "R16G16B16A16_SINT", "R16G16B16A16_SFLOAT", "R32_UINT", "R32_SINT",
    "R32_SFLOAT", "R32G32_UINT", "R32G32_SINT", "R32G32_SFLOAT", "R32G32B32_UINT", "R32G32B32_SINT",
    "R32G32B32_SFLOAT", "R32G32B32A32_UINT", "R32G32B32A32_SINT", "R32G32B32A32_SFLOAT", "R64_UINT", "R64_SINT",
    "R64_SFLOAT", "R64G64_UINT", "R64G64_SINT", "R64G64_SFLOAT", "R64G64B64_UINT", "R64G64B64_SINT",
    "R64G64B64_SFLOAT", "R64G64B64A64_UINT", "R64G64B64A64_SINT", "R64G64B64A64_SFLOAT", "B10G11R11_UFLOAT_PACK32",
    "E5B9G9R9_UFLOAT_PACK32", "D16_UNORM", "X8_D24_UNORM_PACK32", "D32_SFLOAT", "S8_UINT", "D16_UNORM_S8_UINT",
    "D24_UNORM_S8_UINT", "D32_SFLOAT_S8_UINT", "BC1_RGB_UNORM_BLOCK", "BC1_RGB_SRGB_BLOCK", "BC1_RGBA_UNORM_BLOCK",
    "BC1_RGBA_SRGB_BLOCK", "BC2_UNORM_BLOCK", "BC2_SRGB_BLOCK", "BC3_UNORM_BLOCK", "BC3_SRGB_BLOCK",
    "BC4_UNORM_BLOCK", "BC4_SNORM_BLOCK", "BC5_UNORM_BLOCK", "BC5_SNORM_BLOCK", "BC6H_UFLOAT_BLOCK",
    "BC6H_SFLOAT_BLOCK", "BC7_UNORM_BLOCK", "BC7_SRGB_BLOCK", "ETC2_R8G8B8_UNORM_BLOCK", "ETC2_R8G8B8_SRGB_BLOCK",
    "ETC2_R8G8B8A1_UNORM_BLOCK", "ETC2_R8G8B8A1_SRGB_BLOCK", "ETC2_R8G8B8A8_UNORM_BLOCK", "ETC2_R8G8B8A8_SRGB_BLOCK",
    "EAC_R11_UNORM_BLOCK", "EAC_R11_SNORM_BLOCK", "EAC_R11G11_UNORM_BLOCK", "EAC_R11G11_SNORM_BLOCK",
    "ASTC_4x4_UNORM_BLOCK", "ASTC_4x4_SRGB_BLOCK", "ASTC_5x4_UNORM_BLOCK", "ASTC_5x4_SRGB_BLOCK",
    "ASTC_5x5_UNORM_BLOCK", "ASTC_5x5_SRGB_BLOCK", "ASTC_6x5_UNORM_BLOCK", "ASTC_6x5_SRGB_BLOCK",
    "ASTC_6x6_UNORM_BLOCK", "ASTC_6x6_SRGB_BLOCK", "ASTC_8x5_UNORM_BLOCK", "ASTC_8x5_SRGB_BLOCK",
    "ASTC_8x6_UNORM_BLOCK", "ASTC_8x6_SRGB_BLOCK", "ASTC_8x8_UNORM_BLOCK", "ASTC_8x8_SRGB_BLOCK",
    "ASTC_10x5_UNORM_BLOCK", "ASTC_10x5_SRGB_BLOCK", "ASTC_10x6_UNORM_BLOCK", "ASTC_10x6_SRGB_BLOCK",
    "ASTC_10x8_UNORM_BLOCK", "ASTC_10x8_SRGB_BLOCK", "ASTC_10x10_UNORM_BLOCK", "ASTC_10x10_SRGB_BLOCK",
    "ASTC_12x10_UNORM_BLOCK", "ASTC_12x10_SRGB_BLOCK", "ASTC_12x12_UNORM_BLOCK", "ASTC_12x12_SRGB_BLOCK",
    };
    static thread_local char other[24];
    if ((uint32_t)f < sizeof names / sizeof *names) return names[f];
    std::snprintf(other, sizeof other, "format %u", (unsigned)f);
    return other;
}

} // namespace hsd
