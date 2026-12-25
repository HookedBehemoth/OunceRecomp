// The game's functions of agl_TexResMgr.h and agl_TextureData.h, and the texture manager's entry points
#include <atomic>
#include <cstring>

#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_MemoryPoolAllocatorMgr.h"
#include "agl/agl_TexResMgr.h"
#include "agl/agl_TextureRetry.h"
#include "nn/gfx/gfx_Texture.h"
#include "game_call.h"
#include "game_functions.h"
#include "hr_host.h"

namespace agl {

// ---- agl_TextureData.h ----
// (nn::gfx's MemoryPool is plain memory until its Initialize; agl's has a constructor)
void ConstructPoolContext(TexturePoolContext& pool) {
    std::memset(pool.gfxPool, 0, sizeof(pool.gfxPool));
    hrhost::guest::ConstructMemoryPool(pool.aglPool);
}
void InitializePoolContext(TexturePoolContext& pool, u64 size, void* pMemory, const nn::gfx::PoolMaker& maker) {
    constexpr u32 PoolProperty = 8;
    reinterpret_cast<GPUMemBlockBase*>(pool.aglPool)->CreateOwnPool(size, static_cast<u8*>(pMemory), pool.aglPool + 0x40, PoolProperty, maker);
    hrhost::guest::BindMemoryPool(pool.aglPool, pool.gfxPool);
}
void FinalizePoolContext(TexturePoolContext& pool) { hrhost::guest::FinalizeMemoryPool(pool.aglPool); }
void DestroyPoolContext(TexturePoolContext& pool) { hrhost::guest::DestroyMemoryPool(pool.aglPool); }
const void* GetCompactionThreadFunction() { return reinterpret_cast<const void*>(&f_texheap_compaction_thread); }
const void* GetReplaceThreadFunction() { return reinterpret_cast<const void*>(&f_texdata_replace_thread); }
const void* GetRetryThreadFunction() { return reinterpret_cast<const void*>(&f_texres_retry_thread); }
engine::GuestCode GetRangeMallocFunction() { return engine::GuestCode{reinterpret_cast<u64>(&f_pool_allocator_range_malloc)}; }
engine::GuestCode GetRangeFreeFunction() { return engine::GuestCode{reinterpret_cast<u64>(&f_pool_allocator_range_free)}; }
u64 GetPoolPageSize() { return g_texture_pool_page; }
void ConstructDisposer(void* pDisposer, sead::Heap* pHeap) {
    constexpr u32 DisposerKind = 3;
    hrhost::guest::ConstructDisposer(pDisposer, pHeap, DisposerKind);
}

}  // namespace agl
