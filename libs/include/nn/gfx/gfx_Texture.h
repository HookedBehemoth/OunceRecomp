#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_ResourceBackend.h"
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
};

/// An NVN texture builder given the info (gfx_texture_builder_set_info): the defaults, the size, the levels, the samples
/// when more than one, the target, the format, a linear texture's stride, the flags, and the packaged layout when the info
/// has one (its device is set before)
GUEST_REPLACE(gfx_texture_builder_set_info) void SetUpTextureBuilder(NvnTextureBuilderObject* pBuilder, const TextureInfoData& info);
/// The memory a texture of the info takes and its alignment (gfx_texture_storage_size_get): a builder (zeroed) given the
/// device and the info, then asked
GUEST_REPLACE(gfx_texture_storage_size_get) void GetTextureStorageSize(u64* pSize, u64* pAlignment, const Device* pDevice,
                                                                        const TextureInfoData& info);

/// nn::gfx::Texture (TextureImpl<NVN>): the NVNtexture is at +0x10 and m_pNvnTexture points at it.
class Texture {
public:
    /// The NVN texture of the info in the pool's memory at the offset (gfx_texture_initialize): a builder (zeroed) given
    /// the device, the info (SetUpTextureBuilder) and the storage, then the texture made in the object, initialized.
    /// (The size goes only to a sparse texture's set-up, f_812c5950, which does nothing.)
    GUEST_REPLACE(gfx_texture_initialize) void Initialize(const Device* pDevice, const TextureInfoData& info,
                                                          const MemoryPool* pPool, s64 offset, u64 size);
    /// The NVN texture finalized, the object no longer initialized (texdata_finalize_texture; the device is not read)
    GUEST_REPLACE(texdata_finalize_texture) void Finalize(const Device* pDevice);
    bool IsInitialized() const { return m_State != 0; }
    NvnTextureObject* GetNvnTexture() const { return m_pNvnTexture; }

    NvnTextureTarget GetTarget() const { return GetResourceBackend().TextureGetTarget(m_pNvnTexture); }
    s32 GetWidth() const { return GetResourceBackend().TextureGetWidth(m_pNvnTexture); }
    s32 GetHeight() const { return GetResourceBackend().TextureGetHeight(m_pNvnTexture); }
    s32 GetDepth() const { return GetResourceBackend().TextureGetDepth(m_pNvnTexture); }
    nvn::Format GetFormat() const { return GetResourceBackend().TextureGetFormat(m_pNvnTexture); }
    nvn::TextureFlags GetFlags() const { return GetResourceBackend().TextureGetFlags(m_pNvnTexture); }
    u64 GetAddress() const { return GetResourceBackend().TextureGetAddress(m_pNvnTexture); }

    static void CalcSizes(const Device* pDevice, const TextureDesc& desc, u64* pSize, u64* pAlign,
                          u64* pZCullSize = nullptr, u32* pFlags = nullptr) {
        GetResourceBackend().TextureCalcSizes(pDevice, desc, pSize, pAlign, pZCullSize, pFlags);
    }
    static bool Init(NvnTextureObject* pNativeTexture, const Device* pDevice, const TextureDesc& desc, NvnMemoryPoolObject* pPool, s64 offset) {
        return GetResourceBackend().TextureInit(pNativeTexture, pDevice, desc, pPool, offset);
    }
    static void Finalize(NvnTextureObject* pNativeTexture) { GetResourceBackend().TextureFinalize(pNativeTexture); }
    static NvnTextureTarget GetTarget(const NvnTextureObject* pNativeTexture) {
        return GetResourceBackend().TextureGetTarget(pNativeTexture);
    }
    static s32 GetWidth(const NvnTextureObject* pNativeTexture) { return GetResourceBackend().TextureGetWidth(pNativeTexture); }
    static s32 GetHeight(const NvnTextureObject* pNativeTexture) { return GetResourceBackend().TextureGetHeight(pNativeTexture); }
    static s32 GetDepth(const NvnTextureObject* pNativeTexture) { return GetResourceBackend().TextureGetDepth(pNativeTexture); }
    static nvn::Format GetFormat(const NvnTextureObject* pNativeTexture) { return GetResourceBackend().TextureGetFormat(pNativeTexture); }
    static nvn::TextureFlags GetFlags(const NvnTextureObject* pNativeTexture) { return GetResourceBackend().TextureGetFlags(pNativeTexture); }
    static u64 GetAddress(const NvnTextureObject* pNativeTexture) { return GetResourceBackend().TextureGetAddress(pNativeTexture); }
    static void WriteTexels(const NvnTextureObject* pNativeTexture, const NvnTextureViewObject* pView, const CopyRegion* pRegion,
                            const void* pTexels) {
        GetResourceBackend().TextureWriteTexels(pNativeTexture, pView, pRegion, pTexels);
    }
    static void ReadTexels(const NvnTextureObject* pNativeTexture, const NvnTextureViewObject* pView, const CopyRegion* pRegion, void* pTexels) {
        GetResourceBackend().TextureReadTexels(pNativeTexture, pView, pRegion, pTexels);
    }
    static void FlushTexels(const NvnTextureObject* pNativeTexture, const NvnTextureViewObject* pView, const CopyRegion* pRegion) {
        GetResourceBackend().TextureFlushTexels(pNativeTexture, pView, pRegion);
    }
    static void InvalidateTexels(const NvnTextureObject* pNativeTexture, const NvnTextureViewObject* pView, const CopyRegion* pRegion) {
        GetResourceBackend().TextureInvalidateTexels(pNativeTexture, pView, pRegion);
    }

protected:
    u8 m_State = 0;                 // +0x00: 1 once initialized
    u8 m_Flags = 0;                 // +0x01: bit 0 cleared by Initialize
    u8 m_Reserved02[6] = {};        // +0x02
    NvnTextureObject* m_pNvnTexture = nullptr;  // +0x08: this + 0x10

