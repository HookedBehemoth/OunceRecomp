/* Memory pool roles and classes (docs/graphics/memory.md). A pool's Vulkan backing (its class) is fixed when the pool is
   made, from its NVN flags and the role of the code that makes it; nvnMemoryPoolMap and nvnBufferMap only return the CPU
   pointer the class gave it then. Nothing about a pool changes after its creation.

   The role is declared structurally by game patches at the functions that make pools (games/<game>/patches/pools.c,
   assets.c): a scope around the maker's body or around its nvnMemoryPoolInitialize call. A pool made outside every scope
   is an error (fatal: the site needs a role). Scopes nest: the outermost scope names the role, so a caller's role holds
   over a generic wrapper's default (nn::gfx's MemoryPool, agl's pool wrapper), with one exception: the gsys GPU heap
   (NVN_POOL_ROLE_HEAP) marks its own pool creation, and a heap pool is always classified from its flags alone, whatever
   scopes surround the heap allocation that grew it (heap pools are shared by every later allocation of the same flags).

   Classes (nvn_pool_class) and what nvnMemoryPoolMap returns. No class is watched: the CPU's writes reach the GPU
   because the pool is one copy (HOST_CACHED, MAPPED), or at explicit points (UPLOADED).
   - HOST_ONLY: plain host memory (the game's storage). Never a GPU buffer: any GPU buffer use is fatal. Map: the storage.
   - VRAM: DEVICE_LOCAL memory only the GPU touches (CPU_NO_ACCESS). Map: NULL.
   - UPLOADED: DEVICE_LOCAL memory the GPU only reads, filled from the storage (in-place files' vertex and index data,
     which the game also reads on the CPU through its own pointer): copied once at creation, then only where a file is
     read into it or the game flushes a range of it (nvnMemoryPoolFlushMappedRange, nvnBufferFlushMappedRange). The
     storage is read-only meanwhile: any other CPU write faults and stops the game, naming the pool. A GPU write (storage
     written, copy destination, fill) or a CPU invalidate of it is fatal too. Map: the storage.
   - HOST_CACHED: HOST_VISIBLE | HOST_COHERENT | HOST_CACHED Vulkan memory, mapped once: the CPU and the GPU read and write
     the same bytes, as on the console (the pools the CPU reads back). Map: the Vulkan mapping.
   - MAPPED: DEVICE_LOCAL | HOST_VISIBLE | HOST_COHERENT memory (resizable BAR, required): the CPU-written heap pools
     (CPU_UNCACHED | GPU_CACHED, 0x22: uniform blocks, vertex streams, reports) written by the CPU straight into the GPU's
     only copy; the game double-buffers what the GPU may still read (docs/graphics/memory.md). Map: the Vulkan mapping.
   The two mapped classes are seeded from the storage at creation; the storage is then sealed (no access) until the pool is
   finalized, so a stray use of it faults instead of going unseen, and gets the pool's bytes back then. */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum nvn_pool_role {
    NVN_POOL_ROLE_NONE = 0,   /* no scope: fatal */
    NVN_POOL_ROLE_HEAP,       /* the gsys GPU heap: the class from the NVN flags alone */
    NVN_POOL_ROLE_HOST,       /* read by the host only: command memory, event words, descriptors, shader code, CPU tables */
    NVN_POOL_ROLE_IMAGES,     /* texture or render-target storage: the host's VkImages, never a GPU buffer */
    NVN_POOL_ROLE_GPU_INPUT,  /* CPU-written data the GPU only reads: in-place files' vertex and index data, static tables */
    NVN_POOL_ROLE_SHARED,     /* both the CPU and the GPU write or read it (Vfx particles, CPU readbacks of GPU copies) */
    NVN_POOL_ROLE_DYNAMIC,    /* an allocator the CPU fills while the game runs (agl's pool allocators): the class from
                                 its flags, as the heap's */
    NVN_POOL_ROLES
};

enum nvn_pool_class {
    NVN_POOL_CLASS_INVALID = 0,
    NVN_POOL_CLASS_HOST_ONLY,
    NVN_POOL_CLASS_VRAM,
    NVN_POOL_CLASS_UPLOADED,
    NVN_POOL_CLASS_HOST_CACHED,
    NVN_POOL_CLASS_MAPPED,
    NVN_POOL_CLASSES
};

