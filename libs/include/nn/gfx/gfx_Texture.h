#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_CommandList.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_NvnObject.h"
#include "nn/gfx/gfx_PoolRole.h"
#include "nn/gfx/gfx_SamplerState.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

namespace nn::gfx {

// nn::gfx's NVN texture objects as the engine keeps them (gfx_texture_initialize, gfx_texture_view_initialize in OoT):
// a state byte, a flag byte, then a pointer to the NVN object, which the gfx object holds in itself right after.
// Only that head is typed here; the NVN objects are opaque (the integration reads them through the NVN procs).

class Device;
class MemoryPool;
class Texture;

/// TextureInfoData::flags
enum class TextureInfoFlag : u8 {
    None = 0,
    PackagedLayout = 1u << 0,   // the packaged texture layout below is the texture's
    Sparse = 1u << 2,
    NvnFlag11 = 1u << 4,        // NVN's texture flag 1 << 11 (its name is not known)
};
NN_UTIL_ENUM_FLAGS(TextureInfoFlag)

/// nn::gfx::TextureInfo's data: what a texture is, as resource files and the engine describe it
struct TextureInfoData {
    /// The tile mode of a texture laid out in lines
    static constexpr u16 TileMode_Linear = 1;

    TextureInfoFlag flags;                  // +0x00: Flag_*
    u8 storageDimension;       // +0x01: 1, 2 or 3 (nn::gfx ImageStorageDimension)
    u16 tileMode;              // +0x02
    u16 swizzle;               // +0x04
    u16 mipCount;              // +0x06
    u16 sampleCount;           // +0x08
    u8 reserved0a[2];
    u32 format;                // +0x0c: ImageFormat
    u32 gpuAccessFlags;        // +0x10: nn::gfx GpuAccess
    s32 width;                 // +0x14
    s32 height;                // +0x18
    s32 depth;                 // +0x1c
    s32 arrayLength;           // +0x20
    NvnPackagedTextureLayoutObject packagedLayout;   // +0x24
};
static_assert(NN_OFFSETOF(TextureInfoData, packagedLayout) == 0x24);
static_assert(sizeof(TextureInfoData) == 0x2c);

/// nn::gfx::TextureViewInfo's data: a view of a texture's levels and layers
struct TextureViewInfoData {
    u8 dimension;              // +0x00: ImageDimension
    u8 depthStencilMode;       // +0x01: 0 depth, else stencil
    u8 reserved02[2];
    u32 format;                // +0x04: ImageFormat
    u8 channelMapping[4];      // +0x08: nn::gfx ChannelMapping of R, G, B, A
    u8 reserved0c[4];
    u16 baseLevel;             // +0x10
    u16 levelCount;            // +0x12
    u8 reserved14[0xc];
    s32 baseLayer;             // +0x20
    s32 layerCount;            // +0x24
    u8 reserved28[8];
    const Texture* pTexture;   // +0x30

    /// A 2D view of one level and one layer, its channels as they are (texview_info_default)
    static TextureViewInfoData MakeDefault();
};

/// The info as the texture's description (gfx_texture_builder_set_info): the samples when more than one, a linear texture's
/// stride, and the packaged layout when the info has one
TextureDesc MakeTextureDesc(const TextureInfoData& info);
/// The memory a texture of the info takes and its alignment (gfx_texture_storage_size_get)
GUEST_REPLACE(gfx_texture_storage_size_get) void GetTextureStorageSize(u64* pSize, u64* pAlignment, const Device* pDevice,
                                                                        const TextureInfoData& info);

/// nn::gfx::Texture (TextureImpl<NVN>): the NVNtexture is at +0x10 and m_pNvnTexture points at it.
class Texture {
public:
    /// The texture of the info in the pool's memory at the offset (gfx_texture_initialize), made in the object, initialized.
    /// (The size goes only to a sparse texture's set-up, f_812c5950, which does nothing.)
    GUEST_REPLACE(gfx_texture_initialize) void Initialize(const Device* pDevice, const TextureInfoData& info,
                                                          const MemoryPool* pPool, s64 offset, u64 size);
    /// The texture ended, the object no longer initialized (texdata_finalize_texture; the device is not read)
    GUEST_REPLACE(texdata_finalize_texture) void Finalize(const Device* pDevice);
    bool IsInitialized() const { return m_State != 0; }
    vk::Texture* GetNvnTexture() const { return m_pNvnTexture; }

    NvnTextureTarget GetTarget() const { return m_pNvnTexture->GetTarget(); }
    s32 GetWidth() const { return m_pNvnTexture->GetWidth(); }
    s32 GetHeight() const { return m_pNvnTexture->GetHeight(); }
    s32 GetDepth() const { return m_pNvnTexture->GetDepth(); }
    nvn::Format GetFormat() const { return m_pNvnTexture->GetFormat(); }
    nvn::TextureFlags GetFlags() const { return m_pNvnTexture->GetFlags(); }
    u64 GetAddress() const { return m_pNvnTexture->GetGpuAddress(); }

    /// The region's texels, tightly packed; the view (null: none) gives the level and the first layer
    static void WriteTexels(const vk::Texture* pNativeTexture, const vk::TextureView* pView, const CopyRegion* pRegion, const u8* pTexels);
    static void ReadTexels(const vk::Texture* pNativeTexture, const vk::TextureView* pView, const CopyRegion* pRegion, u8* pTexels);

protected:
    u8 m_State = 0;                 // +0x00: 1 once initialized
    u8 m_Flags = 0;                 // +0x01: bit 0 cleared by Initialize
    u8 m_Reserved02[6] = {};        // +0x02
    vk::Texture* m_pNvnTexture = nullptr;  // +0x08: this + 0x10

