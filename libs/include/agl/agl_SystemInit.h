#pragma once
// agl's systems made at boot (dta_create, from the system task's prepare): each singleton made on its heap, then set up
// from agl's set-up arguments

#include "agl/agl_GraphicsSettings.h"
#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "sead/sead_SafeString.h"

namespace sead {
class Heap;
}

namespace gsys {
struct QueryPool;
struct SystemTextures;
}  // namespace gsys

namespace agl {

struct DynamicTextureAllocator;
struct DynamicUniformBlock;
struct FrameCounter;
struct PrimitiveShapeMeshes;
struct PrimitiveShapeVertexArrays;
struct RenderManager;
struct SystemPrograms;
struct UniformRing;

/// A string's buffer as agl's set-up arguments hold it (its start and size; the text after it)
struct SetupStringBuffer {
    char* pTop = nullptr;   // +0x00
    s32 size = 0;           // +0x08
};
static_assert(sizeof(SetupStringBuffer) == 0x10);

/// agl's set-up arguments (the system task's prepare makes them on its stack from its own)
struct InitArg {
    sead::Heap* pHeap;                 // +0x000: where the singletons are made (null: the thread's current heap, step by step)
    u64 workHeapSize;                  // +0x008: the private resource's work heap ("agl::WorkHeap")
    u64 frameHeapSize;                 // +0x010: its two frame heaps ("agl::FrameHeap"; 0: none)
    sead::Heap* pDebugHeap;            // +0x018: the heap of what only a debug build has (null: none)
    u64 privateHeapSize;               // +0x020: (passed to the private resource, which does not read it)
    u32 textureCount;                  // +0x028: the texture allocator's textures
    u8 reserved02c[4];
    u64 textureMemorySizes[4];         // +0x030: the texture allocator's memory sizes (DTA::initialize's +0x8..+0x20)
    u64 uniformRingSize;               // +0x050: the uniform ring's memory
    u32 uniformRingBlockCount;         // +0x058: its blocks
    u8 reserved05c[4];
    u64 dynamicBlockSize;              // +0x060: agl_dynamic_block_alloc_b's object's memory
    u32 dynamicBlockCount;             // +0x068
    u32 queryPoolCounts[4];            // +0x06c: the occlusion queries' pool (agl_dynamic_block_alloc_c's)
    u8 reserved07c[4];
    u64 minPoolSize;                   // +0x080: the GPU heap's least pool (MemoryPoolHeapMgr::minPoolSize)
    u8 reserved088[8];
    SetupStringBuffer drawFilter;      // +0x090: the draw filter's text ("Filter = designer")
    u8 reserved0a0[0x1a1 - 0xa0];      // (+0x09c: the text's 0x100 bytes)
    u8 hostPcEnabled;                  // +0x1a1: the host PC link's argument
    u8 fromSystemTask;                 // +0x1a2: 1 when the system task fills them (0 by default; the set-up reads it not)
    u8 reserved1a3[5];
    RenderManagerArg renderManager;    // +0x1a8

