#include "vk_Texture.h"

#include <atomic>

#include "gpu_object_api.h"
#include "host/host_Log.h"
#include "nn/gfx/gfx_Enum.h"
#include "rx_nvn.h"
#include "vk_MemoryPool.h"

namespace vk {

/// (the renderer reads the object as an nvn_tex)
struct TextureLayoutAssert {
    static_assert(sizeof(nvn_tex) == sizeof(Texture));
    static_assert(NN_OFFSETOF(Texture, m_Magic) == NN_OFFSETOF(nvn_tex, magic));
    static_assert(NN_OFFSETOF(Texture, m_Target) == NN_OFFSETOF(nvn_tex, d.target));
    static_assert(NN_OFFSETOF(Texture, m_Format) == NN_OFFSETOF(nvn_tex, d.format));
    static_assert(NN_OFFSETOF(Texture, m_Flags) == NN_OFFSETOF(nvn_tex, d.flags));
    static_assert(NN_OFFSETOF(Texture, m_Samples) == NN_OFFSETOF(nvn_tex, d.samples));
    static_assert(NN_OFFSETOF(Texture, m_Width) == NN_OFFSETOF(nvn_tex, d.width));
    static_assert(NN_OFFSETOF(Texture, m_Height) == NN_OFFSETOF(nvn_tex, d.height));
    static_assert(NN_OFFSETOF(Texture, m_Depth) == NN_OFFSETOF(nvn_tex, d.depth));
    static_assert(NN_OFFSETOF(Texture, m_Levels) == NN_OFFSETOF(nvn_tex, d.levels));
    static_assert(NN_OFFSETOF(Texture, m_Stride) == NN_OFFSETOF(nvn_tex, d.stride));
    static_assert(NN_OFFSETOF(Texture, m_StorageSize) == NN_OFFSETOF(nvn_tex, L.size));
    static_assert(NN_OFFSETOF(Texture, m_GpuAddress) == NN_OFFSETOF(nvn_tex, gpu));
    static_assert(NN_OFFSETOF(Texture, m_pPool) == NN_OFFSETOF(nvn_tex, pool));
    static_assert(NN_OFFSETOF(Texture, m_Offset) == NN_OFFSETOF(nvn_tex, off));
    static_assert(NN_OFFSETOF(Texture, m_Serial) == NN_OFFSETOF(nvn_tex, serial));
    static_assert(Texture::kMagic == NVN_MAGIC('T', 'E', 'X', 0));
};

namespace {

std::atomic<u64> s_Serial;

bool IsAllowed() { return g_pBeforeTextureWork == nullptr || g_pBeforeTextureWork(); }

/// Whether the depth of the description is one: a 3D texture's, or an array's layers
bool HasDepth(nvn::TextureTarget target) {
    switch (target) {
    case nvn::TextureTarget::Target3d:
    case nvn::TextureTarget::Target2dArray:
    case nvn::TextureTarget::Target2dMultisampleArray:
    case nvn::TextureTarget::TargetCubemapArray:
        return true;
    default:
        return false;
    }
}

nvn_texdesc ToRenderer(const nn::gfx::TextureDesc& desc) {
    if (desc.depthStencilMode != nvn::TextureDepthStencilMode::Depth) host::Fatal("a texture read as its stencil (format %#x)", static_cast<u32>(desc.format));
    for (const nvn::TextureSwizzle channel : desc.swizzle) {
        if (channel > nvn::TextureSwizzle::A) host::Fatal("a texture of swizzle %u", static_cast<u32>(channel));
    }
    nvn_texdesc d = {};
    d.target = static_cast<int>(desc.target);
    d.format = static_cast<int>(desc.format);
    d.flags = static_cast<int>(desc.flags);
    d.samples = static_cast<int>(desc.samples);
    d.width = desc.width;
    d.height = desc.height;
    d.depth = desc.depth == 0 && !HasDepth(desc.target) ? 1 : desc.depth;
    d.levels = desc.levels;
    d.stride = static_cast<u32>(desc.stride);
    d.pkg_block_h = desc.packagedLayout.isSet ? desc.packagedLayout.blockHeight + 1 : 0;
    d.swizzle_r = static_cast<u32>(desc.swizzle[0]);
    d.swizzle_g = static_cast<u32>(desc.swizzle[1]);
    d.swizzle_b = static_cast<u32>(desc.swizzle[2]);
    d.swizzle_a = static_cast<u32>(desc.swizzle[3]);
    return d;
}

nvn_tex& ToRenderer(Texture& texture) { return reinterpret_cast<nvn_tex&>(texture); }

}  // namespace

bool (*g_pBeforeTextureWork)() = nullptr;

TextureStorageSize MeasureTexture(const nn::gfx::TextureDesc& desc) {
    const nvn_texdesc d = ToRenderer(desc);
    nvn_texlayout layout;
    nvn_tex_layout(&d, &layout);
    if (layout.bpb == 0) host::Log("vk: texture format %#x is not known: storage size 0", d.format);
    return {layout.size, layout.align};
}

s32 GetStorageClass(nvn::TextureTarget target) { return target == nvn::TextureTarget::TargetBuffer ? 0 : 1; }

void Texture::Place(const MemoryPool* pPool, s64 offset) {
    if (pPool != nullptr && !pPool->IsInitialized()) host::Fatal("a texture is made in memory pool %p, which has ended", static_cast<const void*>(pPool));
    m_pPool = pPool;
    m_Offset = offset;
    m_GpuAddress = pPool != nullptr ? pPool->GetGpuAddress() + static_cast<u64>(offset) : 0;
}

void Texture::Initialize(const nn::gfx::TextureDesc& desc, const MemoryPool* pPool, s64 offset, const char* pMaker) {
    if (!IsAllowed()) return;
    Finalize();
    *this = {};
    nvn_tex& record = ToRenderer(*this);
    record.d = ToRenderer(desc);
    nvn_tex_layout(&record.d, &record.L);
    Place(pPool, offset);
    m_Magic = kMagic;
    m_Serial = s_Serial.fetch_add(1, std::memory_order_relaxed) + 1;
    TextureMade(record, pMaker);
}

void Texture::Move(const MemoryPool* pPool, s64 offset) {
    if (!IsInitialized()) host::Fatal("no texture at %p: it cannot move", static_cast<const void*>(this));
    if (!IsAllowed()) return;
    const nvn_tex from = ToRenderer(*this);
    Place(pPool, offset);
    TextureMoved(from, ToRenderer(*this));
}

void Texture::Finalize() {
    if (!IsInitialized() || !IsAllowed()) return;
    TextureEnded(ToRenderer(*this));
    m_Magic = 0;
}

}  // namespace vk
