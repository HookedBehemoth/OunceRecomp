#pragma once
// The game's functions that hrhost calls itself, inside the libs functions it defines (game_*.cpp, spine_blocks.cpp): a
// constant argument, or a step of several. GUEST_CALL declarations: their bodies are the boundary's (docs/boundary.md)

#include "engine/engine_Boundary.h"
#include "nn/types.h"

// (by reference and pointer only: each file that calls one includes the class it passes)
namespace agl {
struct DrawHolder;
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
GUEST_CALL() void RunUpscaleNetworkLight(gsys::UpscaleNetwork* pNetwork, void* pCommands, const gsys::UpscaleArguments& arguments);

// ---- agl's memory pool and the texture heap (game_texture.cpp): pPool is agl's pool object, pGfxPool nn::gfx's
GUEST_CALL() void ConstructMemoryPool(void* pPool);
GUEST_CALL() void BindMemoryPool(void* pPool, void* pGfxPool);

// ---- the game data's flags (spine.cpp gsys::GetGameDataBool): pOut a byte, the result's lowest bit whether it was found
GUEST_CALL() u32 GetGameDataBool(const void* pTable, u8* pOut, u32 hash);

// ---- the resource system (game_resource.cpp)
GUEST_CALL() u32 UpdateResourceMgr(void* pMgr);
GUEST_CALL() void* NewArray(usize size, sead::Heap* pHeap, s32 alignment);

}  // namespace hrhost::guest
