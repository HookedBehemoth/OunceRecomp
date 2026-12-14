#pragma once

#include "engine/engine_Boundary.h"
#include <cstddef>

#include "nn/util/util_BinaryFormat.h"

namespace nn::gfx {

/// A texture file (BNTX) in memory: the binary file header, then its texture container ('NX  '): the count of the
/// textures and the table of their descriptions (the pointers relocated with the rest of the file)
struct ResTextureFile {
    nn::util::BinaryFileHeader fileHeader;
    u32 containerSignature;
    u32 textureCount;
    const void* const* ppTextureInfos;

    /// The file at pFile, relocated the first time (its relocation table applied, the header marked relocated)
    GUEST_REPLACE(gfx_res_texture_file) static ResTextureFile* ResCast(void* pFile);

    const void* GetTextureInfo(s32 index) const { return ppTextureInfos[index]; }
};
static_assert(NN_OFFSETOF(ResTextureFile, containerSignature) == 0x20);
static_assert(NN_OFFSETOF(ResTextureFile, textureCount) == 0x24);
static_assert(NN_OFFSETOF(ResTextureFile, ppTextureInfos) == 0x28);

}  // namespace nn::gfx
