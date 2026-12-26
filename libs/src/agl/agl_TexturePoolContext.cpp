// The texture manager's pool, and the code of the game's that its threads and its allocator run
#include <cstring>

#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_MemoryPoolAllocatorMgr.h"
#include "agl/agl_TexResMgr.h"
#include "agl/agl_TextureRetry.h"
#include "image_symbols.h"
#include "nn/gfx/gfx_Texture.h"

namespace agl {

namespace {

GPUMemBlockBase& GetBlock(TexturePoolContext& pool) { return *reinterpret_cast<GPUMemBlockBase*>(pool.aglPool); }

}  // namespace

// (nn::gfx's MemoryPool is plain memory until its Initialize; agl's has a constructor)
void ConstructPoolContext(TexturePoolContext& pool) {
    std::memset(pool.gfxPool, 0, sizeof(pool.gfxPool));
    ConstructMemoryPool(&GetBlock(pool));
}
void InitializePoolContext(TexturePoolContext& pool, u64 size, void* pMemory, const nn::gfx::PoolMaker& maker) {
    constexpr u32 PoolProperty = 8;
    GetBlock(pool).CreateOwnPool(size, static_cast<u8*>(pMemory), pool.aglPool + 0x40, PoolProperty, maker);
    BindMemoryPool(GetBlock(pool), reinterpret_cast<nn::gfx::MemoryPool*>(pool.gfxPool));
}
void FinalizePoolContext(TexturePoolContext& pool) { GetBlock(pool).Release(); }
void DestroyPoolContext(TexturePoolContext& pool) { GetBlock(pool).Destruct(); }
const void* GetCompactionThreadFunction() { return reinterpret_cast<const void*>(&f_agl_TextureDataMgr_OnCompactionMessage); }
const void* GetReplaceThreadFunction() { return reinterpret_cast<const void*>(&f_agl_TextureDataMgr_OnReplaceMessage); }
const void* GetRetryThreadFunction() { return reinterpret_cast<const void*>(&f_agl_TexResMgr_OnRetryMessage); }
engine::GuestCode GetRangeMallocFunction() { return engine::GuestCode{reinterpret_cast<u64>(&f_pool_allocator_range_malloc)}; }
engine::GuestCode GetRangeFreeFunction() { return engine::GuestCode{reinterpret_cast<u64>(&f_pool_allocator_range_free)}; }
u64 GetPoolPageSize() { return g_texture_pool_page; }

}  // namespace agl