    /// The defaults (agl_init_arg_construct)
    GUEST_CALL(agl_init_arg_construct) void Construct();
};
static_assert(NN_OFFSETOF(InitArg, textureCount) == 0x028);
static_assert(NN_OFFSETOF(InitArg, uniformRingSize) == 0x050);
static_assert(NN_OFFSETOF(InitArg, queryPoolCounts) == 0x06c);
static_assert(NN_OFFSETOF(InitArg, minPoolSize) == 0x080);
static_assert(NN_OFFSETOF(InitArg, drawFilter) == 0x090);
static_assert(NN_OFFSETOF(InitArg, hostPcEnabled) == 0x1a1);
static_assert(NN_OFFSETOF(InitArg, fromSystemTask) == 0x1a2);
static_assert(NN_OFFSETOF(InitArg, renderManager) == 0x1a8);
static_assert(sizeof(InitArg) == 0x278);

/// agl's systems made and set up (dta_create)
GUEST_REPLACE(dta_create) void InitializeSystems(InitArg& arg);

/// The render manager set up (agl_render_manager_init: agl_driver_mgr_dl, which it is a jump to)
GUEST_REPLACE(agl_render_manager_init) void InitializeRenderManager(RenderManager* pManager, const RenderManagerArg& arg,
                                                                     sead::Heap* pHeap, sead::Heap* pDebugHeap);

namespace detail {

struct MemoryPoolHeapMgr;

/// agl::detail::PrivateResource (agl's work heap and its frame heaps; s_pScratchHeap's object)
struct PrivateResource {
    /// Its heaps from the heap, and the mouse cursor's texture when withCursor (agl_private_resource_init)
    GUEST_CALL(agl_private_resource_init) void Initialize(sead::Heap* pHeap, sead::Heap* pDebugHeap, u64 workHeapSize,
                                                          u64 privateHeapSize, u64 frameHeapSize, bool withCursor);
};

/// The draw filter (its text: "Filter = designer"; the name a guess)
struct DrawFilter {
    /// Its text from the buffer (agl_draw_filter_init)
    GUEST_CALL(agl_draw_filter_init) void Initialize(sead::Heap* pHeap, const SetupStringBuffer* pText);

