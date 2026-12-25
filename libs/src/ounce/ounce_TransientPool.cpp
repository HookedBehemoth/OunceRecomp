#include "ounce/ounce_TransientPool.h"

#include <cstdio>

#include "hos.h"
#include "nvn_pool_role.h"
#include "renderer.h"
#include "rx_nvn.h"
#include "ounce/ounce_Settings.h"

extern "C" uint64_t nvn_virtual_pool_tail(void);

namespace ounce {

u64 TransientRangeSize(u64 poolSize) {
    const u64 setting = static_cast<u64>(setting_int(SET_RT_SLOTS_MB)) << 20;
    constexpr u64 kLeast = 512ull << 20;
    const u64 tail = nvn_virtual_pool_tail();
    const u64 size = setting ? setting : (poolSize * 2 > kLeast ? poolSize * 2 : kLeast);
    return size < tail ? size : tail;
}

u64 VirtualPoolRange(const void* pNvnPool, u64* pSize) {
    const auto* p = static_cast<const nvn_pool*>(pNvnPool);
    if (p->magic != NVN_MAGIC('P', 'O', 'O', 'L') || p->mem) return 0;
    *pSize = p->size;
    return p->gpu;
}

u32 TransientPool(u64 begin, u64 end) {
    const int made = gpu_transient_pool(begin, end);
    hos_log("transient textures: libs places them at %#llx..%#llx%s",
            static_cast<unsigned long long>(begin), static_cast<unsigned long long>(end),
            made ? "" : ": the back end made no pool, they stay in the game's");
    return made != 0;
}

u64 TransientImageNeed(u32 target, u32 format, u32 samples, u32 width, u32 height, u32 depth, u32 levels, u64* pAlignment) {
    nvn_texdesc d = {};
    d.target = static_cast<int>(target);
    d.format = static_cast<int>(format);
    d.samples = samples ? static_cast<int>(samples) : 1;
    d.width = width;
    d.height = height;
    d.depth = depth;
    d.levels = levels;
    return gpu_image_need(&d, pAlignment);
}

void TransientSlot(u64 address, u64 size) { gpu_transient_slot(address, size); }

void TransientOutside(const char* pName, u32 width, u32 height, u64 size) {
    char w[160];
    std::snprintf(w, sizeof w, "%.60s %ux%u, %llu KB", pName ? pName : "?", width, height,
                  static_cast<unsigned long long>(size >> 10));
    gpu_host_event("a transient target placed outside the slots", w);
}

void TargetGiven(const void* pNvnTexture, u64 address) {
    const auto* t = static_cast<const nvn_tex*>(pNvnTexture);
    if (t->magic == NVN_MAGIC('T', 'E', 'X', 0) && t->serial && t->gpu == address) gpu_target_given(t);
}

static_assert(static_cast<int>(nn::gfx::PoolRole::Heap) == NVN_POOL_ROLE_HEAP && static_cast<int>(nn::gfx::PoolRole::Host) == NVN_POOL_ROLE_HOST &&
              static_cast<int>(nn::gfx::PoolRole::Images) == NVN_POOL_ROLE_IMAGES &&
              static_cast<int>(nn::gfx::PoolRole::GpuInput) == NVN_POOL_ROLE_GPU_INPUT &&
              static_cast<int>(nn::gfx::PoolRole::Shared) == NVN_POOL_ROLE_SHARED &&
              static_cast<int>(nn::gfx::PoolRole::Dynamic) == NVN_POOL_ROLE_DYNAMIC);

void MakeMemoryPool(NvnMemoryPoolObject* pPool, const NvnMemoryPoolBuilderObject* pBuilder,
                    const nn::gfx::PoolMaker& maker) {
    nvn_pool_make(reinterpret_cast<nvn_pool*>(pPool), reinterpret_cast<const nvn_pool_builder*>(pBuilder),
                  static_cast<int>(maker.role), maker.pName);
}

}  // namespace ounce
