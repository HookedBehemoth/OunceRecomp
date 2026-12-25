#pragma once

#include "nn/util/util_EnumFlags.h"
#include "engine/engine_Boundary.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"

// agl's samplers of textures, the images shaders write, and the views' tables of system textures

namespace agl {

/// From a class's table to its first virtual function
inline constexpr usize kVirtualTableHeader = 0x10;

/// The sampler's id, a new one when no equal one is registered; 0xffff: none is left (sampler_desc_register)
GUEST_REPLACE(sampler_desc_register) u16 RegisterSampler(RenderManager& manager, const SamplerDesc& desc, const char* pName);
/// The same at one place of the list, when that is not used (f_80ce3570); under the manager's lock
s32 RegisterSamplerAt(RenderManager& manager, u32 index, const SamplerDesc& desc, u16 hash, const char* pName);
/// Gives up a sampler's id
GUEST_REPLACE(sampler_release) void ReleaseSampler(s16& samplerId);

/// TextureSamplerData::dirty: what of the sampler is registered again
enum class SamplerDirtyFlag : u32 {
    None = 0,
    Texture = 1u << 0,
    Wrap = 1u << 1,
    Filter = 1u << 2,
    Lod = 1u << 3,
    Compare = 1u << 4,
    BorderColor = 1u << 5,
};
NN_UTIL_ENUM_FLAGS(SamplerDirtyFlag)

/// agl::TextureSampler
struct TextureSamplerData : TextureData {
    static constexpr u32 Dirty_Texture = 1u << 0;
    static constexpr u32 Dirty_Wrap = 1u << 1;
    static constexpr u32 Dirty_Filter = 1u << 2;
    static constexpr u32 Dirty_Lod = 1u << 3;
    static constexpr u32 DirtyBits_Sampler = 0x3e;
    static constexpr u8 Flag_Swizzle = 1u << 1;
    static constexpr u8 Flag_SwizzleRegistered = 1u << 5;
    static constexpr s16 NoSampler = -1;

    SamplerDesc desc;            // +0xc0
    u8 viewSwizzle[4] = {};      // +0xe8
    u32 dirty = 0;               // +0xec
    u8 flags = 0;                // +0xf0: Flag_*
    u8 reservedf1 = 0;
    s16 samplerId = NoSampler;   // +0xf2
    u8 reservedf4[4] = {};

    /// A sampler's first state, on memory that holds nothing yet
    void InitializeState();
    /// A new sampler of the texture: its first state, then the texture shown (texture_sampler_init)
    GUEST_REPLACE(texture_sampler_init) void Initialize(const TextureData& texture);
    /// Samples the texture (texture_sampler_set)
    GUEST_REPLACE(texture_sampler_set) void Show(const TextureData& texture);
    /// A new half-float RGBA 2D texture of the size with every level down to 1x1, on a block of its own of the heap,
    /// written back from the CPU's cache and sampled (texture_sampler_create_rgba16f: the sky's lookup tables)
    GUEST_REPLACE(texture_sampler_create_rgba16f) void CreateRgba16Float(sead::Heap* pHeap, u16 width, u16 height);
    /// Samples the graphics system's black texture, when there is one (texture_sampler_show_default)
    GUEST_REPLACE(texture_sampler_show_default) void ShowDefault();
    /// Registers again what changed (f_802a6d70)
    GUEST_REPLACE(texture_sampler_update) void Update(u32 bits);
    /// The same when something changed, once among the threads
    bool Refresh() { return Refresh(dirty, *this); }
    /// The same with the word of what changed kept apart (texture_sampler_refresh)
    GUEST_REPLACE(texture_sampler_refresh) static bool Refresh(u32& dirtyWord, TextureSamplerData& sampler);
    bool HasIds() const { return textureId != NoTexture && samplerId != NoSampler; }
    nn::gfx::DescriptorHandle GetHandle() const;

