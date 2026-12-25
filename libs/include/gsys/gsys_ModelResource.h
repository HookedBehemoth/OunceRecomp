#pragma once
// A model resource: a model file's objects, its memory and its textures (0x2e0 bytes; model_resource_destruct is its
// destructor, slot 0 of its table, model_resource_delete the deleting one)

#include "engine/engine_Boundary.h"
#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_TexResMgr.h"
#include "gsys/gsys_ModelAnims.h"
#include "nn/os/os_Mutex.h"
#include "sead/sead_OffsetList.h"

namespace gsys {

struct ModelResource;

/// The picture settings: the model resources are listed in it
struct PictureSettings {
    u8 reserved00[8];
    u16 changes;                                 // +0x08: a bit per setting changed
    u8 reserved0a[0x18 - 0xa];
    sead::OffsetList<ModelResource> resources;   // +0x18
    u8 reserved30[0x50 - 0x30];
    nn::os::MutexType mutex;                     // +0x50
    u8 reserved70[0xb0 - 0x70];
    u8 antiAliasing;                             // +0xb0 (the name is a guess)
};
static_assert(NN_OFFSETOF(PictureSettings, changes) == 0x08);
static_assert(NN_OFFSETOF(PictureSettings, resources) == 0x18);
static_assert(NN_OFFSETOF(PictureSettings, mutex) == 0x50);
static_assert(NN_OFFSETOF(PictureSettings, antiAliasing) == 0xb0);
/// The engine's
__attribute__((weak)) extern PictureSettings* const s_pPictureSettings;

/// What the resource's end tells the observer at +0x98
struct ModelResourceEndArg {
    const agl::ResFileTex* pResFile;   // +0x00
    ModelResource* pResource;          // +0x08
};

// (the three classes' vtables are not labelled: their slots as model_resource_destruct calls them)

/// An observer of a resource's end (the game's object; its second virtual is called)
struct GUEST_CLASS() ModelResourceObserver {
    GUEST_VIRTUAL(0x8) void OnResourceEnd(const ModelResourceEndArg& arg);

    const void* pVtable;
};

/// An object the resource made, ended through its first virtual
struct GUEST_CLASS() ModelResourceObject {
    GUEST_VIRTUAL(0x0) void Destruct();

    const void* pVtable;
};

struct ModelUnit;

/// One of the resource's model objects (0x430 bytes, one for each model of the file; its model's pUserPtr)
struct ModelResourceModel : ModelResourceObject {
    ModelResource* pResource;              // +0x008: the resource it is of
    u8 reserved010[0x38 - 0x10];
    ModelAutoAnims autoAnims;              // +0x038: the animations its units play by themselves
    u8 reserved3d0[0x3f0 - 0x3d0];             // +0x3d0: its file's name first
    u32 blockPoolExtra;                    // +0x3f0: added to a unit's blocks' least pool size (meaning unknown)
    u8 reserved3f4[4];
    nn::os::MutexType mutex;               // +0x3f8: its units' list's
    sead::OffsetList<ModelUnit> units;     // +0x418: the units made of it
};
static_assert(NN_OFFSETOF(ModelResourceModel, autoAnims) == 0x38);
static_assert(NN_OFFSETOF(ModelResourceModel, blockPoolExtra) == 0x3f0);
static_assert(NN_OFFSETOF(ModelResourceModel, mutex) == 0x3f8);
static_assert(NN_OFFSETOF(ModelResourceModel, units) == 0x418);
static_assert(sizeof(ModelResourceModel) == 0x430);

/// One of its parts (0x38 bytes)
struct ModelResourcePart : ModelResourceObject {
    u8 reserved08[0x38 - 0x8];
};
static_assert(sizeof(ModelResourcePart) == 0x38);

struct ModelResource {
    enum Flag : u8 {
        Flag_UnitSetting = 1u << 1,    // a setting its units take (SetupUnitFlag::ModelSetting; meaning unknown)
        Flag_TexturesHeld = 1u << 6,   // its textures are held in the texture manager
    };

    const void* pVirtuals;                 // +0x000: engine::pModelResourceVirtuals
    const void* pSecondVirtuals;           // +0x008: engine::pModelResourceSecondVirtuals
    const agl::ResFileTex* pResFile;       // +0x010
    ModelResourceModel* pModels;           // +0x018
    u8 reserved020[0x78 - 0x20];
    s32 partCount;                         // +0x078
    u8 reserved07c[4];
    ModelResourcePart* pParts;             // +0x080
    u64 unk088;
    void* pUnk090;                         // +0x090: freed with +0x88 cleared
    ModelResourceObserver* pObserver;      // +0x098
    const void* pUnk0a0Virtuals;           // +0x0a0
    void* pUnk0a8;                         // +0x0a8: deleted with the size 1
    u8 reserved0b0[0xc0 - 0xb0];
    const void* pUnk0c0Virtuals;           // +0x0c0
    void* pUnk0c8;                         // +0x0c8: deleted with the size 1
    u8 reserved0d0[0xe0 - 0xd0];
    agl::GPUMemBlockBase memory;           // +0x0e0
    agl::GPUMemBlockBase secondMemory;     // +0x120
    u8 unk160[0x280 - 0x160];              // +0x160: its destructor (f_8021d670) is empty
    const void* pUnk280Virtuals;           // +0x280
    const void* pUnk288Virtuals;           // +0x288
    u8 reserved290[0x2ac - 0x290];
    u8 flags2ac;                           // +0x2ac: Flag_*
    u8 reserved2ad[0x2b8 - 0x2ad];
    nn::os::MutexType mutex;               // +0x2b8
    u8 reserved2d8[0x2e0 - 0x2d8];

    /// The resource's end (model_resource_destruct): taken out of the list, its textures given back to the texture
    /// manager, the listener told, its objects and memory ended
    GUEST_REPLACE(model_resource_destruct) void Destruct();
};
static_assert(NN_OFFSETOF(ModelResource, partCount) == 0x78);
static_assert(NN_OFFSETOF(ModelResource, pObserver) == 0x98);
static_assert(NN_OFFSETOF(ModelResource, memory) == 0xe0);
static_assert(NN_OFFSETOF(ModelResource, secondMemory) == 0x120);
static_assert(NN_OFFSETOF(ModelResource, pUnk280Virtuals) == 0x280);
static_assert(NN_OFFSETOF(ModelResource, flags2ac) == 0x2ac);
static_assert(NN_OFFSETOF(ModelResource, mutex) == 0x2b8);
static_assert(sizeof(ModelResource) == 0x2e0);

// ---- the file's own (nn::g3d's ResFile, not ported) ----

/// The texture count of the file's "textures.bntx", 0 without one
GUEST_CALL(res_file_bntx_texture_count) u32 GetBntxTextureCount(const agl::ResFileTex* pResFile);
/// The file's textures unregistered and their memory finalized
GUEST_CALL(res_file_textures_finalize) void FinalizeResFileTextures(const agl::ResFileTex* pResFile);
/// The file's models and animations cleaned up (nn::g3d's ResFile::Cleanup)
GUEST_CALL(res_file_cleanup) void CleanupResFile(const agl::ResFileTex* pResFile);
/// A skeletal animation's binding undone: the memory of its baked curves, to be deleted (null for none)
GUEST_CALL(res_skeletal_anim_release) void* ReleaseSkeletalAnim(u8* pAnim);

}  // namespace gsys
