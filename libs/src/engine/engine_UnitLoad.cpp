// The resource system's units readied and read: the units' load jobs' group function (f_801b6840: the count ring
// drained, the unit's file's size and memory), the size tables' lookup (f_801b6340, f_836e3d30), a unit's allocator
// from a source (f_801b6d70, f_836d5cd0), its file's size from its pack or the manager's device (f_801b61a0), whether a
// probed unit's file is found (f_801b23b0), the paths a unit's file is tried at (f_836e5fe0) and its read (f_801b7d30)
#include <cstring>

#include "engine/engine_Calls.h"
#include "engine/engine_Job.h"
#include "engine/engine_Resource.h"
#include "nn/fs/fs_Priority.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_LightEvent.h"
#include "nn/os/os_Mutex.h"
#include "nn/os/os_ReaderWriterLock.h"
#include "nn/util/util_Hash.h"
#include "sead/sead_Heap.h"
#include "sead/sead_SafeString.h"

namespace engine::res {

namespace {

constexpr s32 kPathCapacity = 0x100;        // a unit's path's copy (its read, its size, its find)
constexpr s32 kKeyCapacity = 0xa0;          // a size lookup's key (the device's prefix and the path)
constexpr s32 kMinExtraSize = 0x20;         // what a looked-up size adds at least (ResourceUnit::sizeExtra)
constexpr s32 kSizeSlack = 8;               // and more
constexpr u64 kSmallFileSize = 0x80000;     // the listener's small source's files
constexpr s32 kOwnHeapAlignment = 8;
constexpr s32 kAllocatorAlignment = 8;      // a direction's
constexpr s32 kReclaimTries = 100;
constexpr u8 kFrameHeapKind = 2;            // UnitMemoryDesc::heapKind: a frame heap
constexpr s32 kCompressionSzs = 1;          // an extension's entry's compression (ExtensionEntry::compression)
constexpr s32 kCompressionZs = 2;

/// A failed unit's read: the reason marked, its holder let go, status 9 and its made event signalled
bool FailUnit(ResourceUnit& unit, UnitFlag reason) {
    unit.unitFlags = unit.unitFlags | reason;
    unit.DropHolder();
    unit.status = UnitStatus::Failed;
    nn::os::SignalLightEvent(&unit.madeEvent);
    return false;
}

/// The path's extension: after its last dot (empty without one, or past the engine's bound)
const char* GetExtension(const char* pPath) {
    usize length = GetBoundedLength(pPath);
    for (; length > 0; --length) {
        if (pPath[length - 1] != '.') continue;
        if (((length - 1) >> 22) != 0) return engine::pEmptyString;
        for (usize i = 0; i != length; ++i) {
            if (pPath[i] == '\0') return engine::pEmptyString;
        }
        return pPath + length;
    }
    return s_EmptyPath;
}

/// The compressed name's suffix of a compression (null: none)
const char* GetCompressionSuffix(s32 compression) {
    if (compression == kCompressionSzs) return ".szs";
    if (compression == kCompressionZs) return ".zs";
    return nullptr;
}

/// The unit's path copied (at most kPathCapacity - 1 characters)
void CopyPath(ResourceUnit& unit, PathString& path) {
    unit.pPath[unit.pathCapacity - 1] = '\0';
    unit.pPath[unit.pathCapacity - 1] = '\0';
    path.AssignBounded(unit.pPath);
}

/// The unit's pack let go: its resource dropped, its handle unloaded, no longer probed
void DropPack(ResourceUnit& unit) {
    unit.pPackResource = nullptr;
    unit.packHandle.Unload();
    unit.unitFlags = unit.unitFlags & ~UnitFlag::Probed;
}

}  // namespace

// ---- paths ----

void PathString::Assign(const char* pOther) {
    s32 copied = static_cast<s32>(std::strlen(pOther));
    if (copied >= capacity) copied = capacity - 1;
    if (copied >= 1) {
        std::memcpy(pString, pOther, static_cast<usize>(copied));
        pString[copied] = '\0';
        length = copied;
    } else if (capacity > 0 && copied == 0) {
        pString[0] = '\0';
        length = 0;
    }
}

void PathString::AssignBounded(const char* pOther) {
    s32 copied = static_cast<s32>(GetBoundedLength(pOther));
    if (copied >= capacity) copied = capacity - 1;
    if (copied < 1) return;
    std::memcpy(pString, pOther, static_cast<usize>(copied));
    pString[copied] = '\0';
    length = copied;
}

void PathString::Append(const char* pOther) {
    s32 appended = static_cast<s32>(std::strlen(pOther));
    if (length + appended >= capacity) appended = capacity - length - 1;
    if (appended < 1) return;
    std::memcpy(pString + length, pOther, static_cast<usize>(appended));
    length += appended;
    pString[length] = '\0';
}

void PathString::Cut(s32 count) {
    if (count > length) count = length;
    length -= count;
    pString[length] = '\0';
}

void ResourceUnit::TryPaths(PathString& path, bool inPack, UnitPathCall& call) {
    // (the engine's code keeps an empty delegate beside the call for the end, whose functions do nothing)
    if (path.length == 0) return;
    pPath[pathCapacity - 1] = '\0';
    const sead::SafeString extension(GetExtension(pPath));
    sead::SafeString packName(s_EmptyPath);
    if (inPack) GetPackExtension(&packName, &packHandle);
    const ExtensionEntry* pEntry = FindExtension(s_pResourceMgr->pExtensions, &packName, &extension);
    const s32 compression = pEntry != nullptr ? pEntry->compression : 0;
    // the compressed name first when the entry has one, then the path as it is
    for (s8 tries = compression != 0 ? 1 : 0; tries >= 0; --tries) {
        const char* pSuffix = tries == 1 ? GetCompressionSuffix(compression) : nullptr;
        if (pSuffix != nullptr) path.Append(pSuffix);
        if (call.Invoke(inPack, path.pString, tries == 1 ? compression : 0)) return;
        if (pSuffix != nullptr) path.Cut(static_cast<s32>(std::strlen(pSuffix)));
    }
}

// ---- a file's size ----

s32 FileSizeTable::Find(const char* const* ppPath) const {
    const char* pPath = *ppPath;
    u32 hash = 0;
    if (pPath[0] != '\0') {
        u32 crc = nn::util::Crc32InitialValue;
        for (const char* p = pPath; *p != '\0'; ++p) crc = nn::util::UpdateCrc32(crc, static_cast<u8>(*p));
        hash = ~crc;
    }
    if (hashCount != 0) {
        u32 low = 0;
        if (hashCount >= 2) {
            s32 high = hashCount - 1;
            s32 lowIndex = 0;
            u32 found = 0xffffffff;
            do {
                const u32 middle = static_cast<u32>(high + lowIndex) >> 1;
                const u32 middleHash = pHashes[middle].hash;
                if (middleHash == hash) {
                    found = middle;
                    break;
                }
                if (middleHash < hash) {
                    lowIndex = static_cast<s32>(middle) + 1;
                } else {
                    high = static_cast<s32>(middle) - 1;
                }
            } while (lowIndex < high);
            low = found != 0xffffffff ? found : static_cast<u32>(lowIndex);
        }
        if (pHashes[low].hash == hash && pHashes[low].size > 0) return pHashes[low].size;
    }
    if (nameCount == 0) return 0;
    u32 index = 0;
    if (nameCount >= 2) {
        s32 high = nameCount - 1;
        s32 low = 0;
        do {
            const u32 middle = static_cast<u32>(high + low) >> 1;
            const char* pName = pNames[middle].name;
            const s32 order = pName == pPath ? 0 : ComparePaths(pName, pPath);
            if (order == 0) {
                const s32 size = pNames[middle].size;
                return size < 0 ? 0 : size;
            }
            if (order > 0) {
                high = static_cast<s32>(middle) - 1;
            } else {
                low = static_cast<s32>(middle) + 1;
            }
        } while (low < high);
        index = static_cast<u32>(low);
    }
    const char* pName = pNames[index].name;
    if (pName != pPath && ComparePaths(pName, pPath) != 0) return 0;
    const s32 size = pNames[index].size;
    return size < 0 ? 0 : size;
}

void ResourceMgr::FindFileSize(FileSizeHit* pHit, const FileSizeQuery& query) {
    FixedPathString<kKeyCapacity> key;
    const char* pKey = query.pPath;
    if (query.pDevice != nullptr) {
        nn::os::AcquireReadLock(&prefixesLock);
        const char* pPrefix = engine::pEmptyString;
        for (DevicePrefixEntry* pEntry : prefixes) {
            if (pEntry->pDevice == query.pDevice) {
                pPrefix = pEntry->pPrefix;
                break;
            }
        }
        key.Append(pPrefix);
        key.Append(query.pPath);
        pKey = key.pString;
        nn::os::ReleaseReadLock(&prefixesLock);
    }
    nn::os::AcquireReadLock(&sizeTablesLock);
    for (FileSizeTableEntry* pEntry : sizeTables) {
        const FileSizeTable* pTable = pEntry->pTable;
        const s32 size = pTable->Find(&pKey);
        if (size != 0) {
            pHit->size = size;
            pHit->pTable = pTable;
            nn::os::ReleaseReadLock(&sizeTablesLock);
            return;
        }
    }
    nn::os::ReleaseReadLock(&sizeTablesLock);
    pHit->pTable = nullptr;
    pHit->size = 0;
}

u64 ResourceUnit::ReadFileSize() {
    FixedPathString<kPathCapacity> path;
    CopyPath(*this, path);
    u64 size = 0;
    if (pDevice == nullptr && pPackResource != nullptr) {
        UnitPathCall call = {s_UnitFileSizeCallVirtuals, this, &size};
        TryPaths(path, true, call);
        if (size != 0) return size;
        pPackResource = nullptr;
        packHandle.Unload();
        unitFlags = unitFlags & ~UnitFlag::Probed;
    }
    size = 0;
    UnitPathCall call = {s_UnitFileSizeCallVirtuals, this, &size};
    TryPaths(path, false, call);
    return size;
}

bool ResourceUnit::FindFile() {
    if (!NN_UTIL_HAS_ANY(unitFlags, UnitFlag::Probed)) return false;
    FixedPathString<kPathCapacity> path;
    if (pDevice != nullptr && IsMarkedDevice(pDevice)) {
        if (path.length == 0) {
            pPath[pathCapacity - 1] = '\0';
            path.Assign(pPath);
        }
        bool isFound = false;
        UnitPathCall call = {s_UnitFindCallVirtuals, this, &isFound};
        TryPaths(path, false, call);
        if (isFound) return true;
    }
    if (pPackResource != nullptr) {
        if (path.length == 0) {
            pPath[pathCapacity - 1] = '\0';
            path.Assign(pPath);
        }
        bool isFound = false;
        UnitPathCall call = {s_UnitFindCallVirtuals, this, &isFound};
        TryPaths(path, true, call);
        if (isFound) return true;
    }
    DropPack(*this);
    return false;
}

// ---- its memory ----

sead::Heap* ResourceSource::MakeAllocator(u8 heapKind, u64 size, const sead::SafeString* pName, s32 direction, ResourceUnit* pUnit) {
    if (pHeap == nullptr) return nullptr;
    const s32 alignment = direction * kAllocatorAlignment;
    auto make = [&]() {
        return heapKind == kFrameHeapKind ? MakeFrameHeap(size, pName, pHeap, alignment, direction, false)
                                          : MakeExpHeap(size, pName, pHeap, alignment, direction, false);
    };
    nn::os::LockMutex(&mutex);
    sead::Heap* pAllocator = make();
    if (pAllocator == nullptr) {
        const bool isReclaimed = Reclaim(size);
        if (isReclaimed || NN_UTIL_HAS_ANY(flags, ResourceSourceFlag::CastsHeap)) {
            pAllocator = make();
            for (s32 tries = 0; pAllocator == nullptr && isReclaimed && tries < kReclaimTries; ++tries) {
                if (!Reclaim(size)) break;
                pAllocator = make();
            }
        }
    }
    if (pAllocator != nullptr && pUnit != nullptr && !NN_UTIL_HAS_ANY(pUnit->loadFlags, UnitLoadFlag::Unlisted)) {
        units.pushBack(pUnit);
        flags = flags | static_cast<ResourceSourceFlag>(1u << 1);   // (the game's: not read here)
    }
    nn::os::UnlockMutex(&mutex);
    return pAllocator;
}

ResourceSource* ResourceListener::FindOwnSource(const SourceQuery& query) const {
    if (query.prefersAlt == 1 && pAltSource != nullptr) return pAltSource;
    if (pSource != nullptr) return pSource;
    if (pLargeSource != nullptr && pSmallSource != nullptr) return query.size <= kSmallFileSize ? pSmallSource : pLargeSource;
    return pDefaultSource;
}

sead::Heap* ResourceMgr::AllocateUnitMemory(const UnitMemoryDesc& desc) {
    const sead::SafeString name(desc.pName);
    ResourceSource* pFrom = desc.pSource;
    if (pFrom == nullptr) {
        SourceQuery query = {engine::pEmptyString, desc.size, desc.prefersAlt};
        if (desc.pUnit != nullptr) {
            desc.pUnit->pPath[desc.pUnit->pathCapacity - 1] = '\0';
            query.pName = desc.pUnit->pPath;
        }
        pFrom = pListener->FindSource(query);
        if (pFrom == nullptr) return nullptr;
    }
    sead::Heap* pAllocator = pFrom->MakeAllocator(desc.heapKind, desc.size, &name, 1, desc.pUnit);
    if (pAllocator == nullptr) {
        *desc.ppSource = pFrom;
        return nullptr;
    }
    if (desc.ppOwner != nullptr) {
        *desc.ppSource = pFrom;
        *desc.ppOwner = pFrom;
    }
    if (desc.countsMemory == 1) {
        const u64 allocated = pAllocator->GetSize();
        nn::os::AtomicRef<u64>(pFrom->countedSizes[0]).fetch_add(allocated, nn::os::MemoryOrder_Relaxed);
        nn::os::AtomicRef<u64>(pFrom->countedSizes[1]).fetch_add(allocated, nn::os::MemoryOrder_Relaxed);
    }
    return pAllocator;
}

// ---- the unit's read ----

bool ResourceMgr::PrepareUnitLoad(engine::JobRunMessage::Info& info) {
    CountQueuedUnits();
    ResourceUnit& unit = *reinterpret_cast<ResourceUnit*>(info.tag);
    unit.pPath[unit.pathCapacity - 1] = '\0';
    if (unit.isUnheld == 1) {
        unit.isUnheld = 0;
        s_pResourceMgr->ReleaseUnit(unit);
    }
    u64 size = unit.fileSize;
    unit.status = UnitStatus::Reading;
    if (size == 0) {
        unit.pPath[unit.pathCapacity - 1] = '\0';
        FileSizeHit hit;
        hit.size = 0;
        const FileSizeQuery query = {unit.pPath, unit.pDevice};
        s_pResourceMgr->FindFileSize(&hit, query);
        if (hit.size != 0) {
            // the size and the request's extra (its magnitude at least kMinExtraSize, its sign kept)
            const s32 extra = unit.sizeExtra;
            u32 magnitude = extra < 0 ? 0u - static_cast<u32>(extra) : static_cast<u32>(extra);
            if (magnitude <= static_cast<u32>(kMinExtraSize)) magnitude = kMinExtraSize;
            size = static_cast<u32>(hit.size) + (extra < 0 ? 0u - magnitude : magnitude) + kSizeSlack;
        }
        if (size == 0) {
            size = unit.ReadFileSize();
            if (size == 0) return FailUnit(unit, UnitFlag::NotFound);
        }
    }

    if (!NN_UTIL_HAS_ANY(unit.unitFlags, UnitFlag::Uncounted)) {
        UnitMemoryDesc desc;
        desc.prefersAlt = static_cast<u8>(NN_UTIL_HAS_ANY(unit.unitFlags, UnitFlag::PrefersAlt));
        desc.heapKind = unit.GetHeapKind();
        desc.size = static_cast<u32>(size);
        desc.pUnit = &unit;
        unit.pPath[unit.pathCapacity - 1] = '\0';
        desc.pName = unit.pPath;
        desc.pSource = unit.pRequestedSource;
        desc.ppSource = &unit.pSource;
        desc.ppOwner = &unit.pOwner;
        sead::Heap* pAllocator = s_pResourceMgr->AllocateUnitMemory(desc);
        if (pAllocator == nullptr) return FailUnit(unit, UnitFlag::NoAllocator);
        unit.pAllocator = pAllocator;
        if (unit.alignment != 0) {
            // its own heap: a block of the allocator, made a heap by the request's heap when it has one
            nn::os::LockMutex(&s_UnitHeapMutex);
            UnitHeap* pMadeHeap = nullptr;
            UnitKind madeKind = UnitKind::MakesHeap;
            const s32 heapSize = unit.alignment;
            if (unit.pOwnHeap == nullptr) {
                pMadeHeap = static_cast<UnitHeap*>(unit.pAllocator->TryAlloc(static_cast<u32>(heapSize), kOwnHeapAlignment));
            } else {
                void* pBlock = unit.pAllocator->TryAlloc(static_cast<u32>(heapSize), kOwnHeapAlignment);
                if (pBlock != nullptr) {
                    pMadeHeap = unit.pOwnHeap->MakeCopy(pBlock, static_cast<u64>(heapSize));
                    if (pMadeHeap != nullptr) s_pResourceMgr->pHeapPool->Free(unit.pOwnHeap);   // (the request's heap)
                }
                madeKind = UnitKind::OwnHeapB;
            }
            if (pMadeHeap == nullptr) {
                nn::os::UnlockMutex(&s_UnitHeapMutex);
                return FailUnit(unit, UnitFlag::NoOwnHeap);
            }
            unit.pOwnHeap = pMadeHeap;
            unit.kind = madeKind;
            nn::os::UnlockMutex(&s_UnitHeapMutex);
        }
    } else if (unit.pAllocator == nullptr) {
        unit.DropHolder();
        return false;
    }

    // a unit kept with no holder: the newest of its owner's cache
    ResourceSource* pOwner = unit.pOwner;
    if (unit.isReleased == 1 && !unit.unheldNode.isLinked() && pOwner->units.nodeOf(&unit)->isLinked()) {
        nn::os::LockMutex(&pOwner->mutex);
        if (pOwner->unheld.nodeOf(&unit)->isLinked()) pOwner->unheld.erase(&unit);
        pOwner->unheld.pushBack(&unit);
        nn::os::UnlockMutex(&pOwner->mutex);
    }
    if (NN_UTIL_HAS_ANY(unit.unitFlags, UnitFlag::Probed) && unit.FindFile()) unit.Load(nullptr);
    return true;
}

bool ResourceUnit::Load(const LoadArg* pArg) {
    if (!NN_UTIL_HAS_ANY(loadFlags, UnitLoadFlag::Unlisted)) {
        const bool isUrgent = pArg != nullptr && pArg->priority != 0;
        nn::fs::SetPriorityOnCurrentThread(isUrgent ? nn::fs::Priority_Normal : nn::fs::Priority_Low);
    }
    pPath[pathCapacity - 1] = '\0';
    pPath[pathCapacity - 1] = '\0';
    FixedPathString<kPathCapacity> path;
    path.AssignBounded(pPath);
    if (path.length != 0) {
        bool isRead = false;
        sead::FileDevice* pReadDevice = pDevice;
        UnitPathCall call = {s_UnitLoadCallVirtuals, this, &isRead, &pReadDevice};
        bool triesDevice = true;
        if (pReadDevice == nullptr) {
            if (pPackResource != nullptr) {
                // from its pack, read as the manager's pack device
                ResourceMgr* pMgr = s_pResourceMgr;
                pMgr->packDevice.pPackResource = pPackResource;
                pReadDevice = reinterpret_cast<sead::FileDevice*>(&pMgr->packDevice);   // (a file device to the engine)
                TryPaths(path, true, call);
                triesDevice = false;
                if (!isRead) {
                    pPackResource = nullptr;
                    packHandle.Unload();
                    unitFlags = unitFlags & ~UnitFlag::Probed;
                    triesDevice = path.length != 0;
                    pReadDevice = pDevice;
                }
            }
            if (triesDevice && pReadDevice == nullptr) {
                pReadDevice = s_pResourceMgr->pDevice;
                if (pReadDevice == nullptr) {
                    unitFlags = unitFlags | UnitFlag::NotFound;
                    triesDevice = false;
                }
            }
        }
        if (triesDevice) {
            isRead = false;
            TryPaths(path, false, call);
            if (!isRead) unitFlags = unitFlags | UnitFlag::NotFound;
        }
    }

    const bool isMadeLater = pResource != nullptr && CastUnitResource(pResource) != nullptr;
    loadFlags = isMadeLater ? loadFlags | UnitLoadFlag::SetUp : loadFlags & ~UnitLoadFlag::SetUp;
    if (pResource == nullptr || (NN_UTIL_HAS_ANY(loadFlags, UnitLoadFlag::SetUp) && NN_UTIL_HAS_ANY(unitFlags, UnitFlag::NeedsSetUp))) {
        if (isMadeLater) {
            status = UnitStatus::Read;
            nn::os::ClearLightEvent(&madeEvent);
            return status == UnitStatus::Read;
        }
        DropHolder();
        status = UnitStatus::Failed;
    } else {
        CountOrQueue(unitFlags);
        status = UnitStatus::Read;
    }
    nn::os::SignalLightEvent(&madeEvent);
    return status == UnitStatus::Read;
}

}  // namespace engine::res
