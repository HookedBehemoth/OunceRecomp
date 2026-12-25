#pragma once

#include "engine/engine_Boundary.h"
#include "engine/engine_Resource.h"
#include "nn/types.h"

namespace agl {
class ShaderStorageBlock;
}  // namespace agl
namespace sead {
class Heap;
}  // namespace sead

namespace gsys {

struct FoliageNameArray;   // gsys_FoliageParam.h

// ---- The foliage load's resource bindings (vegetation_res_lists_load) -----------------------------------------------
//
// The load asks for its files through a batch of bindings it keeps on its stack: a reference (8 bytes, in the
// manager's lists or made in a heap) takes a node of the batch, the node an entry, and the entry's binder asks the
// resource system for the file by its path. The entries are shared by path and counted; the nodes are let go one by one.

// A counted resource of the engine's (its name at +0x38, the resource at +0x150, the count at +0x164): the stage's
// parameter resource is one (GameBancParamResource), released the same way
template <typename T>
struct FoliageResHandle {
    u8 reserved000[0x150] = {};
    const T* pResource = nullptr;   // +0x150
    u8 reserved158[0x164 - 0x158] = {};
    u32 refCount = 0;               // +0x164
};
static_assert(NN_OFFSETOF(FoliageResHandle<void>, pResource) == 0x150);
static_assert(NN_OFFSETOF(FoliageResHandle<void>, refCount) == 0x164);

struct FoliageResBatch;
struct FoliageResBindNode;

// What a binder asks for: kind 1, a path
struct FoliageResPath {
    static constexpr u8 Kind_Path = 1;

    u8 kind = Kind_Path;            // +0x0
    u8 reserved01 = 0;
    u8 pad02[6] = {};
    const char* pPath = nullptr;    // +0x8
};
static_assert(sizeof(FoliageResPath) == 0x10);

// The engine's binder of a resource (0x20 bytes): its ticket while the file loads, then the resource
struct FoliageResBinder {
    // The load of the path asked for, unless the binder holds a resource already (f_801b4870)
    GUEST_CALL(res_binder_request) void Request(const FoliageResPath& path);
    // Waits for the ticket of a binder that loads, then makes the resource's load final (f_801ac7e0)
    GUEST_CALL(res_binder_wait) void Wait();

    u32 state = 0;                                // +0x00
    u32 reserved04 = 0;
    void* pTicket = nullptr;                      // +0x08
    u64 reserved10 = 0;
    FoliageResHandle<void>* pHandle = nullptr;    // +0x18: the resource, once loaded
};
static_assert(NN_OFFSETOF(FoliageResBinder, pHandle) == 0x18);
static_assert(sizeof(FoliageResBinder) == 0x20);

// An entry of the batch (0x30 bytes): the nodes that hold it, and its binder
struct FoliageResBindEntry {
    s32 refCount = 0;           // +0x00
    u32 reserved04 = 0;
    u64 unk08 = 0;              // +0x08: cleared when the first node takes the entry
    FoliageResBinder binder;    // +0x10
};
static_assert(NN_OFFSETOF(FoliageResBindEntry, binder) == 0x10);
static_assert(sizeof(FoliageResBindEntry) == 0x30);

// A reference to a bound resource: its node of the batch
struct FoliageResRef {
    FoliageResBindNode* pNode = nullptr;
};
static_assert(sizeof(FoliageResRef) == 0x8);

// A node of the batch (0x18 bytes): the reference it belongs to, its entry
struct FoliageResBindNode {
    // The node let go: its entry's count down (the last one waits for the entry's ticket and releases its resource),
    // the node back to the batch (f_80a6a7c0)
    GUEST_CALL(res_bind_node_release) void Release();

    FoliageResRef* pOwner = nullptr;          // +0x00
    FoliageResBindEntry* pEntry = nullptr;    // +0x08
    FoliageResBatch* pBatch = nullptr;        // +0x10
};
static_assert(sizeof(FoliageResBindNode) == 0x18);

// The batch (0x23a60 bytes, on the load's stack): 0x500 nodes, entries, items and the ring of the free entries
struct FoliageResBatch {
    static constexpr u32 Capacity = 0x500;
    static constexpr u32 ItemSize = 0x28;

