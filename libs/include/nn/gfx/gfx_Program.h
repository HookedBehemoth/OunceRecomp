#pragma once

#include "nn/types.h"

namespace vk {
struct Program;   // (libs/include/vk/gpu_object_api.h)
}

namespace nn::gfx {

/// A stage of a program: its code's GPU address and its control section
struct ShaderStageCode {
    u64 codeAddress = 0;
    const void* pControl = nullptr;
};
static_assert(sizeof(ShaderStageCode) == 0x10);

/// A program, in the room that the engine's classes have for one. The object whose room it is owns it: who made the program
/// there ends it there, and before the stages' code goes. It is never copied; a list that binds it keeps what it needs
class Program {
public:
    Program() = default;
    Program(const Program&) = delete;
    Program& operator=(const Program&) = delete;

    /// A program of the stages (6 at most, else none is made and false). What the room held is not looked at: the game leaves
    /// it as the heap gave it, so a program that is there is ended first
    bool Create(s32 count, const ShaderStageCode* pStages);
    void Destroy();
    vk::Program* Get() const { return m_pProgram; }

private:
    vk::Program* m_pProgram = nullptr;
    u8 m_Reserved08[0xa0 - 0x08] = {};
};
static_assert(sizeof(Program) == 0xa0);

}  // namespace nn::gfx
