#pragma once

#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"

// agl's samplers of textures, the images shaders write, and the views' tables of system textures

namespace agl {

/// From a class's table to its first virtual function
inline constexpr usize kVirtualTableHeader = 0x10;

/// The sampler's id, a new one when no equal one is registered; -1: none is left (sampler_desc_register)
s32 RegisterSampler(RenderManager& manager, const SamplerDesc& desc, const char* pName);
/// The same at one place of the list, when that is not used (f_80ce3570); under the manager's lock
s32 RegisterSamplerAt(RenderManager& manager, u32 index, const SamplerDesc& desc, u16 hash, const char* pName);
/// Gives up a sampler's id (f_802a6cc0)
void ReleaseSampler(s16& samplerId);

/// agl::TextureSampler
struct TextureSamplerData : RegisteredTextureData {
    static constexpr u32 Dirty_Texture = 1u << 0;
    static constexpr u32 DirtyBits_Sampler = 0x3e;
    static constexpr u8 Flag_Swizzle = 1u << 1;
    static constexpr u8 Flag_SwizzleRegistered = 1u << 5;
    static constexpr s16 NoSampler = -1;

    SamplerDesc desc;            // +0xc0
    u8 viewSwizzle[4] = {};      // +0xe8
    u32 dirty = 0;               // +0xec
    u8 flags = 0;                // +0xf0: Flag_*
    u8 unkf1 = 0;
    s16 samplerId = NoSampler;   // +0xf2
    u8 unkf4[4] = {};

    /// A sampler's first state, on memory that holds nothing yet
    void InitializeState();
    /// Samples the texture (texture_sampler_set)
    void Show(const RegisteredTextureData& texture);
    /// Samples the graphics system's black texture, when there is one (texture_sampler_show_default)
    void ShowDefault();
    /// Registers again what changed (f_802a6d70)
    void Update(u32 bits);
    /// The same when something changed, once among the threads (texture_sampler_refresh)
    bool Refresh();
    bool HasIds() const { return textureId != NoTexture && samplerId != NoSampler; }
    u64 GetHandle() const;
};
static_assert(NN_OFFSETOF(TextureSamplerData, desc) == 0xc0);
static_assert(NN_OFFSETOF(TextureSamplerData, dirty) == 0xec);
static_assert(NN_OFFSETOF(TextureSamplerData, samplerId) == 0xf2);
static_assert(sizeof(TextureSamplerData) == 0xf8);

/// agl::RenderTarget, its texture typed
struct TargetData {
    static constexpr u32 Dirty_Level = 1u << 0;
    static constexpr u32 Dirty_Layer = 1u << 1;
    static constexpr u32 Dirty_Texture = 1u << 2;
    static constexpr u32 Dirty_Zcull = 1u << 3;
    static constexpr u8 Flag_Multisample = 1u << 0;

    /// On memory that holds nothing yet; pVirtuals: the class's
    void Initialize(const void* pNewVirtuals, u32 newLevel, u32 newLayer);
    /// Draws into the texture's level and layer
    void Show(const RegisteredTextureData& newTexture, u32 newLevel, u32 newLayer);
    /// What the target's class keeps of the texture, after it has changed
    void TellTextureChanged();
    /// A depth target's memory for what the GPU skips
    void SetZcullMemory(const GPUMemAddress& newMemory);

    const void* pVirtuals = nullptr;
    RegisteredTextureData texture;   // +0x08
    u8 view[0x10] = {};              // +0xc8
    u32 dirty = 0;                   // +0xd8
    u16 layer = 0;                   // +0xdc
    u8 level = 0;                    // +0xde
    u8 flags = 0;                    // +0xdf: Flag_*, of a color target
    u32 zcullSize = 0;               // +0xe0: of a depth target
    u32 zcullAlignment = 0;          // +0xe4
    GPUMemAddress zcullMemory{};     // +0xe8
};
static_assert(NN_OFFSETOF(TargetData, texture) == 0x08);
static_assert(NN_OFFSETOF(TargetData, dirty) == 0xd8);
static_assert(NN_OFFSETOF(TargetData, zcullSize) == 0xe0);
static_assert(sizeof(TargetData) == 0x108);

/// A level of a texture as an image a shader writes
struct TextureImage : RegisteredTextureData {
    u32 dirty = 0;      // +0xc0
    u16 layer = 0;      // +0xc4
    u8 level = 0;       // +0xc6
    u8 unkc7 = 0;
    s32 imageId = -1;   // +0xc8
    u32 unkcc = 0;

    static constexpr u32 Dirty_Level = 1u << 0;
    static constexpr u32 Dirty_Layer = 1u << 1;
    static constexpr u32 Dirty_Texture = 1u << 2;

    /// Writes the texture's level and layer (f_802b2020)
    void Show(const RegisteredTextureData& texture, u32 newLevel, u32 newLayer);
};
static_assert(NN_OFFSETOF(TextureImage, imageId) == 0xc8);

/// Binds the image at the location's slots, counted from the first slot (texview_mip_chain_register)
bool BindImage(DrawHolder& holder, TextureImage& image, u32 location, s32 firstSlot);

/// A view's system textures, and the tables of their handles the passes read
struct SystemTextureTable {
    static constexpr s32 TextureCount = 30;

    struct Slot {
        u8 unk00[8] = {};
        u8 flags = 0;        // +0x08: Flag_*
        s8 index = -1;       // +0x09: of the handle
        u8 unk0a[6] = {};
        static constexpr u8 Flag_Fallback = 1u << 0;   // only where no other texture is
    };
    struct Table {
        u32 copyCount = 0;
        u32 unk04 = 0;
        u64** ppCopies = nullptr;   // +0x08
        u8 currentCopy = 0;         // +0x10
        u8 flags = 0;               // +0x11: Flag_*
        u8 unk12[6] = {};
        static constexpr u8 Flag_Written = 1u << 0;
    };
    static_assert(sizeof(Slot) == 0x10);
    static_assert(sizeof(Table) == 0x18);

    u8 unk000[0x20] = {};
    TextureSamplerData* pSamplers[TextureCount] = {};   // +0x020
    u8 unk110[0x180 - 0x110] = {};
    Slot slots[TextureCount];                           // +0x180
    u8 unk360[0x448 - 0x360] = {};
    u32 tableCount = 0;                                 // +0x448
    u32 unk44c = 0;
    Table* pTables = nullptr;                           // +0x450

    void Write(u32 table);
};
static_assert(NN_OFFSETOF(SystemTextureTable, slots) == 0x180);
static_assert(NN_OFFSETOF(SystemTextureTable, pTables) == 0x450);

}  // namespace agl
