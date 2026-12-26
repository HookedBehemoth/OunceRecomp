#pragma once
// agl's systems made at boot (dta_create, from the system task's prepare): each singleton made on its heap, then set up
// from agl's set-up arguments

#include "agl/agl_Draw.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_GraphicsSettings.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Boundary.h"
#include "nn/os/os_Mutex.h"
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
struct ScratchHeap;
struct SystemPrograms;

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
    u32 reserved088;                   // (0x10 by default; no reader in the game)
    u32 reserved08c;                   // (0x80 by default; no reader in the game)
    SetupStringBuffer drawFilter;      // +0x090: the draw filter's text ("Filter = designer")
    u8 reserved0a0[0x19c - 0xa0];      // (+0x09c: the text's 0x100 bytes)
    u8 reserved19c[4];
    u8 reserved1a0;                    // (1 by default; no reader in the game)
    u8 hostPcEnabled;                  // +0x1a1: the host PC link's argument
    u8 fromSystemTask;                 // +0x1a2: 1 when the system task fills them (0 by default; the set-up reads it not)
    u8 reserved1a3[5];
    RenderManagerArg renderManager;    // +0x1a8

    /// The defaults (agl_init_arg_construct)
    void Construct();
};
static_assert(NN_OFFSETOF(InitArg, textureCount) == 0x028);
static_assert(NN_OFFSETOF(InitArg, uniformRingSize) == 0x050);
static_assert(NN_OFFSETOF(InitArg, queryPoolCounts) == 0x06c);
static_assert(NN_OFFSETOF(InitArg, minPoolSize) == 0x080);
static_assert(NN_OFFSETOF(InitArg, drawFilter) == 0x090);
static_assert(NN_OFFSETOF(InitArg, reserved0a0) == 0x0a0);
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

/// The draw filter (its text: "Filter = designer"; the name a guess)
struct DrawFilter {
    /// Its text: a comma and the buffer's text, or nothing for an empty one (agl_draw_filter_init)
    void Initialize(const SetupStringBuffer& newText);

    const void* pVtable = nullptr;          // +0x00: the image's
    sead::FixedSafeString<0x100> text;      // +0x08
    nn::os::MutexType mutex;                // +0x118
};
static_assert(NN_OFFSETOF(DrawFilter, text) == 0x8);
static_assert(NN_OFFSETOF(DrawFilter, mutex) == 0x118);
static_assert(sizeof(DrawFilter) == 0x138);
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

/// agl::utl::DynamicShaderStorageBlockAllocator: the uniform ring's like for storage blocks
struct DynamicBlockAllocator {
    const void* pVirtuals;       // +0x00: the image's
    GPUMemBlockBase memory;      // +0x08
    u32 blockCount;              // +0x48
    u8 reserved4c[4];
    ShaderStorageBlock* pBlocks; // +0x50 (their table of virtual functions is the game's)
    UniformRing::FrameEnd frameEnds[2];   // +0x58: the uniform ring's fields again
    u32 blockCursor;             // +0x68
    u32 offset;                  // +0x6c
    s32 allocationCount;         // +0x70
    s32 allocatedSize;           // +0x74
    s32 peakAllocationCount;     // +0x78
    s32 peakAllocatedSize;       // +0x7c
    u8 frameBank;                // +0x80

    /// Its blocks' objects and its memory from the heap (agl_dynamic_block_alloc_b)
    void Initialize(const BlockAllocatorArg& arg);
    /// A piece of the memory as a block of its own; the size a multiple of the alignment
    const ShaderStorageBlock& Allocate(u32 size, u32 alignment);
};
static_assert(NN_OFFSETOF(DynamicBlockAllocator, blockCursor) == 0x68);
static_assert(NN_OFFSETOF(DynamicBlockAllocator, frameBank) == 0x80);
static_assert(sizeof(DynamicBlockAllocator) == 0x88);
/// The instance
__attribute__((weak)) extern DynamicBlockAllocator* s_pDynamicBlockAllocator;

/// What a debug build has only (made on the debug heap; the name a guess)
struct DebugResource {
    u64 reserved00;   // (left as it was)
};
__attribute__((weak)) extern DebugResource* s_pDebugResource;

/// agl::PrimitiveVertex: three vertex buffers of one Rgba32f vertex: (1, 1, 1, 1), (0, 0, 0, 1) and zero
struct PrimitiveVertex {
    static constexpr s32 Count = 3;