    friend struct TextureLayoutAssert;
};

/// nn::gfx::TextureView (TextureViewImpl<NVN>): the texture's NVNtexture, then the NVNtextureView at +0x18 that
/// m_pNvnTextureView points at.
class TextureView {
public:
    /// The NVN view of the info's texture (gfx_texture_view_initialize): the defaults, the levels, the layers unless the
    /// dimension is 3D, the format, the channels, the depth or stencil mode and the target, each as NVN's; initialized
    GUEST_REPLACE(gfx_texture_view_initialize) void Initialize(const Device* pDevice, const TextureViewInfoData& info);
    bool IsInitialized() const { return m_State != 0; }
    const NvnTextureObject* GetNvnTexture() const { return m_pNvnTexture; }
    NvnTextureViewObject* GetNvnTextureView() const { return m_pNvnTextureView; }

    static void SetDefaults(NvnTextureViewObject* pView) { GetResourceBackend().TextureViewSetDefaults(pView); }
    static void SetTarget(NvnTextureViewObject* pView, NvnTextureTarget target) {
        GetResourceBackend().TextureViewSetTarget(pView, nn::util::ToUnderlying(target));
    }
    static void SetFormat(NvnTextureViewObject* pView, nvn::Format format) { GetResourceBackend().TextureViewSetFormat(pView, format); }
    static void SetLevels(NvnTextureViewObject* pView, s32 base, s32 count) {
        GetResourceBackend().TextureViewSetLevels(pView, base, count);
    }
    static void SetLayers(NvnTextureViewObject* pView, s32 first, s32 count) {
        GetResourceBackend().TextureViewSetLayers(pView, first, count);
    }
    static void SetSwizzle(NvnTextureViewObject* pView, NvnTextureSwizzle r, NvnTextureSwizzle g, NvnTextureSwizzle b, NvnTextureSwizzle a) {
        GetResourceBackend().TextureViewSetSwizzle(pView, nn::util::ToUnderlying(r), nn::util::ToUnderlying(g), nn::util::ToUnderlying(b),
                                                   nn::util::ToUnderlying(a));
    }
    static void SetDepthStencilMode(NvnTextureViewObject* pView, NvnTextureDepthStencilMode mode) {
        GetResourceBackend().TextureViewSetDepthStencilMode(pView, nn::util::ToUnderlying(mode));
    }
    static bool GetLevels(const NvnTextureViewObject* pView, s32* pBase, s32* pCount) {
        return GetResourceBackend().TextureViewGetLevels(pView, pBase, pCount);
    }
    static bool GetLayers(const NvnTextureViewObject* pView, s32* pFirst, s32* pCount) {
        return GetResourceBackend().TextureViewGetLayers(pView, pFirst, pCount);
    }
    static bool GetTarget(const NvnTextureViewObject* pView, NvnTextureTarget* pTarget) {
        return GetResourceBackend().TextureViewGetTarget(pView, pTarget);
    }

protected:
    u8 m_State = 0;                       // +0x00
    u8 m_Flags = 0;                       // +0x01
    u8 m_Reserved02[6] = {};              // +0x02
    const NvnTextureObject* m_pNvnTexture = nullptr;  // +0x08: the viewed Texture's NVNtexture
    NvnTextureViewObject* m_pNvnTextureView = nullptr;    // +0x10: this + 0x18

    friend struct TextureLayoutAssert;
};

/// A Texture with NVN's object in it
class TextureObject : public Texture {
public:
    NvnTextureObject* GetStorage() { return &m_Storage.object; }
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
        NvnTextureObject object;
        u8 bytes[0xc8] = {};
    } m_Storage;   // +0x10
};
static_assert(sizeof(TextureObject) == 0xd8);