    // Its arrays and rings made empty (f_80fd72f0), and let go: the entries' tickets waited for and their resources
    // released (f_8071d890)
    GUEST_CALL(res_bind_batch_init) void Init();
    GUEST_CALL(res_bind_batch_finalize) void Finalize();

    // The reference takes a node (it keeps its own) and the node a free entry; the entry's first node asks for the
    // path
    void Bind(FoliageResRef* pRef, const FoliageResPath& path);

    u32 nodeUsed = 0;                           // +0x00: counts past the capacity
    u32 pad04 = 0;
    u32 nodeCapacity = 0;                       // +0x08
    u32 pad0c = 0;
    FoliageResBindNode* pNodes = nullptr;       // +0x10
    u32 entryCount = 0;                         // +0x18
    u32 pad1c = 0;
    FoliageResBindEntry* pEntries = nullptr;    // +0x20
    u64 reserved28 = 0;
    u8* pItems = nullptr;                       // +0x30
    u8* pFreeItem = nullptr;                    // +0x38: the first free item (ItemSize bytes, each the next's address)
    u32 reserved40 = 0;
    u32 itemCount = 0;                          // +0x44
    u16* pFreeEntries = nullptr;                // +0x48: a ring of the free entries' indices
    s32 freeCapacity = 0;                       // +0x50
    s32 freeHead = 0;                           // +0x54
    s32 freeCount = 0;                          // +0x58
    u32 pad5c = 0;
    FoliageResBindNode nodes[Capacity];         // +0x60
    FoliageResBindEntry entries[Capacity];      // +0x7860
    u8 items[Capacity][ItemSize];               // +0x16860
    u16 freeEntries[Capacity];                  // +0x23060
};
static_assert(NN_OFFSETOF(FoliageResBatch, pFreeEntries) == 0x48);
static_assert(NN_OFFSETOF(FoliageResBatch, freeCount) == 0x58);
static_assert(NN_OFFSETOF(FoliageResBatch, entries) == 0x7860);
static_assert(NN_OFFSETOF(FoliageResBatch, freeEntries) == 0x23060);
static_assert(sizeof(FoliageResBatch) == 0x23a60);

// A list resource of the manager (0x30 bytes): the list's file, its items' files, the list's parameter array (its
// items' paths) and the items' resources
template <typename T>
struct FoliageResList {
    FoliageResRef* pRef = nullptr;              // +0x00: made in the load's work heap
    s32 refCount = 0;                           // +0x08
    u32 pad0c = 0;
    FoliageResRef* pRefs = nullptr;             // +0x10
    const FoliageNameArray* pItems = nullptr;   // +0x18: the items' paths
    s32 itemCount = 0;                          // +0x20
    u32 pad24 = 0;
    FoliageResHandle<T>** ppItems = nullptr;    // +0x28
};
static_assert(NN_OFFSETOF(FoliageResList<void>, pItems) == 0x18);
static_assert(NN_OFFSETOF(FoliageResList<void>, ppItems) == 0x28);
static_assert(sizeof(FoliageResList<void>) == 0x30);

// A file of a parameter list: its reference, the hash of its name's stem
struct FoliageResFileRef {
    FoliageResRef ref;    // +0x0
    u32 key = 0;          // +0x8
    u32 pad0c = 0;
};
static_assert(sizeof(FoliageResFileRef) == 0x10);

// A list of the files of a folder (0x30 bytes): each file's handle and the hash of its name (the node trees)
struct FoliageFileList {
    struct File {
        engine::res::Handle handle;   // +0x00
        u32 key = 0;                  // +0x28
        u32 pad2c = 0;
    };
    static_assert(sizeof(File) == 0x30);

    // The folder's files found and asked for, with the heap (f_8037f030); their handles unloaded (kept: left to a
    // later load of the same files) and the list let go (f_801a9790)
    GUEST_CALL(res_file_list_load) void Load(sead::Heap* pHeap);
    GUEST_CALL(res_file_list_release) void Release(bool keep);