    void SetWrap(u8 wrap) {
        desc.wrap[0] = wrap;
        desc.wrap[1] = wrap;
        desc.wrap[2] = wrap;
        dirty |= Dirty_Wrap;
    }
    void SetWrap(SamplerWrap wrap) { SetWrap(nn::util::ToUnderlying(wrap)); }
    /// Every component of the border colour
    void SetBorderColor(f32 value) {
        for (f32& component : desc.borderColor) component = value;
        dirty |= nn::util::ToUnderlying(SamplerDirtyFlag::BorderColor);
    }
    void SetLod(f32 min, f32 max, f32 bias) {
        desc.minLod = min;
        desc.maxLod = max;
        desc.lodBias = bias;
        dirty |= Dirty_Lod;
    }
    /// The filters set (told to the other threads)
    void SetFilterShared(u8 min, u8 mag, u8 mip) {
        desc.magFilter = mag;
        desc.minFilter = min;
        desc.mipFilter = mip;
        __atomic_fetch_or(&dirty, Dirty_Filter, __ATOMIC_RELAXED);
    }
    /// Samples with a comparison by the function (told to the other threads: the comparison's dirty bit, 4)
    void SetCompare(u8 function) {
        flags |= 1u << 2;   // (set with the comparison)
        desc.flags |= SamplerDesc::Flag_Compare;
        desc.compareFunc = function;
        __atomic_fetch_or(&dirty, 1u << 4, __ATOMIC_RELAXED);
    }
    void SetFilter(u8 min, u8 mag, u8 mip) {
        desc.minFilter = min;
        desc.magFilter = mag;
        desc.mipFilter = mip;
        dirty |= Dirty_Filter;
    }
    void SetFilter(SamplerFilter min, SamplerFilter mag, SamplerMipFilter mip) {
        SetFilter(nn::util::ToUnderlying(min), nn::util::ToUnderlying(mag), nn::util::ToUnderlying(mip));
    }
};
using TextureSampler = TextureSamplerData;
static_assert(NN_OFFSETOF(TextureSamplerData, desc) == 0xc0);
static_assert(NN_OFFSETOF(TextureSamplerData, dirty) == 0xec);
static_assert(NN_OFFSETOF(TextureSamplerData, samplerId) == 0xf2);
static_assert(sizeof(TextureSamplerData) == 0xf8);

/// A level of a texture as an image a shader writes
struct TextureImage : TextureData {
    u32 dirty = 0;      // +0xc0
    u16 layer = 0;      // +0xc4
    u8 level = 0;       // +0xc6
    u8 reservedc7 = 0;
    s32 imageId = -1;   // +0xc8
    u32 reservedcc = 0;

    static constexpr u32 Dirty_Level = 1u << 0;
    static constexpr u32 Dirty_Layer = 1u << 1;
    static constexpr u32 Dirty_Texture = 1u << 2;

    /// Writes the texture's level and layer (f_802b2020)
    GUEST_REPLACE(texture_image_show) void Show(const TextureData& texture, u32 newLevel, u32 newLayer);
};
static_assert(NN_OFFSETOF(TextureImage, imageId) == 0xc8);

/// Binds the image at the location's slots, counted from the first slot (texview_mip_chain_register)
GUEST_REPLACE(texview_mip_chain_register) bool BindImage(TextureImage& image, DrawHolder& holder, u32 location, s32 firstSlot);

/// SystemTextureTable::Slot::flags
enum class SystemTextureSlotFlag : u8 {
    None = 0,
    Fallback = 1u << 0,   // only where no other texture is
};
NN_UTIL_ENUM_FLAGS(SystemTextureSlotFlag)

/// SystemTextureTable::Table::flags
enum class SystemTextureTableFlag : u8 {
    None = 0,
    Written = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(SystemTextureTableFlag)

/// A view's system textures, and the tables of their handles the passes read
struct SystemTextureTable {
    static constexpr s32 TextureCount = 30;