/// A TextureView with NVN's object in it
class TextureViewObject : public TextureView {
public:
    NvnTextureViewObject* GetStorage() { return &m_Storage.object; }
    void SetInitialized(const NvnTextureObject* pNvnTexture) {
        m_pNvnTexture = pNvnTexture;
        m_pNvnTextureView = &m_Storage.object;
        m_Flags = static_cast<u8>(m_Flags & ~1u);
        m_State = 1;
    }
    void Finalize() {
        m_State = 0;
        m_pNvnTexture = nullptr;
        m_pNvnTextureView = nullptr;
    }

private:
    /// NVN's texture view in the game's 0x30 bytes
    union Storage {
        NvnTextureViewObject object;
        u8 bytes[0x30] = {};
    } m_Storage;   // +0x18
};
static_assert(sizeof(TextureViewObject) == 0x48);

/// nn::gfx::Sampler: known only by address or via static native-handle helpers.
class Sampler {
public:
    static bool Init(NvnSamplerObject* pNativeSampler, const Device* pDevice, const SamplerDesc& desc) {
        return GetResourceBackend().SamplerInit(pNativeSampler, pDevice, desc);
    }
    static void Finalize(NvnSamplerObject* pNativeSampler) { GetResourceBackend().SamplerFinalize(pNativeSampler); }
};

struct SamplerInfo;
class Device;

/// SamplerImpl::m_Flags
enum class SamplerFlag : u8 {
    None = 0,
    Attached = 1u << 0,   // its NVN sampler is not its own (cleared by the initialization, as MemoryPoolFlag's)
};
NN_UTIL_ENUM_FLAGS(SamplerFlag)

/// nn::gfx's sampler as the engine keeps it: a state byte, a flag byte, a pointer to its NVN sampler, which it holds in
/// itself right after
class SamplerImpl {
public:
    /// The NVN sampler of the info on the device (gfx_sampler_initialize)
    GUEST_REPLACE(gfx_sampler_initialize) void Initialize(Device* pDevice, const SamplerInfo& info);
    /// The NVN sampler finalized (gfx_sampler_finalize)
    GUEST_REPLACE(gfx_sampler_finalize) void Finalize(Device* pDevice);

private:
    static constexpr u8 State_Initialized = 1;

    u8 m_State = 0;                   // +0x00
    SamplerFlag m_Flags = SamplerFlag::None;                   // +0x01: Flag_*
    u8 m_Reserved02[6] = {};
    NvnSamplerObject* m_pNvnSampler = nullptr;   // +0x08: m_NvnSampler once initialized
    NvnSamplerObject m_NvnSampler = {};   // +0x10
};
static_assert(sizeof(SamplerImpl) == 0x50);

/// An NVN sampler builder of nn::gfx's sampler info: the defaults, then the info's filters, wraps, LODs, comparison,
/// border colour, anisotropy and reduction (gfx_sampler_builder_fill)
GUEST_REPLACE(gfx_sampler_builder_fill) void FillSamplerBuilder(NvnSamplerBuilderObject* pBuilder, const SamplerInfo& info);

/// Bindless descriptor pool & handle helpers.
inline void RegisterTexture(NvnTexturePoolObject* pTexturePool, s32 id, const NvnTextureObject* pTexture, const NvnTextureViewObject* pView) {
    GetResourceBackend().RegisterTexture(pTexturePool, id, pTexture, pView);
}
inline void RegisterSampler(NvnSamplerPoolObject* pSamplerPool, s32 id, const NvnSamplerObject* pSampler) {
    GetResourceBackend().RegisterSampler(pSamplerPool, id, pSampler);
}
inline u64 GetTextureHandle(const Device* pDevice, s32 textureId, s32 samplerId) {
    return GetResourceBackend().GetTextureHandle(pDevice, textureId, samplerId);
}
inline u64 GetImageHandle(const Device* pDevice, s32 textureId) {
    return GetResourceBackend().GetImageHandle(pDevice, textureId);
}

// ---- the game's nn::gfx (not ported) ----

class Device;

// ---- the host's texture event (the back end: games/oot/patches/assets.c) ----

/// Before a texture's object is built (an in-place file's texture is tied to its record in the host's store)
void OnTextureInitialize(const Texture* pTexture, const TextureInfoData& info);

/// texview_info_default: a texture view info's defaults (0x48 bytes; its channel mapping R, G, B, A at +8)
GUEST_CALL(texview_info_default) void SetTextureViewInfoDefault(void* pInfo);
/// texdata_finalize_view: the game's TextureView::Finalize
GUEST_CALL(texdata_finalize_view) void FinalizeTextureView(TextureView* pView, const Device* pDevice);

struct TextureLayoutAssert {
    static_assert(NN_OFFSETOF(Texture, m_Flags) == 0x01);
    static_assert(NN_OFFSETOF(Texture, m_pNvnTexture) == 0x08);
    static_assert(NN_OFFSETOF(TextureView, m_pNvnTexture) == 0x08);
    static_assert(NN_OFFSETOF(TextureView, m_pNvnTextureView) == 0x10);
};

}  // namespace nn::gfx
