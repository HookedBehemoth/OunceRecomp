#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace gsys {
struct SystemTask;
}

// What the operating system, the player's settings and the renderer give: the program that runs the translated code
// defines these

namespace engine {

f32 FixedRenderScale();   // the player's setting, 0: the game still chooses
void DynamicResolutionRan();
u64 PictureSize();   // the settings' picture: the width, and the height above it
u32 DisplayRefreshWanted(void* pSettings);   // the mode counts as changed (and what the HUD needs is done)
u64 WindowFrameSize();   // the same of the frame that follows the window, 0: it does not
void ScaleRenderTargetPool(gsys::SystemTask* pTask);   // the system task's render targets' pool (+0x5b8) scaled with the output, before its prepare reads it
f32 SunShadowScale();   // the player's setting
f32 GlobalStep(f32 base, f32 quotient);   // the frame's global step: base / the rate (the quotient), base x the frame's seconds, or 0 frozen
s64 FrameEndTick(void* pGraphicsModule);   // the frame body's tick before its end wait (the host's clock read)
// (the SDK's waits for a value, which the game's threads wait with too: its functions, through the boundary)
GUEST_CALL(std_libcpp_atomic_monitor) u64 AtomicMonitor(const void* pValue);   // a wait's state, read before the value
GUEST_CALL(std_libcpp_atomic_wait) void AtomicWait(const void* pValue, u64 monitor);
GUEST_CALL(std_cxx_atomic_notify_all) void AtomicNotifyAll(const void* pValue);
u32 WorkerIndex();
void*ThreadValue(u32 slot);   // what the calling thread keeps in the slot
u32 WholeFrames(const void* pCounter, f32 frames);   // whole ones; a counter keeps what is left over
void NameLayerList();
void NameComputeList();
void NameGateList();
void NameHeadList();
void NameImmediateList();
void NameLoadList(u32 kind);   // a list the game records once at load: LoadListKind
// The load lists' kinds (the renderer's names of them, as list_kinds.c gives the game's)
namespace LoadListKind {
constexpr u32 VertexList = 1;          // a shape slot's vertex list (ShapeResource::BuildVertexLists)
constexpr u32 DrawList = 2;            // a shape LOD's draw (ShapeResource::BuildDrawLists)
constexpr u32 InstanceList = 3;        // a per-instance shape list (shape_list_build_instance)
constexpr u32 BindingCacheMeasure = 4; // a slot's binding cache measured (ShapeResource::CalcBindingCacheSize)
constexpr u32 VertexListMeasure = 5;   // a vertex list measured (agl::lyr::CommandList::BeginInMemory)
constexpr u32 DrawListMeasure = 6;     // a LOD's draw measured (ShapeResource::CalcDrawListSize)
}  // namespace LoadListKind
// The role of the memory pools made until EndPoolRole (the renderer's nvn_pool_role.h: what it backs a pool with)
enum class PoolRole : u32 {
    Shared,   // the CPU and the GPU both write or read it
    Heap,     // the gsys GPU heap's: the pool's class from its NVN flags alone
    Host,     // read by the host only: descriptors, shader code
    Images,   // texture or render-target storage: the host's images, never a GPU buffer
    GpuInput, // data the CPU writes and the GPU only reads: in-place files' vertex and index data
};
void BeginPoolRole(PoolRole role, const char* pMaker);
void EndPoolRole();
void AdjustViewport(s32* pX, s32* pY, u32* pWidth, u32* pHeight);
u32 ParkFrames();   // the settings of the transient textures' places
u32 ParkFill();   // in percent
u64 TransientRangeSize(u64 poolSize);
u64 VirtualPoolRange(const void* pNvnPool, u64* pSize);   // its GPU address, 0: not a virtual pool
u32 TransientPool(u64 begin, u64 end);   // the renderer's (vk_list_api.h); 0: not made
u64 TransientImageNeed(u32 target, u32 format, u32 samples, u32 width, u32 height, u32 depth, u32 levels, u64* pAlignment);
void TransientSlot(u64 address, u64 size);   // size 0: no slot any more
void TransientOutside(const char* pName, u32 width, u32 height, u64 size);
void TargetGiven(const void* pNvnTexture, u64 address);   // nothing when the texture is elsewhere
void*DtaAllocAt(u32 place, void* pAllocator, void* pHolder, const void* pDesc, u32 flags);
u32 LocalShadowRounding();   // 0: the maps' own sizes, 1: the size classes, more: multiples of it
f32 LocalShadowScale();   // the player's setting
void CountStep(s32 step);
// The vfx work done (ounce_Diagnostics.cpp): the log shows each count at 1, 10, 100, ...
enum class VfxCount : s32 { EmitterSetCreated, EmitterSetDrawn, RendererDrawn, ParticlesDrawn, StripesDrawn, ComputeQueued };
void CountVfx(VfxCount count, s64 amount = 1, const char* pEffect = nullptr);   // pEffect: the emitter set's name
void DeviationRan(const char* pId);   // the first time a path tagged OUNCE_DEVIATION runs (engine_Deviation.h)
void NameJobList(const void* pKeyRecord);
void InlinePassNote(const void* pKey, void* pHolder, u32 isViewPass);
void Fatal(const char* pMessage);

}  // namespace engine
