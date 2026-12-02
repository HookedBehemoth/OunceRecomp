#pragma once

#include "nn/types.h"
#include "nn/util/util_ResDic.h"

namespace nn::g3d {

/// What a shader program file's programs share: the names of their blocks, where each stage's slots lie
struct ResShadingModelData {
    static constexpr u8 NoColumn = 0xff;
    u8 reserved00[0x78] = {};                              // +0x00
    const nn::util::ResDic* pStorageBlockDic = nullptr;    // +0x78
    u8 reserved80[0x38] = {};                              // +0x80
    const u8* pStageColumns = nullptr;                     // +0xb8: a stage's column in a block's row, or NoColumn
    u8 stageCount = 0;                                     // +0xc0
    u8 reservedc1[0x3e] = {};                              // +0xc1
    u8 rowSize = 0;                                        // +0xff: the slots of a block
};
static_assert(NN_OFFSETOF(ResShadingModelData, pStorageBlockDic) == 0x78);
static_assert(NN_OFFSETOF(ResShadingModelData, pStageColumns) == 0xb8);
static_assert(NN_OFFSETOF(ResShadingModelData, rowSize) == 0xff);

/// A program of a shader file
struct ResShaderProgram {
    u8 reserved00[0x18] = {};                      // +0x00
    const u32* pStorageBlockSlots = nullptr;       // +0x18: a row of slots per block, -1 for none
    u8 reserved20[8] = {};                         // +0x20
    const ResShadingModelData* pModel = nullptr;   // +0x28

    /// The storage block's location (agl::LocationWord): the mesh stages' slots in a mesh program (f_801805a0)
    u32 FindStorageBlockLocation(const char* pName, u32 length) const;
};
static_assert(NN_OFFSETOF(ResShaderProgram, pModel) == 0x28);

}  // namespace nn::g3d
