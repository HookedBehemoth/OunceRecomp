#include "nn/os/os_Atomic.h"
#include "nn/util/util_MinMax.h"
#include "tera/tera_TileUpload.h"
#include "nn/util/util_BitUtil.h"

#include <algorithm>
#include <bit>
#include <iterator>

namespace tera {

TextureSlots* TextureSlots::s_pInstance = nullptr;
TextureSizeHook* TextureSizeHook::s_pInstance = nullptr;

namespace {

constexpr u32 kLevelCountShift = 8;   // Descriptor::flags
constexpr u32 kLayerCountShift = 12;
constexpr u32 kNoAlign = 4;
constexpr u32 kMinAlign = 8;
constexpr u32 kPageSize = 0x1000;
constexpr u32 kLevelCountMask = 0xf;
constexpr u32 kLayerCountMask = 0x7;

// The driver's number of each format
constexpr u16 kNvnFormats[kTextureFormatCount] = {
    0x00, 0x01, 0x03, 0x02, 0x04, 0x06, 0x08, 0x07, 0x09, 0x05, 0x0d, 0x0f,
    0x0e, 0x10, 0x3c, 0x98, 0x39, 0x3b, 0x0b, 0x0c, 0x0a, 0x12, 0x14, 0x13,
    0x15, 0x11, 0x3f, 0x40, 0x3d, 0x3e, 0x25, 0x27, 0x26, 0x28, 0x38, 0x3d,
    0x3e, 0x17, 0x18, 0x16, 0x2a, 0x2c, 0x2b, 0x2d, 0x29, 0x2f, 0x30, 0x2e,
    0x42, 0x46, 0x43, 0x47, 0x44, 0x48, 0x49, 0x4a, 0x4b, 0x4c, 0x4f, 0x50,
    0x4d, 0x4e, 0x79, 0x87, 0x7a, 0x88, 0x7b, 0x89, 0x7c, 0x8a, 0x7d, 0x8b,
    0x7e, 0x8c, 0x7f, 0x8d, 0x80, 0x8e, 0x81, 0x8f, 0x82, 0x90, 0x83, 0x91,
    0x84, 0x92, 0x85, 0x93, 0x86, 0x94, 0x32, 0x33, 0x34, 0x35, 0x36,
};

// What a channel of a texture shows
enum Channel : u8 { Zero, One, Red, Green, Blue, Alpha };

struct Swizzle {
    u8 first_format;   // up to the next row's
    u8 channels[4];
};

constexpr Swizzle kSwizzles[] = {
    {0x00, {Zero, Zero, Zero, Zero}},
    {0x01, {Red, Zero, Zero, One}},
    {0x0a, {Red, Green, Zero, One}},
    {0x0e, {Red, Green, Blue, One}},
    {0x0f, {Alpha, Blue, Green, Red}},
    {0x10, {Red, Green, Blue, Alpha}},
    {0x12, {Red, Zero, Zero, One}},
    {0x15, {Red, Green, Zero, One}},
    {0x1a, {Red, Green, Blue, One}},
    {0x1c, {Alpha, Blue, Green, Red}},
    {0x1e, {Red, Green, Blue, Alpha}},
    {0x25, {Red, Green, Zero, One}},
    {0x28, {Red, Green, Blue, Alpha}},
    {0x36, {Red, Zero, Zero, One}},
    {0x38, {Red, Green, Zero, One}},
    {0x3a, {Red, Green, Blue, Alpha}},
    {0x5a, {Red, Zero, Zero, One}},
    {0x5d, {Red, Red, Red, One}},
};

const Swizzle& GetSwizzle(u32 format) {
    const Swizzle* row = std::end(kSwizzles) - 1;
    while (row->first_format > format) row--;
    return *row;
}

u32 GetLayerCount(const Descriptor& desc) { return ((desc.flags >> kLayerCountShift) & kLayerCountMask) + 1; }
u32 GetTexelCount(const Descriptor& desc) { return desc.texels + desc.border * 2u; }

// The GPU gets plain texels of compressed formats when they were decoded for the editor.
u32 GetGpuFormat(const Descriptor& desc) {
    return (desc.load_flags & Descriptor::Flag_Edited) != 0 ? BaseFormat(desc.format) : desc.format;
}

// A texture as a descriptor describes it
void Describe(GpuTexture* out, const Descriptor& desc) {
    const u32 format = GetGpuFormat(desc);
    const u32 size = GetTexelCount(desc);
    const u32 layers = GetLayerCount(desc);
    const u32 fullLevels = static_cast<u32>(std::bit_width(nn::util::Max(size & 0xffffu, 1u)));
    const u32 wantedLevels = (desc.flags >> kLevelCountShift) & kLevelCountMask;

    out->slot = GpuTexture::kNoSlot;
    out->format = static_cast<u8>(format);
    out->full_level_count = static_cast<u8>(fullLevels);
    GpuTextureLayout& layout = out->layout;
    layout.width = static_cast<u16>(size);
    layout.height = static_cast<u16>(size);
    layout.layers = static_cast<u16>(layers);
    layout.nvn_format = kNvnFormats[format];
    layout.level_count = static_cast<u8>(nn::util::Clamp(wantedLevels, 1u, fullLevels));
    layout.kind = layers > 1 ? GpuTextureLayout::Kind_2DArray : GpuTextureLayout::Kind_2D;
    std::copy_n(GetSwizzle(format).channels, 4, layout.swizzle);
    layout.flags = (desc.load_flags & Descriptor::Flag_Unk6) != 0 ? GpuTextureLayoutFlag::Unk2 : GpuTextureLayoutFlag::None;
}

}  // namespace

void TextureSlots::Release(s32 number) {
    u32 index = static_cast<u32>(number - first_slot);
    if (index >= slot_count) index = 0;
    Slot& slot = slots[index];
    if (nn::os::AtomicRef<s32>(slot.uses).fetch_sub(1) != 1) return;

    nn::os::AtomicRef<s32>(used_count).fetch_sub(1);
    nn::os::LockMutex(&mutex);
    FreedList& list = freed[current_list < 2 ? current_list : 0];
    if (list.count < list.capacity) {
        list.items[list.count] = &slot;
        list.count++;
    }
    nn::os::UnlockMutex(&mutex);
}

void Descriptor::UpdateTextureSize() {
    TextureSizeHook* hook = TextureSizeHook::s_pInstance;
    gpu_align = kNoAlign;
    gpu_size = 0;
    if ((load_flags & (Flag_GpuTexels | Flag_CpuCopy)) != 0) {
        GpuTexture texture{};
        Describe(&texture, *this);
        texture.layout.FindMemorySize();
        gpu_align = nn::util::AlignUp<u32>(texture.layout.align, kPageSize);
        gpu_size = static_cast<u32>(texture.layout.size) + texture.layout.unk_1c;
        if (hook != nullptr) hook->ChangeGpuSize(&gpu_align, this);
        gpu_align = nn::util::AlignUp<u32>(gpu_align, kMinAlign);
        if (texture.slot != GpuTexture::kNoSlot) TextureSlots::s_pInstance->Release(texture.slot);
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

    GpuTexture texture{};
    Describe(&texture, desc);
    texture.layout.FindMemorySize();
    texture.Make(*load.gpu_memory, 0);
    const u32 size = GetTexelCount(desc);
    texture.WriteTexels({{size, size, GetLayerCount(desc)}, {}, 0}, texels);

    const bool hasOneLevel = ((desc.flags >> kLevelCountShift) & kLevelCountMask) == 1;
    if (hasOneLevel) load.data->load_flags = load.data->load_flags | ResourceLoadFlag::GpuTexels;
    load.data->load_flags = load.data->load_flags | ResourceLoadFlag::Uploaded;
    if (texture.slot != GpuTexture::kNoSlot) TextureSlots::s_pInstance->Release(texture.slot);
}

}  // namespace tera
