// The texture view manager's own texture objects.
#include <atomic>
#include <cstring>

#include "agl/agl_GPUMemBlock.h"
#include "gsys/gsys_SunShadow.h"

namespace gsys {

namespace {

constexpr u64 kCacheLineMask = 0x3f;
constexpr u64 kCounterSize = 0x10;   // (the part that is used)
constexpr u64 kCounterUnk00 = 1;

struct CacheRange {
    s64 first;
    s64 size;
};

CacheRange GetCounterCacheRange(u64 offset) {
    const u64 first = offset & ~kCacheLineMask;
    const u64 end = (offset + kCounterSize + kCacheLineMask) & ~kCacheLineMask;
    return {static_cast<s64>(first), static_cast<s64>(end - first)};
}

bool NeedsCacheCalls(const agl::detail::MemoryPool& pool) {
    return (pool.GetNvnFlags() & nvn::MemoryPoolFlags_CpuCached) != 0;
}

}  // namespace

void TextureViewManager::ReleaseHandle(TextureViewHandle& handle) {
    if (std::atomic_ref<s32>(handle.pTexture->refCount).fetch_sub(1) == 1) {
        FinalizeTexture(handle.pTexture);
        std::atomic_ref<s32>(GetTextureCount()).fetch_sub(1);
        textures.Add(handle.pTexture);
    }
    handle.pTexture = nullptr;
}

void TextureViewManager::ResetCounter(const TextureViewObject& texture) {
    agl::detail::MemoryPool* pPool = counters.GetMemoryPool();
    const u64 offset = counters.GetMemoryPoolOffset() + texture.counterIndex * sizeof(TextureViewCounter);
    const CacheRange range = GetCounterCacheRange(offset);
    if (NeedsCacheCalls(*pPool)) agl::detail::InvalidateMappedRange(pPool, range.first, range.size);
    auto& counter = *reinterpret_cast<TextureViewCounter*>(static_cast<u8*>(pPool->GetCpuAddress()) + offset);
    counter.unk00 = kCounterUnk00;
    counter.unk08 = 0;
    if (NeedsCacheCalls(*pPool)) agl::detail::FlushMappedRange(pPool, range.first, range.size);
}

s32 TextureViewManager::RegisterView(const ShadowViewDescriptor& descriptor, const void* pExtra, const void* pArg,
                                     const char* pName, u32) {
    TextureViewHandle* pHandle = TakeHandle(-1);
    if (pHandle == nullptr) return -1;

    TextureViewBuilder builder;
    SetUpTextureBuilder(pExtra, &builder);
    SetTextureBuilderStorage(&builder, reinterpret_cast<const void*>(descriptor.word10), descriptor.word00);
    GetTextureBuilderStorageSize(&builder);   // (not used)
    TextureViewObject* pTexture = pHandle->pTexture;
    std::memset(pTexture->nvnTexture, 0, sizeof(pTexture->nvnTexture));
    InitializeTexture(pTexture, &builder);
    std::atomic_ref<s32>(GetTextureCount()).fetch_add(1);

    const s32 id = RegisterTexture(pHandle->pTexture, pArg, pName, 0);
    if (id == -1) {
        nn::os::LockMutex(&mutex);
        ReleaseHandle(*pHandle);
        handles.Add(pHandle);
        nn::os::UnlockMutex(&mutex);
        return id;
    }
    TextureViewSlot& slot = GetSlot(id);
    slot.pHandle = pHandle;
    if (slot.flags & TextureViewSlot::Flag_Counted) ResetCounter(*pHandle->pTexture);
    return id;
}

}  // namespace gsys
