// The foliage's parameter lists, resource lists and node trees read from their files, and the GPU blocks made from
// them and filled (vegetation_res_lists_load)
#include <cstring>

#include "agl/agl_DrawContext.h"
#include "agl/agl_Parameter.h"
#include "agl/agl_TextureData.h"
#include "engine/engine_Calls.h"
#include "engine/engine_Resource.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_FoliageRes.h"
#include "gsys/gsys_FoliageParam.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Hash.h"
#include "sead/sead_Heap.h"
#include "sead/sead_SafeString.h"

namespace gsys {

void FoliageResBatch::Bind(FoliageResRef* pRef, const FoliageResPath& path) {
    if (pRef->pNode == nullptr) {
        const u32 used = nodeUsed;
        if (used < nodeCapacity) {
            FoliageResBindNode* pNode = &pNodes[used];
            pNode->pBatch = this;
            pRef->pNode = pNode;
            pNode->pOwner = pRef;
        }
        nodeUsed = used + 1;
        if (pRef->pNode == nullptr) return;
    }
    FoliageResBindNode* pNode = pRef->pNode;
    FoliageResBatch* pBatch = pNode->pBatch;
    if (pBatch == nullptr) return;
    FoliageResBindEntry* pEntry = nullptr;
    if (pBatch->pFreeItem != nullptr && pBatch->freeCount != 0) {
        const s32 head = pBatch->freeHead;
        const u16 index = pBatch->pFreeEntries[head - (pBatch->freeCapacity <= head ? pBatch->freeCapacity : 0)];
        const s32 next = head + 1;
        pBatch->freeHead = next < pBatch->freeCapacity ? next : next - pBatch->freeCapacity;
        pBatch->freeCount--;
        pEntry = &pBatch->pEntries[index < pBatch->entryCount ? index : 0u];
        if (nn::os::AtomicRef<s32>(pEntry->refCount).fetch_add(1, nn::os::MemoryOrder_Relaxed) == 0) {
            pEntry->unk08 = 0;
            pEntry->binder.Request(path);
        }
    }
    pNode->pEntry = pEntry;
}

namespace {

using engine::res::BinaryResource;
using engine::res::Handle;

constexpr u32 NodeTreeRecordSize = 0x490;   // a node tree's 0x124 words
constexpr s32 NodeTreeLeafMember = 0;
constexpr s32 NodeTreeBranchMember = 1;
constexpr s32 PathBufferSize = 0x100;

template <typename T>
GameBancParamResource* AsParamResource(FoliageResHandle<T>* pHandle) {
    static_assert(NN_OFFSETOF(FoliageResHandle<T>, pResource) == NN_OFFSETOF(GameBancParamResource, pParam));
    static_assert(NN_OFFSETOF(FoliageResHandle<T>, refCount) == NN_OFFSETOF(GameBancParamResource, refCount));
    return reinterpret_cast<GameBancParamResource*>(pHandle);
}

template <typename T>
void AddRef(FoliageResHandle<T>* pHandle) {
    nn::os::AtomicRef<u32>(pHandle->refCount).fetch_add(1, nn::os::MemoryOrder_Relaxed);
}

// The last reference queues the resource's release
template <typename T>
void Release(FoliageResHandle<T>* pHandle) {
    ReleaseStageResource(AsParamResource(pHandle), s_pReleaseQueue);
}

// A slot that holds a counted resource takes another one
template <typename T>
void Assign(FoliageResHandle<T>*& slot, FoliageResHandle<void>* pHandle) {
    if (slot != nullptr) Release(slot);
    slot = reinterpret_cast<FoliageResHandle<T>*>(pHandle);
    AddRef(pHandle);
}

// The parameter object of the class (the run-time cast, against the game's type object made at its first use)
bool IsOfClass(const void* pParam, const void*& type) {
    return pParam != nullptr &&
           agl::utl::ParameterObjHeader::Of(pParam).Cast(engine::MakeTypeObject(type, engine::pParamTypeVtable)) !=
               nullptr;
}

// The resource the reference's entry bound once its load is waited for, null for none
FoliageResHandle<void>* WaitResource(const FoliageResRef& ref) {
    if (ref.pNode == nullptr || ref.pNode->pEntry == nullptr) return nullptr;
    ref.pNode->pEntry->binder.Wait();
    if (ref.pNode == nullptr || ref.pNode->pEntry == nullptr) return nullptr;
    return ref.pNode->pEntry->binder.pHandle;
}

// The bound resource when it is a parameter object of the class, counted (the caller releases it), else null
FoliageResHandle<void>* TakeResource(const FoliageResRef& ref, const void*& type) {
    FoliageResHandle<void>* pHandle = WaitResource(ref);
    if (pHandle == nullptr || !IsOfClass(pHandle->pResource, type)) return nullptr;
    AddRef(pHandle);
    return pHandle;
}

// The reference's node let go
void ReleaseRef(FoliageResRef& ref, bool clears) {
    if (ref.pNode == nullptr) return;
    ref.pNode->Release();
    if (ref.pNode == nullptr) return;
    ref.pNode->pOwner = nullptr;
    if (clears) ref.pNode = nullptr;
}

FoliageResRef& RefOf(FoliageResRef& ref) { return ref; }
FoliageResRef& RefOf(FoliageResFileRef& file) { return file.ref; }

// The references let go from the last, and their array freed
template <typename R>
void ReleaseRefs(s32& count, R*& pRefs, sead::Heap* pHeap) {
    if (pRefs == nullptr) return;
    for (s32 i = count; i > 0; i--) ReleaseRef(RefOf(pRefs[i - 1]), true);
    sead::FreeOnHeap(pRefs, pHeap);
    pRefs = nullptr;
    count = 0;
}

template <typename T>
T* Allocate(u32 count, sead::Heap* pHeap) {
    return static_cast<T*>(engine::heap_alloc(static_cast<u64>(count) * sizeof(T), pHeap, 8));
}

template <typename T>
T* AllocateCleared(u32 count, sead::Heap* pHeap) {
    T* pArray = Allocate<T>(count, pHeap);
    if (pArray != nullptr) {
        for (u32 i = 0; i < count; i++) pArray[i] = T{};
    }
    return pArray;
}

template <typename T>
u32 Clamp(u32 index, T count) {
    return index < static_cast<u32>(count) ? index : 0u;
}

// ---- The resource lists: each a list file of the items' paths --------------------------------------------------

// The list's file asked for, through a reference made in the work heap
template <typename T>
void RequestList(FoliageResBatch& batch, FoliageResList<T>& list, const char* pPath, sead::Heap* pWorkHeap) {
    auto* pRef = static_cast<FoliageResRef*>(engine::heap_alloc(sizeof(FoliageResRef), pWorkHeap, 8));
    pRef->pNode = nullptr;
    list.pRef = pRef;
    batch.Bind(pRef, FoliageResPath{FoliageResPath::Kind_Path, 0, {}, pPath});
}

// The list read once loaded: its parameter array, and its items' files asked for
template <typename T>
void LoadList(FoliageResBatch& batch, FoliageResList<T>& list, const void*& listType,
              const FoliageNameArray* (*getItems)(const void*), sead::Heap* pHeap, sead::Heap* pWorkHeap) {
    FoliageResHandle<void>* pHandle = TakeResource(*list.pRef, listType);
    if (pHandle == nullptr) return;
    if (pHandle->pResource != nullptr) {
        AddRef(pHandle);
        list.pItems = getItems(pHandle->pResource);
        Release(pHandle);
        const s32 count = list.pItems->GetCount();
        if (count > 0) {
            if (auto* ppItems = AllocateCleared<FoliageResHandle<T>*>(count, pHeap)) {
                list.itemCount = count;
                list.ppItems = ppItems;
            }
            if (auto* pRefs = AllocateCleared<FoliageResRef>(count, pWorkHeap)) {
                list.refCount = count;
                list.pRefs = pRefs;
            }
        }
        for (s32 i = 0; i < count; i++) {
            const char* pPath = list.pItems->At(i);
            batch.Bind(&list.pRefs[Clamp(i, list.refCount)], FoliageResPath{FoliageResPath::Kind_Path, 0, {}, pPath});
        }
    }
    Release(pHandle);
}

// The items' resources taken once loaded (those of the item class), then the references and the list let go
template <typename T>
void BindItems(FoliageResList<T>& list, const void*& itemType) {
    for (u32 i = 0; i < static_cast<u32>(list.itemCount); i++) {
        FoliageResHandle<void>* pHandle = TakeResource(list.pRefs[Clamp(i, list.refCount)], itemType);
        if (pHandle == nullptr) continue;
        if (pHandle->pResource != nullptr) Assign(list.ppItems[Clamp(i, list.itemCount)], pHandle);
        Release(pHandle);
    }
    ReleaseRefs(list.refCount, list.pRefs, nullptr);
    list.pItems = nullptr;
    if (list.pRef != nullptr) {
        ReleaseRef(*list.pRef, false);
        agl::DeleteObject(list.pRef, sizeof(FoliageResRef));
    }
    list.pRef = nullptr;
}

// ---- The parameter lists: the pack's files of a folder and an ending ----------------------------------------------

// The name is of the folder (it starts with the prefix) and ends with the suffix (none: any)
bool IsListFile(const char* pName, const char* pPrefix, const char* pSuffix) {
    for (; *pPrefix != '\0'; pPrefix++, pName++) {
        if (*pName != *pPrefix) return false;
    }
    if (pSuffix == nullptr || pSuffix[0] == '\0') return true;
    const s32 suffixLength = sead::SafeString(pSuffix).calcLength();
    if (suffixLength == 0) return true;
    const s32 nameLength = sead::SafeString(pName).calcLength();
    if (nameLength == 0 || nameLength < suffixLength) return false;
    return std::memcmp(pName + nameLength - suffixLength, pSuffix, static_cast<usize>(suffixLength)) == 0;
}

// The parameter file's path: "Work/", the name up to its extension, ".gyml" (each cut to the buffer as the game's
// string's copy cuts it)
void MakeParamPath(sead::FixedSafeString<PathBufferSize>& path, const char* pName) {
    char* pBuffer = path.getBuffer();
    const s32 nameLength = sead::SafeString(pName).calcLength();
    s32 dot = nameLength - 1;
    while (dot >= 0 && pName[dot] != '.') dot--;
    constexpr s32 At = 5;   // after "Work/"
    s32 length = dot >= 0 ? dot : nameLength;
    if (length >= PathBufferSize - At) length = PathBufferSize - At - 1;
    if (length > 0) {
        std::memcpy(pBuffer + At, pName, static_cast<usize>(length));
        pBuffer[At + length] = '\0';
    } else {
        length = 0;
    }
    static constexpr char Extension[] = ".gyml";
    s32 extensionLength = sizeof(Extension) - 1;
    if (length > PathBufferSize - At - 1 - extensionLength) extensionLength = PathBufferSize - At - 1 - length;
    if (extensionLength != 0) {
        std::memcpy(pBuffer + At + length, Extension, static_cast<usize>(extensionLength));
        pBuffer[At + length + extensionLength] = '\0';
    }
    path.terminate();
}

// The hash of the name's stem: the part after its last '/', without the suffix and the character before it (none:
// without its last character; shorter than that: whole)
u32 HashParamStem(const char* pName, const char* pSuffix) {
    sead::FixedSafeString<PathBufferSize> stem;
    const s32 nameLength = sead::SafeString(pName).calcLength();
    s32 slash = nameLength;
    while (slash >= 1 && pName[slash - 1] != '/') slash--;
    const char* pBase = slash >= 1 ? pName + slash : pName;
    const s32 baseLength = sead::SafeString(pBase).calcLength();
    s32 cut = -1;
    if (pSuffix != nullptr && pSuffix[0] != '\0') {
        const s32 suffixLength = sead::SafeString(pSuffix).calcLength();
        if (suffixLength != 0) cut = -(suffixLength + 1);
    }
    s32 length = baseLength + cut;
    if (length < 0) length = baseLength;
    if (length >= PathBufferSize) length = PathBufferSize - 1;
    if (length >= 1) {
        std::memcpy(stem.getBuffer(), pBase, static_cast<usize>(length));
        stem.getBuffer()[length] = '\0';
    }
    stem.terminate();
    return nn::util::CalculateMurmur3Hash32(stem.cstr(), 0u);
}

// The list's files in the pack found (two passes: counted, then asked for), its arrays made, its ids made by the
// files' stems' hashes
template <typename T>
void CollectListFiles(FoliageResBatch& batch, FoliageParamList<T>& list, Handle& pack, sead::Heap* pHeap,
                      sead::Heap* pWorkHeap) {
    pack.WaitLoad();
    pack.Update(nullptr);
    if (!pack.IsReady()) return;
    engine::res::PackResource* pArchive = engine::res::GetPackArchive(pack);
    if (pArchive == nullptr) return;
    engine::res::ThreadPackScope scope;
    scope.Enter(&pack);
    const s32 fileCount = pArchive->fileCount;
    if (fileCount > 0) {
        u32 count = 0;
        for (s32 i = 0; i != fileCount; i++) {
            sead::SafeString name;
            if (pArchive->GetFileName(&name, i) && IsListFile(name.cstr(), list.pPrefix, list.pSuffix)) count++;
        }
        if (static_cast<s32>(count) > 0) {
            if (auto* pFiles = AllocateCleared<FoliageResFileRef>(count, pWorkHeap)) {
                list.fileCount = static_cast<s32>(count);
                list.pFiles = pFiles;
            }
            if (auto* pSlots = Allocate<FoliageParamIdSlot>(count * 2, pHeap)) {
                for (u32 i = 0; i < count * 2; i++) pSlots[i].key = 0;
                list.ids.pSlots = pSlots;
                list.ids.used = 0;
                list.ids.capacity = count * 2;
            }
            if (auto* pHashes = Allocate<u32>(count, pHeap)) {
                list.shapeParamHashCount = count;
                list.pShapeParamHashes = pHashes;
            }
            if (auto* ppHandles = AllocateCleared<FoliageResHandle<T>*>(count, pHeap)) {
                list.handleCount = static_cast<s32>(count);
                list.ppHandles = ppHandles;
            }
        }
        u32 index = 0;
        for (s32 i = 0; i != fileCount; i++) {
            sead::SafeString name;
            if (!pArchive->GetFileName(&name, i) || !IsListFile(name.cstr(), list.pPrefix, list.pSuffix)) continue;
            sead::FixedSafeString<PathBufferSize> path("Work/");
            MakeParamPath(path, name.cstr());
            const u32 key = HashParamStem(name.cstr(), list.pSuffix);
            FoliageResFileRef& file = list.pFiles[Clamp(index, list.fileCount)];
            batch.Bind(&file.ref, FoliageResPath{FoliageResPath::Kind_Path, 0, {}, path.cstr()});
            file.key = key;
            list.ids.Insert(key);
            index++;
        }
    }
    if (scope.pMgr != nullptr) scope.Leave();
    scope.saved.Finalize();
}

// The files' resources (those of the parameter class) given their ids in the files' order; an id of a file whose
// resource is not one: -1. Then the files' references let go
template <typename T>
void ResolveListFiles(FoliageParamList<T>& list, const void*& type, sead::Heap* pWorkHeap) {
    u32 id = 0;
    for (u32 k = 0; static_cast<s32>(k) < list.fileCount; k++) {
        FoliageResFileRef& file = list.pFiles[Clamp(k, list.fileCount)];
        auto* pSlot =
            file.key != 0 && list.ids.capacity != 0 ? const_cast<FoliageParamIdSlot*>(list.ids.FindSlot(file.key)) : nullptr;
        FoliageResHandle<void>* pHandle = TakeResource(file.ref, type);
        if (pHandle != nullptr && pHandle->pResource != nullptr && pSlot != nullptr) {
            pSlot->value = id;
            list.pShapeParamHashes[Clamp(id, list.shapeParamHashCount)] = file.key;
            Assign(list.ppHandles[Clamp(id, list.handleCount)], pHandle);
            id++;
        } else if (pSlot != nullptr && (pHandle == nullptr || pHandle->pResource == nullptr)) {
            pSlot->value = ~0u;
        }
        if (pHandle != nullptr) Release(pHandle);
    }
    ReleaseRefs(list.fileCount, list.pFiles, pWorkHeap);
}

// ---- The impostors' info files -------------------------------------------------------------------------------------

// The file asked for, not waited for, unless the handle asked for one already (status 8)
void RequestFile(Handle& handle, const char* pPath, const engine::res::FileLoadArg& arg) {
    if (NN_UTIL_HAS_ANY(handle.flags, engine::res::HandleFlag::Requested)) {
        // (the game formats the previous and this file's paths here, for a message it does not show)
        if (handle.pUnit != nullptr) handle.pUnit->pPath[handle.pUnit->pathCapacity - 1] = '\0';
        handle.status = engine::res::HandleStatus::Busy;
        return;
    }
    handle.flags = (handle.flags & engine::res::HandleFlag::KeptMask) | engine::res::HandleFlag::Requested;
    handle.kind = arg.kind;
    handle.status = engine::res::HandleStatus::None;
    engine::res::s_pResourceMgr->RequestLoadAsync(handle, sead::SafeString(pPath), &arg);
}

// The handle's binary file once loaded, null for none
BinaryResource* GetLoadedFile(Handle& handle) {
    handle.WaitLoad();
    handle.Update(nullptr);
    if (!handle.IsReady()) return nullptr;
    engine::res::Resource* pResource = handle.GetResource();
    return pResource != nullptr ? engine::res::CastBinaryResource(pResource) : nullptr;
}

// ---- The node tree block --------------------------------------------------------------------------------------------

// The node trees' records copied to the member by their ids (a file of another version, or none: the record's
// nodes cleared), the files let go
void CopyNodeTrees(agl::ShaderStorageBlock& nodeTree, FoliageFileList& files, const FoliageParamIdMap& ids,
                   s32 member) {
    for (u32 i = 0; static_cast<s32>(i) < files.fileCount; i++) {
        FoliageFileList::File& file = files.pFiles[Clamp(i, files.fileCount)];
        const BinaryResource* pFile = GetLoadedFile(file.handle);
        const FoliageParamIdSlot* pSlot = file.key != 0 && ids.capacity != 0 ? ids.FindSlot(file.key) : nullptr;
        if (pSlot != nullptr) {
            const s32 id = static_cast<s32>(pSlot->value);
            bool clears = id >= 0;
            if (pFile != nullptr && id >= 0) {
                const auto* pData = static_cast<const u8*>(pFile->pData);
                if (id >= static_cast<s32>(nodeTree.GetLayout()->pMembers[member].count)) {
                    clears = false;
                } else if (pData[3] == 1) {
                    std::memcpy(nodeTree.GetMemberData(member) + id * NodeTreeRecordSize, pData, NodeTreeRecordSize);
                    clears = false;
                }
            }
            if (clears) {
                u8* pRecord = nodeTree.GetMemberData(member) + id * NodeTreeRecordSize;
                pRecord[0] = 0;
                pRecord[1] = 0;
                pRecord[2] = 0;
                for (u32 node = 0; node < 32; node++) pRecord[0x19 + node * 0xc] = 0;
            }
        }
        file.handle.Unload();
    }
    nodeTree.FlushCurrentCopy();
}

// An array of the std430 layout's elements: one word each, else a vec4
u32 ArrayWords(const agl::UniformBlock& block) {
    return (block.GetLayoutFlags() & agl::UniformBlock::LayoutFlag_Std430) != 0 ? 1u : 4u;
}

constexpr u8 RawType = 0x14;
constexpr u8 ArrayType = 2;

}  // namespace

// ---- The texture tables ----

namespace {

// A texture's path as the tables' load takes it from its list: the index less the elements of the ancestors before
// the one it falls in, as all the list's elements are counted, but taken from the list's own elements, not that
// ancestor's (a list with a $parent gives its own paths again for its parents' places)
const char* TexListPathAt(const FoliageNameArray& names, s32 index) {
    const FoliageParamArray* pLevel = &names;
    while (pLevel->pParent != nullptr && pLevel->pParent->GetCount() > index) pLevel = pLevel->pParent;
    const s32 before = pLevel->pParent != nullptr ? pLevel->pParent->GetCount() : 0;
    return *static_cast<const char* const*>(names.GetOwnElement(index - before));
}

}  // namespace

void FoliageTexTable::Load(FoliageResBatch* pBatch, sead::Heap* pHeap, sead::Heap* pWorkHeap) {
    using List = FoliageResTexList;
    FoliageResHandle<void>* pHandle = WaitResource(listRef);
    if (pHandle == nullptr || !IsOfClass(pHandle->pResource, s_pFoliageTexListType)) return;
    AddRef(pHandle);
    const FoliageNameArray& names = static_cast<const List*>(pHandle->pResource)->Inherited<&List::texList>();
    const s32 count = names.GetCount();
    if (count > 0) {
        if (auto* ppNewHandles = AllocateCleared<FoliageResHandle<FoliageResTexArray>*>(count, pHeap)) {
            handleCount = static_cast<u32>(count);
            ppHandles = ppNewHandles;
        }
        if (auto* pNewRefs = AllocateCleared<FoliageResRef>(count, pWorkHeap)) {
            refCount = count;
            pRefs = pNewRefs;
        }
    }
    // (the id map twice the textures' count)
    const s32 capacity = count * 2;
    if (capacity > 0) {
        if (auto* pSlots = AllocateCleared<FoliageParamIdSlot>(capacity, pHeap)) {
            ids.pSlots = pSlots;
            ids.used = 0;
            ids.capacity = static_cast<u32>(capacity);
        }
    }
    for (s32 i = 0; i < count; i++) {
        // Each texture's id is its index, by the hash of its path's stem (the first of a hash kept)
        const char* pPath = TexListPathAt(names, i);
        char stem[PathBufferSize];
        ExtractFoliageParamPathStem(pPath, stem, sizeof(stem));
        ids.Insert(nn::util::CalculateMurmur3Hash32(stem, 0u), static_cast<u32>(i));
        pBatch->Bind(&pRefs[Clamp(static_cast<u32>(i), refCount)], FoliageResPath{FoliageResPath::Kind_Path, 0, {}, pPath});
    }
    Release(pHandle);
}

void VegetationManager::LoadResLists(sead::Heap* pHeap, sead::Heap* pWorkHeap, u32 flags) {
    FoliageFileList leafFiles{"Foliage/NodeTreeShootLeaf", "flnt", "Foliage/ResNodeTreeShootLeaf",
                              "game__foliage__ResNodeTreeShootLeaf.gyml"};
    FoliageFileList branchFiles{"Foliage/NodeTreeShootBranch", "flnt", "Foliage/ResNodeTreeShootBranch",
                                "game__foliage__ResNodeTreeShootBranch.gyml"};
    FoliageResBatch batch;
    batch.Init();
    engine::res::ThreadPackScope scope;
    Handle& pack = s_pFoliageSystem->pack;
    pack.WaitLoad();
    pack.Update(nullptr);
    if (pack.IsReady()) scope.Enter(&pack);

    // The six texture tables
    FoliageTexTable* const tables[] = {&shootTextures, &mossTextures, &flowerTextures, &stoneTextures, &turfTextures, &setTextures};
    for (u32 kind = 0; kind < 6; kind++) tables[kind]->kind = kind;
    for (FoliageTexTable* pTable : tables) pTable->Request(&batch);
    for (FoliageTexTable* pTable : tables) pTable->Load(&batch, pHeap, pWorkHeap);
    for (FoliageTexTable* pTable : tables) pTable->Bind();

    // The resource lists
    RequestList(batch, default4Leaves,
                "Work/Foliage/ResShootLeafUndergrowthList/Default4Leaf.game__foliage__ResShootLeafUndergrowthList.gyml",
                pWorkHeap);
    RequestList(batch, default8Leaves,
                "Work/Foliage/ResShootLeafUndergrowthList/Default8Leaf.game__foliage__ResShootLeafUndergrowthList.gyml",
                pWorkHeap);
    RequestList(batch, stones, "Work/Foliage/ResStoneList/Default.game__foliage__ResStoneList.gyml", pWorkHeap);
    RequestList(batch, mosses, "Work/Foliage/ResMossList/Default.game__foliage__ResMossList.gyml", pWorkHeap);
    RequestList(batch, turfs, "Work/Foliage/ResTurfList/Default.game__foliage__ResTurfList.gyml", pWorkHeap);
    RequestList(batch, texSets, "Work/Foliage/ResForestList/Default.game__foliage__ResForestList.gyml", pWorkHeap);
    LoadList(batch, default4Leaves, s_pFoliageUndergrowthListType, GetUndergrowthListItems, pHeap, pWorkHeap);
    LoadList(batch, default8Leaves, s_pFoliageUndergrowthListType, GetUndergrowthListItems, pHeap, pWorkHeap);
    LoadList(batch, stones, s_pFoliageStoneListType, GetStoneListItems, pHeap, pWorkHeap);
    LoadList(batch, mosses, s_pFoliageMossListType, GetMossListItems, pHeap, pWorkHeap);
    LoadList(batch, turfs, s_pFoliageTurfListType, GetTurfListItems, pHeap, pWorkHeap);
    LoadList(batch, texSets, s_pFoliageForestListType, GetForestListItems, pHeap, pWorkHeap);
    BindItems(default4Leaves, s_pFoliageDefaultLeafType);
    BindItems(default8Leaves, s_pFoliageDefaultLeafType);
    BindItems(stones, s_pFoliageStoneType);
    BindItems(mosses, s_pFoliageMossType);
    BindItems(turfs, s_pFoliageTurfType);
    BindItems(texSets, s_pFoliageTexSetType);

    // The node trees' files, and the parameter lists from the pack
    branchFiles.Load(pWorkHeap);
    leafFiles.Load(pWorkHeap);
    CollectListFiles(batch, branchNodeTrees, pack, pHeap, pWorkHeap);
    CollectListFiles(batch, leafNodeTrees, pack, pHeap, pWorkHeap);
    CollectListFiles(batch, shootBranches, pack, pHeap, pWorkHeap);
    CollectListFiles(batch, shootLeaves, pack, pHeap, pWorkHeap);
    CollectListFiles(batch, flowers, pack, pHeap, pWorkHeap);
    CollectListFiles(batch, leafShapeParams, pack, pHeap, pWorkHeap);
    CollectListFiles(batch, branchShapeParams, pack, pHeap, pWorkHeap);
    ResolveListFiles(branchNodeTrees, s_pFoliageBranchNodeTreeType, pWorkHeap);
    ResolveListFiles(leafNodeTrees, s_pFoliageLeafNodeTreeType, pWorkHeap);
    ResolveListFiles(shootBranches, s_pFoliageShootBranchType, pWorkHeap);
    ResolveListFiles(shootLeaves, s_pFoliageShootLeafType, pWorkHeap);
    ResolveListFiles(flowers, s_pFoliageFlowerType, pWorkHeap);
    ResolveListFiles(leafShapeParams, s_pFoliageLeafShapeType, pWorkHeap);
    ResolveListFiles(branchShapeParams, s_pFoliageBranchShapeType, pWorkHeap);

    // The impostors' info files
    engine::res::FileLoadArg arg;
    arg.pOwnerName = "Foliage";
    Handle ornamentInfo;
    Handle lowTreeLeafInfo;
    Handle lowTreeBranchInfo;
    RequestFile(ornamentInfo, "Foliage/ImpostorInfo/OrnamentShootLeaf.flnt", arg);
    RequestFile(lowTreeLeafInfo, "Foliage/ImpostorInfo/LowTreeShootLeaf.flnt", arg);
    RequestFile(lowTreeBranchInfo, "Foliage/ImpostorInfo/LowTreeShootBranch.flnt", arg);

    // The blocks
    nodeTree.DeclareOfGame(14, pHeap);
    nodeTree.AddMember(0x100, NodeTreeRecordSize / 4, RawType, 4);   // the shoot leaves' node trees
    nodeTree.AddMember(0x80, NodeTreeRecordSize / 4, RawType, 4);    // the shoot branches'
    for (u32 kind = 0; kind < 3; kind++) {                           // the impostors' info: Ornament, LowTree's two
        nodeTree.AddMember(1, 4, RawType, 4);
        const u32 words = ArrayWords(nodeTree);
        nodeTree.AddMember(0x1a0, words, ArrayType, words * 4);
        nodeTree.AddMember(1, 0x680, RawType, 4);
        nodeTree.AddMember(1, 0x2080, RawType, 4);
    }
    nodeTree.AllocateMemoryOfGame(pHeap, 1, 1);

    shootBranchParam.DeclareOfGame(1, pHeap);
    shootBranchParam.AddMember(0x80, 0xc, RawType, 0x10);
    shootBranchParam.AllocateMemoryOfGame(pHeap, 2, 1);
    shootLeafParam.DeclareOfGame(2, pHeap);
    {
        const u32 words = ArrayWords(shootLeafParam);
        shootLeafParam.AddMember(8, words, ArrayType, words * 4);
    }
    shootLeafParam.AddMember(0x120, 0x10, RawType, 0x10);
    shootLeafParam.AllocateMemoryOfGame(pHeap, 2, 1);
    shootLeafDrawParam.DeclareOfGame(2, pHeap);
    {
        const u32 words = ArrayWords(shootLeafDrawParam);
        shootLeafDrawParam.AddMember(8, words, ArrayType, words * 4);
    }
    shootLeafDrawParam.AddMember(0x120, 0x24, RawType, 0x10);
    shootLeafDrawParam.AllocateMemoryOfGame(pHeap, 2, 1);
    shootTexParam.DeclareOfGame(1, pHeap);
    shootTexParam.AddMember(0x80, 0x20, RawType, 0x10);
    shootTexParam.AllocateMemoryOfGame(pHeap, 2, 1);
    flowerParam.DeclareOfGame(2, pHeap);
    flowerParam.AddMember(0x80, 0x10, RawType, 0x10);
    flowerParam.AddMember(0x80, 0x20, RawType, 0x10);
    flowerParam.AllocateMemoryOfGame(pHeap, 2, 1);
    stoneParam.DeclareOfGame(1, pHeap);
    stoneParam.AddMember(0x40, 0x10, RawType, 0x10);
    stoneParam.AllocateMemoryOfGame(pHeap, 2, 1);
    mossParam.DeclareOfGame(2, pHeap);
    mossParam.AddMember(0x40, 8, RawType, 0x10);
    mossParam.AddMember(0x80, 0x20, RawType, 0x10);
    mossParam.AllocateMemoryOfGame(pHeap, 2, 1);
    turfParam.DeclareOfGame(1, pHeap);
    turfParam.AddMember(0x40, 0x14, RawType, 0x10);
    turfParam.AllocateMemoryOfGame(pHeap, 2, 1);
    texSetParam.DeclareOfGame(2, pHeap);
    texSetParam.AddMember(0x40, 0x14, RawType, 0x10);
    texSetParam.AddMember(0x80, 0x20, RawType, 0x10);
    texSetParam.AllocateMemoryOfGame(pHeap, 2, 1);
    behaviourOrnament.DeclareOfGame(1, pHeap);
    {
        const u32 words = ArrayWords(behaviourOrnament);
        behaviourOrnament.AddMember(0x120, words, ArrayType, words * 4);
    }
    behaviourOrnament.AllocateMemoryOfGame(pHeap, 2, 1);
    behaviourLowTree.DeclareOfGame(1, pHeap);
    {
        const u32 words = ArrayWords(behaviourLowTree);
        behaviourLowTree.AddMember(0x80, words, ArrayType, words * 4);
    }
    behaviourLowTree.AllocateMemoryOfGame(pHeap, 2, 1);

    // The node trees and the impostors' info into the node tree block
    CopyNodeTrees(nodeTree, leafFiles, leafNodeTrees.ids, NodeTreeLeafMember);
    CopyNodeTrees(nodeTree, branchFiles, branchNodeTrees.ids, NodeTreeBranchMember);
    const bool keeps = (flags & 1) != 0;
    branchFiles.Release(keeps);
    leafFiles.Release(keeps);
    drawnMeshes = 0;
    agl::ShaderStorageBlock* const pNodeTree = &nodeTree;
    struct ImpostorInfo {
        Handle* pHandle;
        s32 member;
        bool isBranch;
        u32 drawn;
    };
    const ImpostorInfo infos[] = {
        {&ornamentInfo, 2, false, VegetationDrawnMesh::Ornament},
        {&lowTreeLeafInfo, 6, false, VegetationDrawnMesh::LowTreeShootLeaf},
        {&lowTreeBranchInfo, 10, true, VegetationDrawnMesh::LowTree},
    };
    for (const ImpostorInfo& info : infos) {
        BinaryResource* pFile = GetLoadedFile(*info.pHandle);
        if (PackImpostorInfo(&pNodeTree, this, pFile, info.member, info.isBranch)) {
            drawnMeshes |= info.drawn;
        } else {
            *reinterpret_cast<u64*>(nodeTree.GetMemberData(info.member) + 8) = 0;
        }
    }
    for (const ImpostorInfo& info : infos) {
        if (keeps) {
            info.pHandle->UnloadQueued();
        } else {
            info.pHandle->Unload();
        }
    }

    // The kinds of the shoot leaves and the flowers, the slots of the leaves and branches, the parameter blocks packed
    const s32 shootLeafCount = shootLeaves.handleCount;
    if (shootLeafCount > 0) {
        if (auto* pKinds = Allocate<FoliageUnitKind>(shootLeafCount, pHeap)) {
            unitKindCount = shootLeafCount;
            pUnitKinds = pKinds;
        }
    }
    const s32 flowerCount = flowers.handleCount;
    if (flowerCount > 0) {
        if (auto* pKinds = Allocate<FoliageShootKind>(flowerCount, pHeap)) {
            shootKindCount = flowerCount;
            pShootKinds = pKinds;
        }
    }
    if (shootLeaves.handleCount != 0) leafSlots.Create(shootLeaves.handleCount, pHeap);
    if (shootBranches.handleCount != 0) branchSlots.Create(shootBranches.handleCount, pHeap);
    PackShootParams(1);
    FillLeafSlots();

    lowTreeBranchInfo.Finalize();
    lowTreeLeafInfo.Finalize();
    ornamentInfo.Finalize();
    if (scope.pMgr != nullptr) scope.Leave();
    scope.saved.Finalize();
    batch.Finalize();
    leafFiles.Release(false);
    branchFiles.Release(false);
}

}  // namespace gsys
