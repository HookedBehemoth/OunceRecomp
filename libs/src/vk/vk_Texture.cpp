#include "vk_Texture.h"

#include <atomic>
#include <cstring>

#include "gpu_object_api.h"
#include "host/host_Log.h"
#include "nn/gfx/gfx_Enum.h"
#include "vk_MemoryPool.h"

namespace vk {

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

}  // namespace

bool (*g_pBeforeTextureWork)() = nullptr;

TextureShape MakeShape(const nn::gfx::TextureDesc& desc) {
    if (desc.depthStencilMode != nvn::TextureDepthStencilMode::Depth) host::Fatal("a texture read as its stencil (format %#x)", static_cast<u32>(desc.format));
    for (const nvn::TextureSwizzle channel : desc.swizzle) {
        if (channel > nvn::TextureSwizzle::A) host::Fatal("a texture of swizzle %u", static_cast<u32>(channel));
    }
    TextureShape shape = {};
    shape.target = desc.target;
    shape.format = desc.format;
    shape.flags = desc.flags;
    shape.samples = static_cast<s32>(desc.samples);
    shape.width = desc.width;
    shape.height = desc.height;
    shape.depth = desc.depth == 0 && !HasDepth(desc.target) ? 1 : desc.depth;
    shape.levels = desc.levels;
    shape.stride = static_cast<u32>(desc.stride);
    shape.packagedLayout = desc.packagedLayout.isSet ? desc.packagedLayout.blockHeight + 1 : 0;
    shape.swizzleR = static_cast<u32>(desc.swizzle[0]);
    shape.swizzleG = static_cast<u32>(desc.swizzle[1]);
    shape.swizzleB = static_cast<u32>(desc.swizzle[2]);
    shape.swizzleA = static_cast<u32>(desc.swizzle[3]);
    return shape;
}

TextureStorageSize MeasureTexture(const nn::gfx::TextureDesc& desc) {
    const TextureLayout layout = GetTextureLayout(MakeShape(desc));
    if (layout.blockBytes == 0) host::Log("vk: texture format %#x is not known: storage size 0", static_cast<u32>(desc.format));
    return {layout.size, layout.alignment};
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
    m_Shape = MakeShape(desc);
    m_Layout = GetTextureLayout(m_Shape);
    Place(pPool, offset);
    m_Magic = kMagic;
    m_Serial = s_Serial.fetch_add(1, std::memory_order_relaxed) + 1;
    m_pImage = TextureMade(*this, pMaker);
}

void Texture::Move(const MemoryPool* pPool, s64 offset) {
    if (!IsInitialized()) host::Fatal("no texture at %p: it cannot move", static_cast<const void*>(this));
    if (!IsAllowed()) return;
    const Texture from = *this;
    Place(pPool, offset);
    TextureMoved(from, *this);
}

void Texture::Finalize() {
    if (!IsInitialized() || !IsAllowed()) return;
    TextureEnded(*this);
    m_pImage = nullptr;
    m_Magic = 0;
}

Texture Texture::MakeKeptCopy() const {
    Texture copy = *this;
    copy.m_Magic = kKeptMagic;
    copy.m_pImage = nullptr;
    return copy;
}

bool Texture::IsAlike(const Texture& other) const {
    return m_Magic == other.m_Magic && std::memcmp(&m_Shape, &other.m_Shape, sizeof(m_Shape)) == 0 &&
           std::memcmp(&m_Layout, &other.m_Layout, sizeof(m_Layout)) == 0 && m_GpuAddress == other.m_GpuAddress && m_pPool == other.m_pPool &&
           m_Offset == other.m_Offset;
}

u64 Texture::HashContent() const {   // (FNV-1a)
    u64 hash = 0xcbf29ce484222325ull;
    const auto add = [&hash](const auto& value) {
        const auto* pBytes = reinterpret_cast<const u8*>(&value);
        for (usize i = 0; i < sizeof(value); ++i) hash = (hash ^ pBytes[i]) * 0x100000001b3ull;
    };
    add(m_Magic);
    add(m_Shape);
    add(m_Layout);
    add(m_GpuAddress);
    add(m_pPool);
    add(m_Offset);
    return hash ^ hash >> 32;
}

}  // namespace vk