    /// The vertices' memory from the heap and the buffers over it (agl_primitive_vertex_init)
    void Initialize(sead::Heap* pHeap);

    const void* pVirtuals;             // +0x000: the image's
    VertexBuffer buffers[Count];       // +0x008
    GPUMemBlockBase memories[Count];   // +0x380
};
static_assert(NN_OFFSETOF(PrimitiveVertex, memories) == 0x380);
static_assert(sizeof(PrimitiveVertex) == 0x440);
__attribute__((weak)) extern PrimitiveVertex* s_pPrimitiveVertex;

/// The host PC link's argument
struct HostPcArg {
    u8 enabled = 0;
};

/// The host PC link ("agl_hostpc")
struct HostPc {
    /// Its flag from the argument; without a debug heap nothing more (agl_hostpc_init)
    void Initialize(const HostPcArg& arg, sead::Heap* pDebugHeap);

    const void* pVirtuals;                      // +0x00: the image's
    void* pFileDevice;                          // +0x08: what it loads files with (made on the debug heap)
    s32 fileCount;                              // +0x10
    u8 reserved14[4];
    void* pFiles;                               // +0x18: of 0x20 bytes each: the files that are loaded (on the debug heap)
    nn::os::MutexType mutex;                    // +0x20
    u32 flags;                                  // +0x40: bit 0 the argument's
    u8 reserved44[4];
    sead::FixedSafeString<0x100> command;       // +0x48: "%AGL_ROOT%/tools/bat/perforce_save.bat"
};
static_assert(NN_OFFSETOF(HostPc, command) == 0x48);
static_assert(sizeof(HostPc) == 0x158);
__attribute__((weak)) extern HostPc* s_pHostPc;

// ---- The singletons' making (sead's createInstance: the instance, made on the heap when there is none)

MemoryPoolHeapMgr* CreateMemoryPoolHeapMgr(sead::Heap* pHeap);
GraphicsSettings* CreateGraphicsSettings(sead::Heap* pHeap);
RenderManager* CreateRenderManager(sead::Heap* pHeap);
ScratchHeap* CreateScratchHeap(sead::Heap* pHeap);   // (agl::detail::PrivateResource, the engine's name)
FrameCounter* CreateFrameCounter(sead::Heap* pHeap);
DrawFilter* CreateDrawFilter(sead::Heap* pHeap);
SystemPrograms* CreateSystemPrograms(sead::Heap* pHeap);
GUEST_CALL(dta_instance_create) DynamicTextureAllocator* CreateDynamicTextureAllocator(sead::Heap* pHeap);
DynamicUniformBlock* CreateSystemConstants(sead::Heap* pHeap);
UniformRing* CreateUniformRing(sead::Heap* pHeap);
DynamicBlockAllocator* CreateDynamicBlockAllocator(sead::Heap* pHeap);
gsys::QueryPool* CreateQueryPool(sead::Heap* pHeap);
DebugResource* CreateDebugResource(sead::Heap* pHeap);
gsys::SystemTextures* CreateSystemTextures(sead::Heap* pHeap);
PrimitiveShapeMeshes* CreatePrimitiveMeshes(sead::Heap* pHeap);
PrimitiveShapeVertexArrays* CreatePrimitiveVertexArrays(sead::Heap* pHeap);
PrimitiveVertex* CreatePrimitiveVertex(sead::Heap* pHeap);
HostPc* CreateHostPc(sead::Heap* pHeap);

// ---- Their set-up

/// The GPU heap's pools' owner's room for its groups from the heap (agl_memory_pool_heap_mgr_init)
void InitializeMemoryPoolHeapMgr(MemoryPoolHeapMgr* pMgr, sead::Heap* pHeap);
/// DTA::initialize
GUEST_CALL(dta_initialize) void InitializeDynamicTextureAllocator(DynamicTextureAllocator* pAllocator,
                                                                  const TextureAllocatorArg& arg);
/// The uniform ring's block and its blocks' objects (agl_dynamic_uniform_block_init)
void InitializeUniformRing(UniformRing* pRing, const BlockAllocatorArg& arg);
/// The occlusion queries' pool's slots and memory (agl_dynamic_block_alloc_c)
void InitializeQueryPool(gsys::QueryPool* pPool, const QueryPoolArg& arg);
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
