#pragma once
// The game's functions that hrhost calls itself, inside the libs functions it defines (game_*.cpp, spine_blocks.cpp): a
// constant argument, or a step of several. GUEST_CALL declarations: their bodies are the boundary's (docs/boundary.md)

#include "engine/engine_Boundary.h"
#include "nn/types.h"

// (by reference and pointer only: each file that calls one includes the class it passes)
namespace agl {
struct DrawHolder;
}
namespace game {
struct AtkRippleParam;
}
namespace gsys {
struct UpscaleNetwork;
struct UpscaleArguments;
}
namespace sead {
class Heap;
}

namespace hrhost::guest {

// ---- gsys (game_post_effects.cpp)
GUEST_CALL(ndsr_network_run_kind3) void RunUpscaleNetworkLight(gsys::UpscaleNetwork* pNetwork, void* pCommands, const gsys::UpscaleArguments& arguments);
GUEST_CALL(sky_model_draw) void DrawSkyModel(void* pDraw, agl::DrawHolder& holder, const void* pMatrix, void* pModel, u32 kind);

// ---- agl's memory pool and the texture heap (game_texture.cpp): pPool is agl's pool object, pGfxPool nn::gfx's
GUEST_CALL(agl_memory_pool_construct) void ConstructMemoryPool(void* pPool);
GUEST_CALL(agl_memory_pool_create) void CreateMemoryPool(void* pPool, u64 size, void* pMemory, void* pPart, u32 property);
GUEST_CALL(agl_memory_pool_bind_context) void BindMemoryPool(void* pPool, void* pGfxPool);
GUEST_CALL(gfx_memory_pool_finalize_b) void FinalizeMemoryPool(void* pPool);
GUEST_CALL(agl_memory_pool_destruct) void DestroyMemoryPool(void* pPool);
GUEST_CALL(sead_disposer_construct) void ConstructDisposer(void* pDisposer, sead::Heap* pHeap, u32 kind);

// ---- the game data's flags (spine.cpp gsys::GetGameDataBool): pOut a byte, the result's lowest bit whether it was found
GUEST_CALL(gamedata_get_bool) u32 GetGameDataBool(const void* pTable, u8* pOut, u32 hash);

// ---- the resource system (game_resource.cpp)
GUEST_CALL(resource_mgr_update) u32 UpdateResourceMgr(void* pMgr);
GUEST_CALL(heap_operator_new_array_heap_nothrow) void* NewArray(usize size, sead::Heap* pHeap, s32 alignment);

// ---- the player's attacks on water (spine_blocks.cpp)
GUEST_CALL(player_atk_ripple_velocity_scale) const f32* GetAtkRippleVelocityScale(const game::AtkRippleParam& param);

}  // namespace hrhost::guest