    struct Slot {
        u8 reserved00[8] = {};
        SystemTextureSlotFlag flags = SystemTextureSlotFlag::None;        // +0x08: Flag_*
        s8 index = -1;       // +0x09: of the handle
        u8 reserved0a[6] = {};
    };
    struct Table {
        u32 copyCount = 0;
        u32 reserved04 = 0;
        nn::gfx::DescriptorHandle** ppCopies = nullptr;   // +0x08
        u8 currentCopy = 0;         // +0x10
        SystemTextureTableFlag flags = SystemTextureTableFlag::None;               // +0x11: Flag_*
        u8 reserved12[6] = {};
    };
    static_assert(sizeof(Slot) == 0x10);
    static_assert(sizeof(Table) == 0x18);

    u8 reserved000[0x20] = {};
    TextureSamplerData* pSamplers[TextureCount] = {};   // +0x020
    u8 reserved110[0x180 - 0x110] = {};
    Slot slots[TextureCount];                           // +0x180
    u8 reserved360[0x448 - 0x360] = {};
    u32 tableCount = 0;                                 // +0x448
    u32 reserved44c = 0;
    Table* pTables = nullptr;                           // +0x450

    GUEST_REPLACE(system_texture_table_write) void Write(u32 table);
};
static_assert(NN_OFFSETOF(SystemTextureTable, slots) == 0x180);
static_assert(NN_OFFSETOF(SystemTextureTable, pTables) == 0x450);

/// The engine's primitive textures, one fill value each (agl_primitive_texture; docs/graphics/texture-fallback.md)
enum class PrimitiveTexture : s32 {
    Black1D, Black1DArray, Black2D, Black2DArray, Black3D, BlackCube, BlackCubeArray,
    White2D, WhiteCube, WhiteCubeArray,
    Zero2D, Zero1D, Zero1DArray, Zero2DArray, Zero3D,
    Red2D, Green2D, Blue2D, Gray2D, DarkRed2D, DarkGreen2D, DarkBlue2D, MidGray2D,
    NormalMap,
    Depth32_0, Depth32_1, DepthShadow, DepthShadow_0, DepthShadowArray, DepthShadowArray_0, DepthShadowCube, DepthShadowCube_0,
    Count
};
/// The engine's primitive textures' table (agl_system_textures_create makes it), and after them the materials' system
/// textures
struct PrimitiveTextures {
    /// A material's system texture (only its view's id is read)
    struct MaterialTexture {
        u8 reserved00[0x98] = {};
        s32 viewId = -1;   // +0x98
    };
    static constexpr s32 MaterialTextureCount = 0x17;

    const void* pVirtuals = nullptr;   // +0x000: the image's
    TextureSamplerData* pTextures[static_cast<s32>(PrimitiveTexture::Count)] = {};   // +0x008
    const MaterialTexture* pMaterialTextures[MaterialTextureCount] = {};            // +0x108
    u64 reserved1c0[(0x208 - 0x1c0) / sizeof(u64)] = {};   // (cleared when made; no reader in the game)
    u8 reserved208[2] = {};
    u16 textureSize = 0;   // +0x20a: the primitive textures' width and height
    u8 reserved20c[4] = {};

    TextureSamplerData* Get(PrimitiveTexture texture) const { return pTextures[static_cast<s32>(texture)]; }
};
static_assert(NN_OFFSETOF(PrimitiveTextures, pTextures) == 0x8);
static_assert(NN_OFFSETOF(PrimitiveTextures, pMaterialTextures) == 0x108);
static_assert(NN_OFFSETOF(PrimitiveTextures, textureSize) == 0x20a);
static_assert(sizeof(PrimitiveTextures) == 0x210);
static_assert(NN_OFFSETOF(PrimitiveTextures::MaterialTexture, viewId) == 0x98);
__attribute__((weak)) extern PrimitiveTextures* s_pPrimitiveTextures;

/// One of them; null before the engine has made them
TextureSamplerData* GetPrimitiveTexture(PrimitiveTexture texture);

}  // namespace agl
