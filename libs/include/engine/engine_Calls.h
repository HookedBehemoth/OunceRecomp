#pragma once

#include "engine/engine_CallList.h"
#include "nn/types.h"

// The way from translated code into what the game still runs (engine_CallList.h)

extern "C" {
#define ENGINE_CALL(result, name, parameters, ...) result hr_engine_##name parameters;
    ENGINE_FUNCTION_LIST(ENGINE_CALL)
    ENGINE_VIRTUAL_LIST(ENGINE_CALL)
    ENGINE_SYSTEM_LIST(ENGINE_CALL)
#undef ENGINE_CALL
}

namespace engine {

#define ENGINE_CALL(result, name, parameters, ...) \
    inline result name parameters { return hr_engine_##name(__VA_ARGS__); }
ENGINE_FUNCTION_LIST(ENGINE_CALL)
ENGINE_VIRTUAL_LIST(ENGINE_CALL)
ENGINE_SYSTEM_LIST(ENGINE_CALL)
#undef ENGINE_CALL

struct Addresses {
#define ENGINE_ADDRESS(name) void* name = nullptr;
    ENGINE_ADDRESS_LIST(ENGINE_ADDRESS)
    ENGINE_OBJECT_LIST(ENGINE_ADDRESS)
#undef ENGINE_ADDRESS
    void* pImageBegin = nullptr;   // the game's image
    void* pImageEnd = nullptr;
    void* pShadowBias = nullptr;         // the same (LocalShadowManager::DrawBiasPerShape)
    void* pDebugShapeDraw = nullptr;     // the same (the debug passes')
    void* pVfxBindFunction = nullptr;    // the code that binds the engine's resources for an effect draw (gsys::BindVfxSystem)
    void* pScenePrepare = nullptr;       // the code of members of the scene that the pipeline's lists call, translated here
    void* pSceneBeforeWater = nullptr;
    void* pScenePhase = nullptr;
    void* pSceneEnd = nullptr;
    void* pSceneColorCopy = nullptr;
    void* pStaticShadowBias = nullptr;   // the code of a pass key's delegate (LocalShadowManager::DrawStaticBiasPerShape)
    // Code of the game, to compare with
    void* pCascadeJobCall = nullptr;   // the sun shadow's: a cascade's jobs called
    void* pObserverNothing = nullptr;   // function objects' functions that do nothing
    void* pVfxNothingA = nullptr;
    void* pVfxNothingB = nullptr;
    void* pDirectCameraUpdate = nullptr;   // the code of a camera whose matrix is given
    void* pNotBoundA = nullptr;   // the empty function object classes' test
    void* pNotBoundB = nullptr;
    void* pNotBoundC = nullptr;
    void* pStubShapeCount = nullptr;   // stub models' count of items
    void* pStubBlendDraw = nullptr;   // ... their draws: a blend state, and those that draw nothing
    void* pStubNothingA = nullptr;
    void* pStubNothingB = nullptr;
    void* pStubNothingC = nullptr;
    void* pStubNothingD = nullptr;
};

/// A place where the game's code and the translated code allocate the same dynamic texture
enum class TexturePlace : u32 {
#define ENGINE_PLACE(name) name,
    ENGINE_TEXTURE_PLACE_LIST(ENGINE_PLACE)
#undef ENGINE_PLACE
};

inline Addresses addresses;

/// The code pointer `index` of an object's virtual function table
inline void* GetVirtual(const void* pObject, usize index) { return (*static_cast<void* const* const*>(pObject))[index]; }

/// Whether an object's virtual function table is the one at pTable
inline bool HasVirtuals(const void* pObject, const void* pTable) { return *static_cast<const void* const*>(pObject) == pTable; }

/// Whether the object was made by the game: its virtual function table lies in the game's image
inline bool IsEngineObject(const void* pObject) {
    const auto* pTable = *static_cast<const u8* const*>(pObject);
    return pTable >= addresses.pImageBegin && pTable < addresses.pImageEnd;
}

}  // namespace engine