    const char* pFolder = nullptr;      // +0x00
    const char* pExtension = nullptr;   // +0x08
    const char* pResFolder = nullptr;   // +0x10
    const char* pResSuffix = nullptr;   // +0x18
    s32 fileCount = 0;                  // +0x20
    u32 pad24 = 0;
    File* pFiles = nullptr;             // +0x28
};
static_assert(NN_OFFSETOF(FoliageFileList, fileCount) == 0x20);
static_assert(sizeof(FoliageFileList) == 0x30);

struct VegetationManager;

// The impostor info file's records written to the node tree's member (a ShootBranch's when isBranch); false when the
// file is not of version 2 (f_80cb2690)
GUEST_CALL(vegetation_impostor_info_pack) bool PackImpostorInfo(agl::ShaderStorageBlock* const* ppNodeTree,
                                                                 VegetationManager* pManager,
                                                                 engine::res::BinaryResource* pInfo, s32 member,
                                                                 bool isBranch);
// A list's parameter array, its own or inherited (f_82c19a20 and the others: the same function for each list class)
GUEST_CALL(vegetation_undergrowth_list_items) const FoliageNameArray* GetUndergrowthListItems(const void* pList);
GUEST_CALL(vegetation_stone_list_items) const FoliageNameArray* GetStoneListItems(const void* pList);
GUEST_CALL(vegetation_moss_list_items) const FoliageNameArray* GetMossListItems(const void* pList);
GUEST_CALL(vegetation_turf_list_items) const FoliageNameArray* GetTurfListItems(const void* pList);
GUEST_CALL(vegetation_forest_list_items) const FoliageNameArray* GetForestListItems(const void* pList);

// The type objects of the foliage's parameter classes (guarded statics of the game's, each the parameter types'
// table + 0x10 once made): the lists', their items' and the pack's parameters'
__attribute__((weak)) extern const void* s_pFoliageUndergrowthListType;   // ResShootLeafUndergrowthList
__attribute__((weak)) extern const void* s_pFoliageStoneListType;         // ResStoneList
__attribute__((weak)) extern const void* s_pFoliageMossListType;          // ResMossList
__attribute__((weak)) extern const void* s_pFoliageTurfListType;          // ResTurfList
__attribute__((weak)) extern const void* s_pFoliageForestListType;        // ResForestList
__attribute__((weak)) extern const void* s_pFoliageDefaultLeafType;       // a ResShootLeafUndergrowth
__attribute__((weak)) extern const void* s_pFoliageStoneType;
__attribute__((weak)) extern const void* s_pFoliageMossType;
__attribute__((weak)) extern const void* s_pFoliageTurfType;
__attribute__((weak)) extern const void* s_pFoliageTurfTextureType;     // a ResTurf's texture
__attribute__((weak)) extern const void* s_pFoliageTexSetType;            // a ResForest
__attribute__((weak)) extern const void* s_pFoliageBranchNodeTreeType;    // ResNodeTreeShootBranch
__attribute__((weak)) extern const void* s_pFoliageLeafNodeTreeType;      // ResNodeTreeShootLeaf
__attribute__((weak)) extern const void* s_pFoliageShootBranchType;
__attribute__((weak)) extern const void* s_pFoliageShootLeafType;
__attribute__((weak)) extern const void* s_pFoliageFlowerType;
__attribute__((weak)) extern const void* s_pFoliageLeafShapeType;         // ResShootLeafShape
__attribute__((weak)) extern const void* s_pFoliageBranchShapeType;       // ResShootBranchShape
__attribute__((weak)) extern const void* s_pFoliageShapeParamType;        // a shape's ShapeParamEx
__attribute__((weak)) extern const void* s_pFoliageModColorType;          // ResModColor
__attribute__((weak)) extern const void* s_pFoliageTextureType;           // a texture set's texture
__attribute__((weak)) extern const void* s_pFoliageTexListType;          // a texture table's list (TexList)
__attribute__((weak)) extern const void* s_pFoliageTexArrayType;          // ResTexArray

}  // namespace gsys
