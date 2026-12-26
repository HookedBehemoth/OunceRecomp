#pragma once
// A model resource: a model file's objects, its memory and its textures (0x2e0 bytes; gsys::ModelResource::Destruct is its
// destructor, slot 0 of its table, model_resource_delete the deleting one)

#include "engine/engine_Boundary.h"
#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_TexResMgr.h"
#include "gsys/gsys_ModelAnims.h"
#include "nn/os/os_Mutex.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_OffsetList.h"
#include "sead/sead_SafeString.h"

namespace gsys {

struct ModelResource;

/// PictureSettings::options
enum class PictureSettingsOption : u16 {
    None = 0,
    AntiAliasingEachFrame = 1u << 4,   // the resources' samplers take antiAliasing in each frame, not after a change only
    Made = 7,
};
NN_UTIL_ENUM_FLAGS(PictureSettingsOption)

/// PictureSettings::listChanges: what of the debug menu's list of the resources is to be done again (f_809404d0)
enum class PictureSettingsListChange : u32 {
    None = 0,
    Order = 1u << 1,
    Names = 1u << 2,
    Delayed = 1u << 4,   // thirty frames later (listDelay)
};
NN_UTIL_ENUM_FLAGS(PictureSettingsListChange)

/// The picture settings: the model resources are listed in it
struct PictureSettings {
    /// A part of a name the debug menu's list looks for
    struct NameFilter {
        u8 isChanged;                  // +0x00
        sead::FixedSafeString<0x20> name;   // +0x08
    };
    static_assert(sizeof(NameFilter) == 0x38);

    const void* pVirtuals;                       // +0x00: the image's
    u16 changes;                                 // +0x08: a bit per setting changed
    PictureSettingsOption options;               // +0x0a
    u16 listChoices;                             // +0x0c: which of the values below the menu's list gives the resources
    u8 reserved0e[2];
    s32 listOrder;                               // +0x10: what the resources are sorted by (0..5)
    s32 nextResourceId;                          // +0x14: ModelResource's +0x2d8
    sead::OffsetList<ModelResource> resources;   // +0x18
    sead::OffsetList<ModelResource> newResources;   // +0x30: those whose set-up is not finished
    u8 listDelay;                                // +0x48: the frames until the menu's list changes
    u8 reserved49[3];
    PictureSettingsListChange listChanges;       // +0x4c
    nn::os::MutexType mutex;                     // +0x50
    sead::Heap* pDebugHeap;                      // +0x70
    sead::Heap* pMemoryHeap;                     // +0x78: the models' memory pools' (f_80f5b720), null without
    sead::Buffer<agl::GPUMemBlockBase> memories; // +0x80: the pools', a MiB each
    u64 reserved90;                              // (from here to antiAliasing: cleared when made; no reader in the game)
    u32 reserved98;
    u8 reserved9c[4];
    u64 reserveda0[2];
    u8 antiAliasing;                             // +0xb0 (the name is a guess)
    u8 reservedb1[7];
    nn::os::MutexType reservedb8;                // (from here to the filters: as made; no reader in the game)
    u32 reservedd8;
    u8 reserveddc[4];
    u64 reservede0;
    u32 reservede8;
    u32 reservedec;
    u64 reservedf0;
    nn::os::MutexType reservedf8;
    u32 reserved118;
    u8 reserved11c[4];
    u64 reserved120[3];
    agl::GPUMemBlockBase reserved138;
    NameFilter nameFilters[8];                   // +0x178
    s32 minCount;                                // +0x338: the menu's list's values, by listChoices
    f32 distances[2];                            // +0x33c
    s32 listValue;                               // +0x344