    const void* pVtable = nullptr;          // +0x00: the image's
    sead::FixedSafeString<0x100> text;      // +0x08
};
static_assert(NN_OFFSETOF(DrawFilter, text) == 0x8);
/// The instance (agl_draw_filter_create makes it)
__attribute__((weak)) extern DrawFilter* s_pDrawFilter;

/// The arguments of a block allocator of agl's (a uniform ring's, agl_dynamic_block_alloc_b's)
struct BlockAllocatorArg {
    sead::Heap* pHeap = nullptr;   // +0x00
    u32 blockCount = 0;            // +0x08
    u64 size = 0;                  // +0x10
};
static_assert(sizeof(BlockAllocatorArg) == 0x18);

/// The occlusion queries' pool's arguments (agl_dynamic_block_alloc_c's)
struct QueryPoolArg {
    sead::Heap* pHeap = nullptr;   // +0x00
    u32 counts[4] = {};            // +0x08
};
static_assert(sizeof(QueryPoolArg) == 0x18);

/// The texture allocator's arguments (DTA::initialize's)
struct TextureAllocatorArg {
    u32 textureCount = 0;          // +0x00
    u64 memorySizes[4] = {};       // +0x08
    sead::Heap* pHeap = nullptr;   // +0x28
    sead::Heap* pDebugHeap = nullptr;   // +0x30
};
static_assert(sizeof(TextureAllocatorArg) == 0x38);

/// agl_dynamic_block_alloc_b's object (the name a guess)
struct DynamicBlockAllocator {
    GUEST_CALL(agl_dynamic_block_alloc_b) void Initialize(const BlockAllocatorArg& arg);
};

/// What a debug build has only (made on the debug heap; the name a guess)
struct DebugResource {};

/// agl::PrimitiveVertex (the primitives' vertex buffer)
struct PrimitiveVertex {
    GUEST_CALL(agl_primitive_vertex_init) void Initialize(sead::Heap* pHeap);
};

/// The host PC link's argument
struct HostPcArg {
    u8 enabled = 0;
};

/// The host PC link ("agl_hostpc")
struct HostPc {
    GUEST_CALL(agl_hostpc_init) void Initialize(const HostPcArg* pArg, sead::Heap* pDebugHeap);
};

// ---- The singletons' making (sead's createInstance: the instance, made on the heap when there is none)

GUEST_CALL(agl_memory_pool_heap_mgr_create) MemoryPoolHeapMgr* CreateMemoryPoolHeapMgr(sead::Heap* pHeap);
GUEST_CALL(agl_graphics_settings_create) GraphicsSettings* CreateGraphicsSettings(sead::Heap* pHeap);
GUEST_CALL(agl_render_manager_create) RenderManager* CreateRenderManager(sead::Heap* pHeap);
GUEST_CALL(agl_private_resource_create) PrivateResource* CreatePrivateResource(sead::Heap* pHeap);
GUEST_CALL(agl_frame_counter_create) FrameCounter* CreateFrameCounter(sead::Heap* pHeap);
GUEST_CALL(agl_draw_filter_create) DrawFilter* CreateDrawFilter(sead::Heap* pHeap);
GUEST_CALL(agl_programs_create) SystemPrograms* CreateSystemPrograms(sead::Heap* pHeap);
GUEST_CALL(dta_instance_create) DynamicTextureAllocator* CreateDynamicTextureAllocator(sead::Heap* pHeap);
GUEST_CALL(agl_system_constants_create) DynamicUniformBlock* CreateSystemConstants(sead::Heap* pHeap);
GUEST_CALL(agl_uniform_ring_create) UniformRing* CreateUniformRing(sead::Heap* pHeap);
GUEST_CALL(agl_dynamic_block_create) DynamicBlockAllocator* CreateDynamicBlockAllocator(sead::Heap* pHeap);
GUEST_CALL(gsys_query_pool_create) gsys::QueryPool* CreateQueryPool(sead::Heap* pHeap);
GUEST_CALL(agl_debug_resource_create) DebugResource* CreateDebugResource(sead::Heap* pHeap);
GUEST_CALL(agl_system_textures_create) gsys::SystemTextures* CreateSystemTextures(sead::Heap* pHeap);
GUEST_CALL(agl_primitive_meshes_create) PrimitiveShapeMeshes* CreatePrimitiveMeshes(sead::Heap* pHeap);
GUEST_CALL(agl_primitive_vertex_arrays_create) PrimitiveShapeVertexArrays* CreatePrimitiveVertexArrays(sead::Heap* pHeap);
GUEST_CALL(agl_primitive_vertex_create) PrimitiveVertex* CreatePrimitiveVertex(sead::Heap* pHeap);
GUEST_CALL(agl_hostpc_create) HostPc* CreateHostPc(sead::Heap* pHeap);

// ---- Their set-up

/// The GPU heap's pools' owner set up: its lock's memory from the heap (agl_memory_pool_heap_mgr_init)
GUEST_CALL(agl_memory_pool_heap_mgr_init) void InitializeMemoryPoolHeapMgr(MemoryPoolHeapMgr* pMgr, sead::Heap* pHeap,
                                                                            sead::Heap* pDebugHeap);
/// DTA::initialize
GUEST_CALL(dta_initialize) void InitializeDynamicTextureAllocator(DynamicTextureAllocator* pAllocator,
                                                                  const TextureAllocatorArg& arg);
/// The uniform ring's block and its blocks' objects (agl_dynamic_uniform_block_init)
GUEST_CALL(agl_dynamic_uniform_block_init) void InitializeUniformRing(UniformRing* pRing, const BlockAllocatorArg& arg);
/// The occlusion queries' pool's slots and memory (agl_dynamic_block_alloc_c)
GUEST_CALL(agl_dynamic_block_alloc_c) void InitializeQueryPool(gsys::QueryPool* pPool, const QueryPoolArg& arg);
/// The primitive textures, one fill value each (agl_primitive_texture)
GUEST_CALL(agl_primitive_texture) void InitializePrimitiveTextures(gsys::SystemTextures* pTextures, sead::Heap* pHeap);
/// The primitive shapes' vertices and indices written to memory of the heap, and the buffers over them
/// (agl_primitive_meshes_init; agl_PrimitiveShape.cpp)
void InitializePrimitiveMeshes(PrimitiveShapeMeshes* pMeshes, sead::Heap* pHeap);
/// The primitive shapes' vertex arrays (agl_primitive_shapes_init)
GUEST_REPLACE(agl_primitive_shapes_init) void InitializePrimitiveVertexArrays(PrimitiveShapeVertexArrays* pArrays,
                                                                              sead::Heap* pHeap);

}  // namespace detail

}  // namespace agl