/* a class whose pools the game reaches through their Vulkan mapping: one copy, the storage sealed while the pool lives */
static inline int nvn_pool_class_one_copy(int cls) {
    return cls == NVN_POOL_CLASS_HOST_CACHED || cls == NVN_POOL_CLASS_MAPPED;
}

static const char *const nvn_pool_role_names[NVN_POOL_ROLES] = {"none", "heap", "host", "images", "gpu-input", "shared",
                                                                     "dynamic"};
static const char *const nvn_pool_class_names[NVN_POOL_CLASSES] = {"invalid", "host-only", "vram", "uploaded", "host-cached",
                                                                       "mapped"};

/* The class of a pool with these NVN flags made under this role; NVN_POOL_CLASS_INVALID (and *why) for a combination no rule covers, which the caller treats as fatal. Virtual pools (NVN_MEMORY_POOL_FLAGS_VIRTUAL) have no memory at all and
   are not classified here. */
static inline int nvn_pool_classify(uint32_t flags, int role, const char **why) {
    enum {
        CPU_NO_ACCESS = 0x1, CPU_UNCACHED = 0x2, CPU_CACHED = 0x4, GPU_NO_ACCESS = 0x8, GPU_UNCACHED = 0x10,
        GPU_CACHED = 0x20, SHADER_CODE = 0x40, COMPRESSIBLE = 0x80, PHYSICAL = 0x100, VIRTUAL = 0x200,
        KNOWN = 0x3ff
    };
    const char *dummy;
    if (!why) why = &dummy;
    *why = "";
    if (flags & ~(uint32_t)KNOWN) return *why = "unknown flag bits", NVN_POOL_CLASS_INVALID;
    if (flags & VIRTUAL) return *why = "a virtual pool has no memory to classify", NVN_POOL_CLASS_INVALID;
    const uint32_t cpu = flags & 0x7, gpu = flags & 0x38;
    if (cpu != CPU_NO_ACCESS && cpu != CPU_UNCACHED && cpu != CPU_CACHED)
        return *why = "not exactly one CPU access flag", NVN_POOL_CLASS_INVALID;
    if (gpu != GPU_NO_ACCESS && gpu != GPU_UNCACHED && gpu != GPU_CACHED)
        return *why = "not exactly one GPU access flag", NVN_POOL_CLASS_INVALID;
    switch (role) {
    case NVN_POOL_ROLE_HOST:
    case NVN_POOL_ROLE_IMAGES:
        return NVN_POOL_CLASS_HOST_ONLY;
    case NVN_POOL_ROLE_HEAP:
    case NVN_POOL_ROLE_DYNAMIC:
        if (flags & PHYSICAL) return NVN_POOL_CLASS_HOST_ONLY;   /* (render-target storage: agl's DynamicTextureAllocator) */
        if (flags & SHADER_CODE) return *why = "shader code in a CPU-written heap", NVN_POOL_CLASS_INVALID;
        if (gpu == GPU_NO_ACCESS) return NVN_POOL_CLASS_HOST_ONLY;
        if (cpu == CPU_NO_ACCESS) return NVN_POOL_CLASS_VRAM;
        /* CPU-cached memory is memory the CPU reads back (the GPU's results), and GPU-uncached memory is shared with the
           CPU without caches: both are the console's bidirectional memory. CPU-uncached, GPU-cached memory is written by
           the CPU for the GPU to read */
        if (cpu == CPU_CACHED || gpu == GPU_UNCACHED) return NVN_POOL_CLASS_HOST_CACHED;
        return NVN_POOL_CLASS_MAPPED;
    case NVN_POOL_ROLE_GPU_INPUT:
    case NVN_POOL_ROLE_SHARED:
        if (flags & PHYSICAL) return *why = "a physical pool outside a heap or image role", NVN_POOL_CLASS_INVALID;
        if (gpu == GPU_NO_ACCESS) return NVN_POOL_CLASS_HOST_ONLY;
        if (cpu == CPU_NO_ACCESS) return NVN_POOL_CLASS_VRAM;
        return role == NVN_POOL_ROLE_SHARED ? NVN_POOL_CLASS_HOST_CACHED : NVN_POOL_CLASS_UPLOADED;
    default:
        return *why = "no role: the pool's maker declares none (games/<game>/patches/pools.c)", NVN_POOL_CLASS_INVALID;
    }
}

/* (runtime/nvn_native.c) the role scopes game patches declare; by: a static string naming the patch, for the log */
void nvn_pool_role_begin(int role, const char *by);
void nvn_pool_role_end(void);

#ifdef __cplusplus
}
#endif
