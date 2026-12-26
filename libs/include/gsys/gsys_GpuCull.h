#pragma once

#include "agl/agl_DrawContext.h"
#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_Env.h"
#include "nn/os/os_Mutex.h"

namespace gsys {

/// The culling of instances on the GPU: the groups drawn this frame are written to a list, and some of the others
struct GpuCull {
    struct Group {
        nn::os::MutexType mutex;     // +0x00
        u64 first = 0;               // +0x20: as the list has it
        u32 second = 0;              // +0x28
        s32 instanceCount = 0;       // +0x2c
        s64 lastFrame = 0;           // +0x30: when it was drawn
    };
    static_assert(NN_OFFSETOF(Group, first) == 0x20);
    static_assert(NN_OFFSETOF(Group, instanceCount) == 0x2c);
    static_assert(sizeof(Group) == 0x38);

    struct Program {
        u8 reserved00[8] = {};
        const agl::ShaderProgramVariations* pVariations = nullptr;   // +0x08
    };
    static_assert(NN_OFFSETOF(Program, pVariations) == 0x08);

    /// What it is given: the depth of the view and the sampler of its mips
    struct Input {
        agl::TextureSampler* pTextureA = nullptr;
        agl::TextureSampler* pTextureB = nullptr;
        RmViewRecord* pView = nullptr;
    };

    static constexpr s32 OptionCount = 4;

    u8 reserved000[8] = {};
    agl::ShaderStorageBlock results;     // +0x008: a storage block
    u8 reserved098[0xd0 - 0x98] = {};
    s32 groupCount = 0;                  // +0x0d0
    u8 reserved0d4[4] = {};
    Group* pGroups = nullptr;            // +0x0d8
    s64 frame = 0;                       // +0x0e0
    u8 reserved0e8[4] = {};
    s32 cursor = 0;                      // +0x0ec: where the next frame's list begins
    agl::ShaderStorageBlock list;        // +0x0f0: a storage block
    agl::ShaderStorageBlock counts;      // +0x180: a storage block
    const Program* pProgram = nullptr;   // +0x210
    u8 optionValues[OptionCount] = {};   // +0x218
    u8 reserved21c[0x2a0 - 0x21c] = {};
    agl::UniformBlock values;            // +0x2a0: a uniform block
    u8 isOn = 0;                         // +0x328: 1

    /// (light_probe_interpolator_dispatch)
    void Dispatch(agl::DrawHolder& holder, const Input& input);

private:
    u32 WriteList();
};
static_assert(NN_OFFSETOF(GpuCull, results) == 0x8);
static_assert(NN_OFFSETOF(GpuCull, groupCount) == 0xd0);
static_assert(NN_OFFSETOF(GpuCull, pGroups) == 0xd8);
static_assert(NN_OFFSETOF(GpuCull, cursor) == 0xec);
static_assert(NN_OFFSETOF(GpuCull, list) == 0xf0);
static_assert(NN_OFFSETOF(GpuCull, counts) == 0x180);
static_assert(NN_OFFSETOF(GpuCull, pProgram) == 0x210);
static_assert(NN_OFFSETOF(GpuCull, optionValues) == 0x218);
static_assert(NN_OFFSETOF(GpuCull, values) == 0x2a0);
static_assert(NN_OFFSETOF(GpuCull, isOn) == 0x328);

}  // namespace gsys
