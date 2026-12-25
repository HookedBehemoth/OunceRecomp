#pragma once

#include "engine/engine_Boundary.h"
#include "engine/engine_Resource.h"
#include "nn/gfx/gfx_ResTextureFile.h"
#include "sead/sead_PtrArray.h"

namespace gsys {

struct BakeRecordBuffer;

/// A data element of a bake file (bake_data_element_parse; what libs' readers of it call is in gsys_BakeMaterials.h and
/// gsys_BakeRecords.h): its textures
struct BakeFileElement {
    /// The file's textures of the element's names registered and kept, those the file has; false without a file, or when
    /// the element has its textures
    GUEST_REPLACE(bake_file_element_textures_take) bool TakeTextures(const nn::gfx::ResTextureFile* pFile);

    u8 reserved00[0x60];
    sead::PtrArray<nn::gfx::ResTexture> textures;   // +0x60
    s32 textureNameCount;                           // +0x70
    const char* const* ppTextureNames;              // +0x78
    u8 reserved80[4];
    s32 recordCount;                                // +0x84
};
static_assert(NN_OFFSETOF(BakeFileElement, textures) == 0x60);
static_assert(NN_OFFSETOF(BakeFileElement, textureNameCount) == 0x70);
static_assert(NN_OFFSETOF(BakeFileElement, ppTextureNames) == 0x78);
static_assert(NN_OFFSETOF(BakeFileElement, recordCount) == 0x84);
static_assert(sizeof(BakeFileElement) == 0x88);

/// A loaded bake file (a pack with "bkdat.byaml", read by f_8069c900, and its "textures.bntx")
struct BakeFile {
    /// The textures of its elements, from the pack's texture file, which is made ready the first time; true when no element
    /// names one, false when the pack has no texture file or an element refuses it
    GUEST_REPLACE(bake_file_textures_take) bool TakeTextures(engine::res::PackResource& pack);

    u8 reserved00[0x38];
    s32 elementCount;                        // +0x38
    BakeFileElement* pElements;              // +0x40
    engine::res::PackResource* pPack;        // +0x48
    nn::gfx::ResTextureFile* pTextureFile;   // +0x50
    BakeRecordBuffer* pRecords;              // +0x58
};
static_assert(NN_OFFSETOF(BakeFile, elementCount) == 0x38);
static_assert(NN_OFFSETOF(BakeFile, pElements) == 0x40);
static_assert(NN_OFFSETOF(BakeFile, pPack) == 0x48);
static_assert(NN_OFFSETOF(BakeFile, pTextureFile) == 0x50);
static_assert(NN_OFFSETOF(BakeFile, pRecords) == 0x58);

}  // namespace gsys