    /// Made in its memory: no resources, no pools (f_80d31c60)
    void Construct();
};
static_assert(sizeof(PictureSettings) == 0x348);
static_assert(NN_OFFSETOF(PictureSettings, options) == 0x0a);
static_assert(NN_OFFSETOF(PictureSettings, newResources) == 0x30);
static_assert(NN_OFFSETOF(PictureSettings, listChanges) == 0x4c);
static_assert(NN_OFFSETOF(PictureSettings, pDebugHeap) == 0x70);
static_assert(NN_OFFSETOF(PictureSettings, memories) == 0x80);
static_assert(NN_OFFSETOF(PictureSettings, reserved138) == 0x138);
static_assert(NN_OFFSETOF(PictureSettings, nameFilters) == 0x178);
static_assert(NN_OFFSETOF(PictureSettings, minCount) == 0x338);
static_assert(NN_OFFSETOF(PictureSettings, changes) == 0x08);
static_assert(NN_OFFSETOF(PictureSettings, resources) == 0x18);
static_assert(NN_OFFSETOF(PictureSettings, mutex) == 0x50);
static_assert(NN_OFFSETOF(PictureSettings, antiAliasing) == 0xb0);
/// The engine's
extern PictureSettings* s_pPictureSettings;

/// What the resource's end tells the observer at +0x98
struct ModelResourceEndArg {
    const agl::ResFileTex* pResFile;   // +0x00
    ModelResource* pResource;          // +0x08
};

// (the three classes' vtables are not labelled: their slots as gsys::ModelResource::Destruct calls them)

/// An option's name or choice
struct ShapeOptionText {
    const char* pText = nullptr;   // +0x00
    u64 length = 0;                // +0x08
};
static_assert(sizeof(ShapeOptionText) == 0x10);

/// Choices of a shading model's dynamic options, by name
struct ShapeOptionList {
    static constexpr s32 Max = 32;
    const void* pVirtuals = nullptr;          // +0x000: engine::pShapeOptionListVirtuals
    s32 count = 0;                            // +0x008
    ShapeOptionText names[Max] = {};          // +0x010
    ShapeOptionText choices[Max] = {};        // +0x210
};
static_assert(sizeof(ShapeOptionList) == 0x410);
static_assert(NN_OFFSETOF(ShapeOptionList, choices) == 0x210);

/// What the observer is told of a shape's pass slot before its program is chosen
struct ShapeOptionArg {
    ShapeOptionList* pOptions;                // +0x00: the choices it adds
    ModelResourceModel* pModel;               // +0x08
    const MaterialResource* pMaterial;        // +0x10
    ShapeResource* pShape;                    // +0x18
    s32 slot;                                 // +0x20
    u32 reserved24;                           // +0x24: 1
};
static_assert(sizeof(ShapeOptionArg) == 0x28);

/// An observer of a resource (the game's object)
struct GUEST_CLASS() ModelResourceObserver {
    GUEST_VIRTUAL(0x8) void OnResourceEnd(const ModelResourceEndArg& arg);
    /// (the classes seen leave it empty)
    GUEST_VIRTUAL(0x10) void OnSlotOptions(ShapeOptionArg& arg);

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
    u8 reserved010[8];
    MaterialResource* pMaterials;          // +0x018: by the material's index in the file
    u8 reserved020[0x38 - 0x20];
    ModelAutoAnims autoAnims;              // +0x038: the animations its units play by themselves
    u8 reserved3d0[0x3f0 - 0x3d0];             // +0x3d0: its file's name first
    u32 blockPoolExtra;                    // +0x3f0: added to a unit's blocks' least pool size (meaning unknown)
    u8 reserved3f4[4];
    nn::os::MutexType mutex;               // +0x3f8: its units' list's
    sead::OffsetList<ModelUnit> units;     // +0x418: the units made of it
};
static_assert(NN_OFFSETOF(ModelResourceModel, pMaterials) == 0x18);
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
    u8 reserved2d8[4];
    u8 cacheCount;                         // +0x2dc: an entry's binding caches, one for each copy (ShapeResource::cacheCount)
    u8 reserved2dd[3];

    /// The resource's end: taken out of the list, its textures given back to the texture
    /// manager, the listener told, its objects and memory ended
    GUEST_REPLACE() void Destruct();
};
static_assert(NN_OFFSETOF(ModelResource, partCount) == 0x78);
static_assert(NN_OFFSETOF(ModelResource, pObserver) == 0x98);
static_assert(NN_OFFSETOF(ModelResource, memory) == 0xe0);
static_assert(NN_OFFSETOF(ModelResource, secondMemory) == 0x120);
static_assert(NN_OFFSETOF(ModelResource, pUnk280Virtuals) == 0x280);
static_assert(NN_OFFSETOF(ModelResource, flags2ac) == 0x2ac);
static_assert(NN_OFFSETOF(ModelResource, mutex) == 0x2b8);
static_assert(NN_OFFSETOF(ModelResource, cacheCount) == 0x2dc);
static_assert(sizeof(ModelResource) == 0x2e0);

// ---- the file's own (nn::g3d's ResFile, not ported) ----

/// The texture count of the file's "textures.bntx", 0 without one
GUEST_CALL() u32 GetBntxTextureCount(const agl::ResFileTex* pResFile);
/// The file's textures unregistered and their memory finalized
GUEST_CALL() void FinalizeResFileTextures(const agl::ResFileTex* pResFile);
/// The file's models and animations cleaned up (nn::g3d's ResFile::Cleanup)
GUEST_CALL() void CleanupResFile(const agl::ResFileTex* pResFile);
/// A skeletal animation's binding undone: the memory of its baked curves, to be deleted (null for none)
GUEST_CALL() void* ReleaseSkeletalAnim(u8* pAnim);

}  // namespace gsys