    friend struct TextureLayoutAssert;
};

/// nn::gfx::TextureView (TextureViewImpl<NVN>): the texture's NVNtexture, then the view at +0x18 that
/// m_pNativeView points at.
class TextureView {
public:
    /// The NVN view of the info's texture (gfx_texture_view_initialize): the defaults, the levels, the layers unless the
    /// dimension is 3D, the format, the channels, the depth or stencil mode and the target, each as NVN's; initialized
    GUEST_REPLACE(gfx_texture_view_initialize) void Initialize(const Device* pDevice, const TextureViewInfoData& info);
    /// The view no longer initialized (NVN's needs no end; texdata_finalize_view; the device is not read)
    GUEST_REPLACE(texdata_finalize_view) void Finalize(const Device* pDevice);
    bool IsInitialized() const { return m_State != 0; }
    const vk::Texture* GetNvnTexture() const { return m_pNvnTexture; }
    vk::TextureView* GetNativeView() const { return m_pNativeView; }

protected:
    u8 m_State = 0;                       // +0x00
    u8 m_Flags = 0;                       // +0x01
    u8 m_Reserved02[6] = {};              // +0x02
    const vk::Texture* m_pNvnTexture = nullptr;  // +0x08: the viewed Texture's NVNtexture
    vk::TextureView* m_pNativeView = nullptr;    // +0x10: this + 0x18

    friend struct TextureLayoutAssert;
};

/// A Texture with NVN's object in it
class TextureObject : public Texture {
public:
    vk::Texture* GetStorage() { return &m_Storage.object; }
    void SetInitialized() {
        m_pNvnTexture = &m_Storage.object;
        m_Flags = static_cast<u8>(m_Flags & ~1u);
        m_State = 1;
    }
    void SetFinalized() {
        m_pNvnTexture = nullptr;
        m_State = 0;
    }

private:
    /// NVN's texture in the game's 0xc8 bytes
    union Storage {
        vk::Texture object;
        u8 bytes[0xc8] = {};
    } m_Storage;   // +0x10
};
static_assert(sizeof(TextureObject) == 0xd8);

/// A TextureView with the view in it
class TextureViewObject : public TextureView {
public:
    vk::TextureView* GetStorage() { return &m_Storage.object; }
    void SetInitialized(const vk::Texture* pNvnTexture) {
        m_pNvnTexture = pNvnTexture;
        m_pNativeView = &m_Storage.object;
        m_Flags = static_cast<u8>(m_Flags & ~1u);
        m_State = 1;
    }
    /// The caller's own pointer, which nothing here reads (nn::gfx's user pointer)
    void* GetUserPtr() const { return m_pUserPtr; }
    void SetUserPtr(void* pUserPtr) { m_pUserPtr = pUserPtr; }

private:
    /// The view in the game's 0x28 bytes
    union Storage {
        vk::TextureView object;
        u8 bytes[0x28] = {};
    } m_Storage;                    // +0x18
    void* m_pUserPtr = nullptr;     // +0x40
};
static_assert(sizeof(TextureViewObject) == 0x48);

struct SamplerInfo;
class Device;

/// SamplerImpl::m_Flags
enum class SamplerFlag : u8 {
    None = 0,
    Attached = 1u << 0,   // its sampler is not its own (cleared by the initialization, as MemoryPoolFlag's)
};
NN_UTIL_ENUM_FLAGS(SamplerFlag)

/// nn::gfx's sampler as the engine keeps it: a state byte, a flag byte, a pointer to the sampler, which it holds in itself
/// right after. Game code hands the pointer on (to agl::SamplerDesc::SetFromSampler)
class SamplerImpl {
public:
    /// The sampler of the info (gfx_sampler_initialize)
    GUEST_REPLACE(gfx_sampler_initialize) void Initialize(Device* pDevice, const SamplerInfo& info);
    /// No sampler any more (gfx_sampler_finalize)
    GUEST_REPLACE(gfx_sampler_finalize) void Finalize(Device* pDevice);

private:
    static constexpr u8 State_Initialized = 1;

    u8 m_State = 0;                   // +0x00
    SamplerFlag m_Flags = SamplerFlag::None;                   // +0x01: Flag_*
    u8 m_Reserved02[6] = {};
    SamplerState* m_pSampler = nullptr;   // +0x08: m_Sampler's once initialized
    SamplerStorage m_Sampler;             // +0x10
};
static_assert(sizeof(SamplerImpl) == 0x50);

/// The descriptors: from now on a handle with the id is this texture (through the view, or whole), or this sampler, which is
/// copied. The caller orders two registrations of one id (agl: the device's texturePoolMutex, samplerPoolMutex)
void RegisterTexture(s32 id, const vk::Texture* pTexture, const vk::TextureView* pView);
void RegisterSampler(s32 id, const SamplerState& sampler);
/// The number shaders take for a texture with a sampler, and for an image: the ids (none for texture 0)
constexpr DescriptorHandle GetTextureHandle(s32 textureId, s32 samplerId) {
    return static_cast<DescriptorHandle>(textureId != 0 ? static_cast<u64>(textureId) | static_cast<u64>(samplerId) << 20 : 0);
}
constexpr DescriptorHandle GetImageHandle(s32 textureId) { return static_cast<DescriptorHandle>(textureId); }

// ---- the game's nn::gfx (not ported) ----

class Device;

struct TextureLayoutAssert {
    static_assert(NN_OFFSETOF(Texture, m_Flags) == 0x01);
    static_assert(NN_OFFSETOF(Texture, m_pNvnTexture) == 0x08);
    static_assert(NN_OFFSETOF(TextureView, m_pNvnTexture) == 0x08);
    static_assert(NN_OFFSETOF(TextureView, m_pNativeView) == 0x10);
};

}  // namespace nn::gfx
