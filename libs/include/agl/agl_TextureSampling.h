#pragma once

#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"

// agl's samplers of textures, the images shaders write, and the views' tables of system textures

namespace agl {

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

    /// Registers again what changed (f_802a6d70)
    void Update(u32 bits) { Update(bits, false); }
    /// The same when something changed, once among the threads (texture_sampler_refresh)
    bool Refresh(bool isInTable = false);
    bool HasIds() const { return textureId != NoTexture && samplerId != NoSampler; }
    u64 GetHandle() const;

private:
    void Update(u32 bits, bool isInTable);
};
static_assert(NN_OFFSETOF(TextureSamplerData, desc) == 0xc0);
static_assert(NN_OFFSETOF(TextureSamplerData, dirty) == 0xec);
static_assert(NN_OFFSETOF(TextureSamplerData, samplerId) == 0xf2);
static_assert(sizeof(TextureSamplerData) == 0xf8);

/// A level of a texture as an image a shader writes
struct TextureImage : RegisteredTextureData {
    u32 dirty = 0;      // +0xc0
    u16 layer = 0;      // +0xc4
    u8 level = 0;       // +0xc6
    u8 unkc7 = 0;
    s32 imageId = -1;   // +0xc8
    u32 unkcc = 0;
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
