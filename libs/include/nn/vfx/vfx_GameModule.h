#pragma once

#include "nn/types.h"

namespace nn::vfx {

class ModulePrimitive;
struct RenderInfo;

/// A renderer's module. Its class is the game's: the functions are called through the game's table, only here
class GameModule {
public:
    /// The mesh it makes, or null. It keeps its mesh from one call to the next
    ModulePrimitive* FindPrimitive(RenderInfo& info);
    /// The number of instances to draw instead
    s32 ModifyInstanceCount(s32 count, RenderInfo& info);

private:
    enum Function : usize {
        Function_FindPrimitive = 110,
        Function_ModifyInstanceCount = 111,
    };
    void* GetCode(Function function) const { return m_ppFunctions[function]; }

    void* const* m_ppFunctions = nullptr;
    u8 m_Events[8] = {};
};
static_assert(sizeof(GameModule) == 0x10);

}  // namespace nn::vfx
