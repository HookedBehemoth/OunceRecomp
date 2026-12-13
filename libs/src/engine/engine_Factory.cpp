// The resource manager's factories by extension (its FactoryTable): rebuilt from the registry when the registry's version
// moved, and a path's found by its extensions
#include <cstring>

#include "engine/engine_Calls.h"
#include "engine/engine_Resource.h"
#include "nn/os/os_ReaderWriterLock.h"
#include "nn/util/util_Hash.h"
#include "nn/util/util_MinMax.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_SafeString.h"

namespace engine::res {

namespace {

constexpr u8 kNoIndex = 0xff;
constexpr u32 kNoHash = ~u32{0};
constexpr s32 kNameSize = 32;
// a factory that is not of the resource factory class
constexpr s32 kDefaultSizeExtra = 8;
constexpr u8 kDefaultHeapKind = 2;
// the path's scan: a dot's extension ends at the end; a space or a slash in it is no extension
constexpr u64 kNotInExtension = (u64{1} << (' ' - 0x20)) | (u64{1} << ('/' - 0x20)) | (u64{1} << ('\\' - 0x20));
constexpr u32 kMaxPathSteps = 0x400001;
constexpr u32 kMaxExtensionLength = 0x400000;

u32 HashName(const char* pName) { return nn::util::CalculateMurmur3Hash32(pName, 0); }

/// The factory's extension (ended in its buffer)
sead::BufferedSafeString& GetFactoryName(const FactoryEntry* pEntry) {
    auto* pFactory = const_cast<Factory*>(pEntry->pFactory);
    pFactory->name.terminate();
    return pFactory->name;
}

/// A free entry from the pool (as the engine, none left is not checked), emptied
FactoryEntry* TakeEntry(FactoryTable* pTable) {
    FactoryEntry* pEntry = pTable->pFreeEntries;
    if (pEntry != nullptr) pTable->pFreeEntries = *reinterpret_cast<FactoryEntry**>(pEntry);
    pEntry->sizeExtra = 0;
    pEntry->alignment = 0;
    std::memset(&pEntry->heapKind, 0, 8);
    pEntry->pFactory = nullptr;
    return pEntry;
}

/// sead::Buffer's heapSort over the first count items (1-based: the larger child sifted up)
template <typename T, typename IsLess, typename Assign>
void HeapSort(T* pItems, s32 count, T& held, IsLess isLess, Assign assign) {
    T* const pHeap = pItems - 1;
    // the held item sifted down from the node within the bound
    auto siftDown = [&](s32 node, s32 bound) {
        s32 child = node * 2;
        while (child <= bound) {
            if (child < bound && isLess(pHeap[child], pHeap[child + 1])) ++child;
            if (!isLess(held, pHeap[child])) break;
            assign(pHeap[node], pHeap[child]);
            node = child;
            child *= 2;
        }
        assign(pHeap[node], held);
    };
    for (s32 node = count / 2; node >= 1; --node) {
        assign(held, pHeap[node]);
        siftDown(node, count);
    }
    assign(held, pHeap[count]);
    assign(pHeap[count], pHeap[1]);
    for (s32 bound = count - 1; bound >= 2; --bound) {
        siftDown(1, bound);
        assign(held, pHeap[bound]);
        assign(pHeap[bound], pHeap[1]);
    }
    assign(pHeap[1], held);
}

void AssignHash(FactoryHashEntry& to, const FactoryHashEntry& from) {
    to.hash = from.hash;
    to.index = from.index;
    to.isCollided = from.isCollided;
}

/// A name entry copied: its string (ended in its buffer first), then the whole buffer, then the index
void AssignName(FactoryNameEntry& to, FactoryNameEntry& from) {
    from.name.terminate();
    const char* pName = from.name.cstr();
    to.name.copy(pName, sead::SafeString(pName).calcLength());
    std::memcpy(to.name.getBuffer(), from.name.getBuffer(), kNameSize);
    to.index = from.index;
}

/// sead's compareT of the names (each ended in its buffer): less
bool IsNameLess(FactoryNameEntry& a, FactoryNameEntry& b) {
    b.name.terminate();
    return a.name.compare(b.name) < 0;
}

/// The name entry's factory entry; null past the table's
const FactoryEntry* FindByName(FactoryTable* pTable, const sead::SafeString& extension) {
    const s32 last = pTable->nameCount - 1;
    if (static_cast<u32>(last) >= static_cast<u32>(pTable->names.size())) return nullptr;
    s32 low = 0;
    if (pTable->nameCount >= 2) {
        s32 high = last;
        do {
            const s32 middle = (low + high) / 2;
            FactoryNameEntry& item = pTable->names[middle];
            if (item.name.compare(extension) < 0) {
                low = middle + 1;
            } else if (item.name.compare(extension) > 0) {
                high = middle - 1;
            } else {
                return pTable->ppEntries[pTable->names.get(middle).index];
            }
        } while (low < high);
    }
    FactoryNameEntry& item = pTable->names[low];
    if (item.name.compare(extension) < 0) return nullptr;
    if (item.name.compare(extension) > 0) return nullptr;
    return pTable->ppEntries[pTable->names.get(low).index];
}

}  // namespace

void SortFactoryNames(sead::Buffer<FactoryNameEntry>& names, s32 last) {
    if (static_cast<u32>(last) >= static_cast<u32>(names.size()) || last == 0) return;
    FactoryNameEntry held;
    HeapSort(names.data(), last + 1, held, IsNameLess, AssignName);
}

void RebuildFactories(FactoryTable* pTable) {
    pTable->lastHash = kNoHash;
    pTable->pLastEntry = nullptr;

    // the indexes and the entries emptied
    const u32 names = nn::util::Min<u32>(static_cast<u32>(pTable->names.size()), pTable->nameCount);
    for (u32 i = 0; i < names; ++i) {
        pTable->names[i].name.clear();
        pTable->names[i].index = kNoIndex;
    }
    pTable->nameCount = 0;
    const u32 hashes = nn::util::Min<u32>(static_cast<u32>(pTable->hashes.size()), pTable->hashCount);
    for (u32 i = 0; i < hashes; ++i) {
        pTable->hashes[i].hash = 0;
        pTable->hashes[i].index = kNoIndex;
        pTable->hashes[i].isCollided = 0;
    }
    pTable->hashCount = 0;
    for (s32 i = 0; i < pTable->entryCount; ++i) {
        FactoryEntry* pEntry = pTable->ppEntries[i];
        *reinterpret_cast<FactoryEntry**>(pEntry) = pTable->pFreeEntries;
        pTable->pFreeEntries = pEntry;
    }

    // an entry for each registered factory (while the pool lasts)
    FactoryRegistry* pRegistry = pTable->pRegistry;
    const Factory* pReplaced = pTable->pReplacedFactory;
    const Factory* pReplacement = pTable->pReplacement;
    pTable->entryCount = 0;
    nn::os::AcquireReadLock(&pRegistry->lock);
    sead::ListNode* pNode = pRegistry->list.next;
    if (pNode != &pRegistry->list && pTable->entryCount < pTable->entryCapacity) {
        do {
            if (pTable->entryCount < pTable->entryCapacity) {
                const Factory* pListed = reinterpret_cast<const FactoryRegistryNode*>(pNode)->pFactory;
                FactoryEntry* pEntry = TakeEntry(pTable);
                if (pTable->entryCount < pTable->entryCapacity) pTable->ppEntries[pTable->entryCount++] = pEntry;
                const Factory* pFactory = pListed == pReplaced ? pReplacement : pListed;
                pEntry->pFactory = pFactory;
                const ResourceFactory* pCast = pFactory != nullptr ? CastFactory(pFactory) : nullptr;
                if (pCast != nullptr) {
                    pEntry->sizeExtra = pCast->sizeExtra;
                    pEntry->alignment = pCast->alignment;
                    pEntry->heapKind = pCast->heapKind;
                    pEntry->unk11 = pCast->unk85;
                    pEntry->noSetUp = pCast->noSetUp;
                } else {
                    pEntry->sizeExtra = kDefaultSizeExtra;
                    pEntry->alignment = 0;
                    pEntry->heapKind = kDefaultHeapKind;
                    pEntry->unk11 = 0;
                    pEntry->noSetUp = 0;
                }
            }
            pNode = pNode->next;
        } while (pNode != &pRegistry->list);
    }
    nn::os::ReleaseReadLock(&pRegistry->lock);

    // each entry's hash indexed; a hash an earlier entry has: the name indexed instead
    const s32 entryCount = pTable->entryCount;
    for (s32 i = 0; i < entryCount; ++i) {
        const u8 index = static_cast<u8>(i);
        const u32 hash = HashName(GetFactoryName(pTable->ppEntries[i]).cstr());
        const u32 searched = nn::util::Min<u32>(static_cast<u32>(pTable->hashes.size()), pTable->hashCount);
        FactoryHashEntry* pSame = nullptr;
        for (u32 j = 0; j < searched; ++j) {
            if (pTable->hashes[j].hash == hash) {
                pSame = &pTable->hashes[j];
                break;
            }
        }
        if (pSame == nullptr) {
            const u8 slot = static_cast<u32>(pTable->hashes.size()) > pTable->hashCount ? pTable->hashCount : 0;
            ++pTable->hashCount;
            FactoryHashEntry& entry = pTable->hashes[slot];
            entry.hash = hash;
            entry.index = index;
            entry.isCollided = 0;
            continue;
        }
        pSame->isCollided = 1;
        const u8 slot = static_cast<u32>(pTable->names.size()) > pTable->nameCount ? pTable->nameCount : 0;
        ++pTable->nameCount;
        FactoryNameEntry& entry = pTable->names[slot];
        const char* pName = GetFactoryName(pTable->ppEntries[i]).cstr();
        entry.name.copy(pName, sead::SafeString(pName).calcLength());
        entry.index = index;
    }

    // both indexes sorted
    const u8 hashCount = pTable->hashCount;
    if (hashCount != 0 && hashCount - 1 != 0 && static_cast<u32>(hashCount - 1) < static_cast<u32>(pTable->hashes.size())) {
        FactoryHashEntry held;
        HeapSort(pTable->hashes.data(), hashCount, held,
                 [](const FactoryHashEntry& a, const FactoryHashEntry& b) { return a.hash < b.hash; }, AssignHash);
    }
    if (pTable->nameCount != 0) SortFactoryNames(pTable->names, pTable->nameCount - 1);
}

const FactoryEntry* FindFactoryByExtension(FactoryTable* pTable, const sead::SafeString& extension) {
    const u32 hash = HashName(extension.cstr());
    if (hash == pTable->lastHash) return pTable->pLastEntry;

    // the hash's entry: a binary search
    const s32 last = pTable->hashCount - 1;
    const u32 capacity = static_cast<u32>(pTable->hashes.size());
    if (static_cast<u32>(last) >= capacity) return nullptr;
    const FactoryHashEntry* pHashes = pTable->hashes.data();
    s32 found = 0;
    if (pTable->hashCount >= 2) {
        s32 low = 0;
        s32 high = last;
        bool isFound = false;
        do {
            const s32 middle = (low + high) / 2;
            const u32 middleHash = pHashes[middle].hash;
            if (middleHash == hash) {
                found = middle;
                isFound = true;
                break;
            }
            if (middleHash < hash) {
                low = middle + 1;
            } else {
                high = middle - 1;
            }
        } while (low < high);
        if (!isFound) {
            if (pHashes[low].hash != hash) return nullptr;
            found = low;
        }
    } else if (pHashes[0].hash != hash) {
        return nullptr;
    }
    if (found < 0) return nullptr;
    const FactoryHashEntry& entry = pHashes[static_cast<u32>(found) < capacity ? found : 0];

    // a collided hash: the entry's only when the extension is its factory's
    if (entry.isCollided != 1 || GetFactoryName(pTable->ppEntries[entry.index]).isEqual(extension)) {
        pTable->lastHash = hash;
        pTable->pLastEntry = pTable->ppEntries[entry.index];
        if (entry.index != kNoIndex) return pTable->pLastEntry;
    }
    return FindByName(pTable, extension);
}

const FactoryEntry* FindFactory(FactoryTable* pTable, const sead::SafeString* pPath) {
    const char* pScan = pPath->cstr();
    u32 steps = 0;
    char c = *pScan;
    while (c != '\0') {
        s32 advance = 1;
        if (c == '.') {
            const char* pExtension = pScan + 1;
            u8 e = static_cast<u8>(*pExtension);
            if (e == 0) break;
            bool isExtension = true;
            for (u32 i = 0; e != 0; ++i) {
                const u32 bit = e - 0x20u;
                if (bit <= 0x3c && ((u64{1} << bit) & kNotInExtension) != 0) {
                    isExtension = false;
                    break;
                }
                if (i == kMaxExtensionLength) break;
                e = static_cast<u8>(pScan[2 + i]);
            }
            if (isExtension) {
                if (const FactoryEntry* pEntry = FindFactoryByExtension(pTable, sead::SafeString(pExtension))) return pEntry;
                // the later dots' extensions
                const char* pLater = pScan + 2;
                for (u32 left = kMaxExtensionLength; left != 0; --left, ++pLater) {
                    if (*pLater == '.') {
                        ++pLater;
                        if (*pLater == '\0') break;
                        if (const FactoryEntry* pEntry = FindFactoryByExtension(pTable, sead::SafeString(pLater))) return pEntry;
                    } else if (*pLater == '\0') {
                        break;
                    }
                }
                break;
            }
            advance = 2;
        }
        if (++steps == kMaxPathSteps) break;
        pScan += advance;
        c = *pScan;
    }
    return FindFactoryByExtension(pTable, sead::SafeString(engine::pEmptyString));
}

}  // namespace engine::res
