#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace nn::vfx {
struct InitContext;
class ModuleResource;
}  // namespace nn::vfx

namespace gsys {

/// gsys' EmissionSettings module resource (custom module 0; its modules' vtable g_84b3ae30, made by f_80875dc0;
/// gsys_VfxEmissionSettings.cpp). Its modules put new particles on the ground below them, at a fixed height, give them
/// the actor's velocity and kill them when they fall through the ground
nn::vfx::ModuleResource* CreateVfxEmissionSettingsResource(nn::vfx::InitContext* pContext);

// ---- engine objects the module's rays go through (not ported) ----

/// Havok's world (hknpWorld), as the world's space holds it (its +0xe0)
struct GUEST_CLASS(vt_hknp_world) HknpWorld {
    /// f_817fba50: whether the body of that id is still in the world
    GUEST_VIRTUAL(0xf8) bool IsBodyValid(u64 body) const;
};

/// A space of the physics world, by the query's key: its lock, and its Havok world
struct GUEST_CLASS(vt_phys_world_space) PhysWorldSpace {
    GUEST_VIRTUAL(0x18) void Lock();     // f_81211350
    GUEST_VIRTUAL(0x20) void Unlock();   // f_81213110

    u8 reserved000[0xe0];
    HknpWorld* pHknpWorld;               // +0xe0
};
static_assert(NN_OFFSETOF(PhysWorldSpace, pHknpWorld) == 0xe0);

/// The physics system's world ([engine::pPhysicsSystem]+0xc0)
struct GUEST_CLASS(vt_phys_world) PhysWorld {
    /// f_838d01d0, f_804ea030 (the same code): the space of the key, where the lock is taken and where the bodies are
    GUEST_VIRTUAL(0x30) PhysWorldSpace* GetLockSpace(u32 key) const;
    GUEST_VIRTUAL(0x60) PhysWorldSpace* GetBodySpace(u32 key) const;
};

/// The world's ray query (its object on the stack of vfx_emission_settings_particle_init, its fields as the module fills
/// them: gsys_VfxEmissionSettings.cpp)
struct GUEST_CLASS(vt_phys_ray_query) PhysRayQuery {
    GUEST_VIRTUAL(0x20) u32 GetWorldKey() const;      // f_804e9bd0: 0
    GUEST_VIRTUAL(0x68) void Reset();                 // phys_query_reset
    GUEST_VIRTUAL(0x70) void Cast(void* pCollector);  // phys_query_cast: through the space's Havok world
    GUEST_VIRTUAL(0x78) void EndCast();               // f_81232ed0
};

/// The heap frame_heap_create makes in memory it is given (DisableIndoors' up-ray query allocates from it)
struct GUEST_CLASS(vt_query_frame_heap) QueryFrameHeap {
    GUEST_VIRTUAL(0x10) void Destroy();   // f_8387e420: its destructor
};

/// frame_heap_create: the heap in pMemory, of the info's blocks (+4 their count, +0x10 its name)
GUEST_CALL(frame_heap_create) QueryFrameHeap* CreateQueryFrameHeap(const void* pInfo, void* pMemory, u32 size);
/// shape_query_context_init (a size, at least the world's +0x22c, at most 2000), shape_query_context_end
GUEST_CALL(shape_query_context_init) void InitShapeQueryContext(void* pContext, f32 size);
GUEST_CALL(shape_query_context_end) void EndShapeQueryContext(void* pContext);
/// vfx_emission_ray_cast: a prepared query object cast; its hit byte
GUEST_CALL(vfx_emission_ray_cast) bool CastEmissionRay(void* pQuery);

/// The text xlink_emit_event is given (a buffer's {text, size} and its 0x100 bytes after them)
struct XLinkNameBuffer {
    char* pText = text;
    s32 size = sizeof text;
    char text[0x100] = {};
};
static_assert(NN_OFFSETOF(XLinkNameBuffer, text) == 0xc);

/// What xlink_emit_event fills: the effect's and the sound's XLink slot (a table, an index in it and the id the slot must
/// still hold)
struct XLinkHandles {
    s8 effectTable = -1;
    u8 reserved01 = 0;
    s16 effectIndex = -1;
    s32 effectId = 0;
    s8 soundTable = -1;
    u8 reserved09 = 0;
    s16 soundIndex = -1;
    s32 soundId = 0;
};
static_assert(sizeof(XLinkHandles) == 0x10);

/// xlink_emit_event: the XLink event of that name started by its user (mode 0 the effect, 1 the sound, 2 both)
GUEST_CALL(xlink_emit_event) void EmitXLinkEvent(void* pUser, XLinkNameBuffer* pName, XLinkHandles* pHandles, s32 mode);

}  // namespace gsys
