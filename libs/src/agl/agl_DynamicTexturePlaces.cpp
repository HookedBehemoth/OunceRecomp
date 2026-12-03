#include "agl/agl_DynamicTexturePlaces.h"

#include <algorithm>
#include <cstring>

#include "engine/engine_Calls.h"

namespace agl {

namespace {

constexpr u64 kNoOffset = ~u64{0};
constexpr u64 kSlotAlignment = 0x10000;
constexpr u64 kMaxAlignment = 0x1000000;
// The renderer allocates the range's memory in chunks, each with the first slot in it (GPU_TRANSIENT_BLOCK). No slot crosses
// a chunk's edge
constexpr u64 kChunkSize = u64{128} << 20;
// Large slots go to the range's end, the others to its beginning: many small ones that come and go would else cut up
// the room the large ones need
constexpr u64 kLargeSlot = u64{8} << 20;
// Presents after a slot's last use: until another image may have its memory (the lists that used the last one are sent), and
// until it is given up for the room. Those idle for long go before a chunk is added
constexpr u64 kReuseAfter = 3;
constexpr u64 kIdleShort = 8;
constexpr u64 kIdleLong = 120;
constexpr usize kMaxParked = 512;
constexpr u32 kMinSpareBlocks = 16;

u64 AlignUp(u64 value, u64 alignment) { return (value + alignment - 1) & ~(alignment - 1); }
u64 AlignDown(u64 value, u64 alignment) { return value & ~(alignment - 1); }

DynamicTextureArena& GetArena(const DynamicTextureAllocator& allocator, const DynamicTexture& texture) {
    const u32 index = texture.recordIndex;
    return allocator.ppRecords[index < allocator.recordCount ? index : 0u]->GetArena(texture.pLane->arenaIndex);
}

/// A parked texture keeps the block of the worker that first asked for it, so one worker's arena could fill up
bool IsTight(const DynamicTextureArena& arena) {
    return arena.usedSize * 100 > arena.end * engine::GetCalls().park_fill() || arena.spare.count < kMinSpareBlocks;
}

}  // namespace

bool DynamicTextureRequest::IsSameFamily(const DynamicTextureRequest& other) const {
    return caller == other.caller && desc.pName == other.desc.pName && desc.format == other.desc.format && desc.type == other.desc.type &&
           desc.depth == other.desc.depth && desc.mipLevels == other.desc.mipLevels;
}

bool DynamicTextureRequest::IsSameSize(const DynamicTextureRequest& other) const {
    return desc.width == other.desc.width && desc.height == other.desc.height;
}

bool DynamicTextureRequest::IsSame(const DynamicTextureRequest& other) const {
    return IsSameFamily(other) && IsSameSize(other) && pAllocator == other.pAllocator && allocFlags == other.allocFlags &&
           desc.pExtra == other.desc.pExtra && desc.unk28 == other.desc.unk28 && desc.samples == other.desc.samples && desc.unk30 == other.desc.unk30;
}

/// (one with pExtra too: no texture has an extra part, see DynamicTexture::SetUpStorage, so pExtra is never written)
bool DynamicTextureRequest::IsPlaceable() const {
    return (allocFlags & DynamicTextureAllocator::AllocFlag_Transient) != 0;
}

bool DynamicTextureRequest::HasSizeClasses() const {
    return desc.pName != nullptr && std::strcmp(desc.pName, "local_shadow_depth") == 0;
}

DynamicTexturePlaces& GetDynamicTexturePlaces() {
    static DynamicTexturePlaces s_Places;
    return s_Places;
}

DynamicTexture* DynamicTexturePlaces::TakeParked(const DynamicTextureRequest& request, DynamicTexture** pTight) {
    const std::lock_guard lock(m_Mutex);
    m_Counts.allocations++;
    *pTight = nullptr;
    if (!request.IsPlaceable()) return nullptr;
    const auto it = std::find_if(m_Parked.begin(), m_Parked.end(), [&](const Parked& parked) { return parked.request.IsSame(request); });
    if (it == m_Parked.end()) return nullptr;
    DynamicTexture* pTexture = it->pTexture;
    m_Parked.erase(it);
    if (IsTight(GetArena(*request.pAllocator, *pTexture))) {
        *pTight = pTexture;
        m_Counts.released++;
        return nullptr;
    }
    if (Slot* pSlot = FindSlot(pTexture->pBlock)) pSlot->lastPresent = m_Present;
    m_Counts.givenAgain++;
    return pTexture;
}

bool DynamicTexturePlaces::Park(DynamicTexture& texture) {
    const std::lock_guard lock(m_Mutex);
    if (texture.pBlock == nullptr || texture.pBlock->ownMemory.pPool != nullptr || m_Parked.size() == kMaxParked) return false;
    Slot* pSlot = FindSlot(texture.pBlock);
    if (pSlot == nullptr) return false;
    pSlot->lastPresent = m_Present;
    m_Parked.push_back({pSlot->request, &texture, m_Present});
    m_Counts.parked++;
    return true;
}

void DynamicTexturePlaces::Leave(const DynamicTextureBlock& block) {
    const std::lock_guard lock(m_Mutex);
    if (Slot* pSlot = FindSlot(&block)) {
        pSlot->pBlock = nullptr;
        pSlot->lastPresent = m_Present;
    }
}

std::vector<DynamicTexturePlaces::Parked> DynamicTexturePlaces::TakeExpired() {
    const std::lock_guard lock(m_Mutex);
    if (m_LastExpiry == m_Present) return {};
    m_LastExpiry = m_Present;
    std::vector<Parked> expired = std::move(m_Stolen);
    m_Stolen.clear();
    const u64 parkedPresents = engine::GetCalls().park_frames();
    const auto kept = std::stable_partition(m_Parked.begin(), m_Parked.end(),
                                            [&](const Parked& parked) { return parked.present + parkedPresents > m_Present; });
    expired.insert(expired.end(), kept, m_Parked.end());
    m_Parked.erase(kept, m_Parked.end());
    m_Counts.released += expired.size();
    return expired;
}

bool DynamicTexturePlaces::MakeRange(const detail::MemoryPool& pool) {
    if (m_State != State::NotMade) return m_State == State::Made && m_pPool == &pool;
    u64 poolSize = 0;
    const u64 address = engine::GetCalls().virtual_pool_range(&pool, &poolSize);
    if (address == 0) return false;
    m_pPool = &pool;
    m_PoolAddress = address;
    m_Begin = poolSize;
    m_End = poolSize + engine::GetCalls().transient_range_size(poolSize);
    m_Counts.rangeSize = m_End - m_Begin;
    m_State = engine::GetCalls().transient_pool(address + m_Begin, address + m_End) != 0 ? State::Made : State::Failed;
    return m_State == State::Made;
}

void DynamicTexturePlaces::Place(DynamicTextureBlock& block, const DynamicTextureRequest& request, const DynamicTextureShape& shape) {
    if (!request.IsPlaceable() || block.memory.pPool == nullptr) return;
    const engine::Calls& calls = engine::GetCalls();
    u64 alignment = 0;
    const u64 imageSize = calls.transient_image_need(shape.type, shape.nvnFormat, shape.samples, shape.width, shape.height, shape.depth,
                                                     shape.levels, &alignment);
    const u64 textureAlignment = static_cast<u64>(static_cast<s64>(shape.alignment));
    const bool isAligned = (textureAlignment & (textureAlignment - 1)) == 0 && textureAlignment <= kMaxAlignment && alignment <= kSlotAlignment;

    const std::lock_guard lock(m_Mutex);
    m_Counts.placed++;
    u64 offset = kNoOffset;
    if (isAligned && MakeRange(*block.memory.pPool)) {
        offset = GetPlace(block, request, std::max(imageSize, block.size), std::max(textureAlignment, kSlotAlignment));
    }
    if (offset == kNoOffset) {
        m_Counts.outside++;
        calls.transient_outside(request.desc.pName, shape.width, shape.height, block.size);
        return;
    }
    if (block.secondMemory.pPool != nullptr) block.secondMemory.offset += offset - block.memory.offset;
    block.memory.offset = offset;
}

/// The offset of a slot that the block has from now
u64 DynamicTexturePlaces::GetPlace(const DynamicTextureBlock& block, const DynamicTextureRequest& request, u64 size, u64 alignment) {
    if (Slot* pOld = FindSlot(&block)) pOld->pBlock = nullptr;   // (the arena had the block back some other way)
    u32 familyCount = 0;
    u32 usedCount = 0;
    Slot* pSlot = FindFree(request, size, alignment, &familyCount, &usedCount);
    if (pSlot == nullptr) {
        // A family seen before changes its size, or has more textures: some room for the next size
        const bool isGrowing = familyCount != 0 && !request.HasSizeClasses();
        pSlot = Make(request, AlignUp(isGrowing ? size + size / 4 : size, kSlotAlignment), alignment, usedCount);
    }
    if (pSlot == nullptr) pSlot = Steal(size, alignment);
    if (pSlot == nullptr) return kNoOffset;
    pSlot->pBlock = &block;
    pSlot->request = request;
    pSlot->number = usedCount;
    pSlot->lastPresent = m_Present;
    engine::GetCalls().transient_slot(m_PoolAddress + pSlot->offset, pSlot->size);
    return pSlot->offset;
}

/// A free slot of the family: of the same size the first one, else the smallest
DynamicTexturePlaces::Slot* DynamicTexturePlaces::FindFree(const DynamicTextureRequest& request, u64 size, u64 alignment, u32* pFamilyCount,
                                                           u32* pUsedCount) {
    Slot* pSame = nullptr;
    Slot* pOther = nullptr;
    for (Slot& slot : m_Slots) {
        if (!slot.request.IsSameFamily(request)) continue;
        ++*pFamilyCount;
        if (slot.pBlock != nullptr) {
            ++*pUsedCount;
            continue;
        }
        if (slot.size < size || AlignDown(slot.offset, alignment) != slot.offset) continue;
        if (slot.request.IsSameSize(request)) {
            if (pSame == nullptr || slot.number < pSame->number) pSame = &slot;
        } else if (slot.lastPresent + kReuseAfter <= m_Present) {
            if (pOther == nullptr || slot.size < pOther->size) pOther = &slot;
        }
    }
    return pSame != nullptr ? pSame : pOther;
}

DynamicTexturePlaces::Slot* DynamicTexturePlaces::Make(const DynamicTextureRequest& request, u64 size, u64 alignment, u32 number) {
    const u64 offset = MakeRoom(size, alignment);
    if (offset == kNoOffset) return nullptr;
    m_BackedChunks |= u64{1} << GetChunk(offset);
    Slot slot;
    slot.offset = offset;
    slot.size = size;
    m_Counts.slotsMade++;
    m_Counts.slotSize += size;
    m_Counts.peakSlotSize = std::max(m_Counts.peakSlotSize, m_Counts.slotSize);
    const auto next = std::lower_bound(m_Slots.begin(), m_Slots.end(), offset, [](const Slot& a, u64 b) { return a.offset < b; });
    return &*m_Slots.insert(next, slot);
}

/// The smallest slot of a parked texture that nobody asked for lately
DynamicTexturePlaces::Slot* DynamicTexturePlaces::Steal(u64 size, u64 alignment) {
    Slot* pFound = nullptr;
    auto found = m_Parked.end();
    for (auto it = m_Parked.begin(); it != m_Parked.end(); ++it) {
        if (it->present + kReuseAfter > m_Present) continue;
        Slot* pSlot = FindSlot(it->pTexture->pBlock);
        if (pSlot == nullptr || pSlot->size < size || AlignDown(pSlot->offset, alignment) != pSlot->offset) continue;
        if (pFound != nullptr && pSlot->size >= pFound->size) continue;
        pFound = pSlot;
        found = it;
    }
    if (pFound == nullptr) return nullptr;
    m_Stolen.push_back(*found);
    m_Parked.erase(found);
    m_Counts.stolen++;
    return pFound;
}

u64 DynamicTexturePlaces::MakeRoom(u64 size, u64 alignment) {
    if (size > kChunkSize) return kNoOffset;
    for (const u64 idlePresents : {kIdleLong, kIdleShort, kReuseAfter}) {
        do {
            const u64 offset = FindGap(size, alignment, idlePresents == kIdleLong);
            if (offset != kNoOffset) return offset;
        } while (EvictOldest(idlePresents));
    }
    return kNoOffset;
}

/// Gives up the free slot that is idle the longest
bool DynamicTexturePlaces::EvictOldest(u64 idlePresents) {
    auto oldest = m_Slots.end();
    for (auto it = m_Slots.begin(); it != m_Slots.end(); ++it) {
        if (it->pBlock != nullptr || it->lastPresent + idlePresents > m_Present) continue;
        if (oldest == m_Slots.end() || it->lastPresent < oldest->lastPresent) oldest = it;
    }
    if (oldest == m_Slots.end()) return false;
    engine::GetCalls().transient_slot(m_PoolAddress + oldest->offset, 0);
    m_Counts.slotSize -= oldest->size;
    m_Counts.evicted++;
    m_Slots.erase(oldest);
    return true;
}

/// The lowest place between the slots; the highest for a large one
u64 DynamicTexturePlaces::FindGap(u64 size, u64 alignment, bool isBackedOnly) const {
    const bool isLarge = size >= kLargeSlot;
    u64 found = kNoOffset;
    u64 begin = m_Begin;
    for (usize i = 0; i <= m_Slots.size(); ++i) {
        const u64 end = i < m_Slots.size() ? m_Slots[i].offset : m_End;
        const u64 offset = isLarge ? FitHigh(begin, end, size, alignment, isBackedOnly) : FitLow(begin, end, size, alignment, isBackedOnly);
        if (offset != kNoOffset) {
            if (!isLarge) return offset;
            found = offset;
        }
        if (i < m_Slots.size()) begin = m_Slots[i].GetEnd();
    }
    return found;
}

u64 DynamicTexturePlaces::FitLow(u64 begin, u64 end, u64 size, u64 alignment, bool isBackedOnly) const {
    u64 offset = AlignUp(begin, alignment);
    while (offset + size <= end) {
        const u64 chunk = GetChunk(offset);
        if (GetChunk(offset + size - 1) == chunk && IsUsable(chunk, isBackedOnly)) return offset;
        offset = AlignUp(GetChunkBegin(chunk + 1), alignment);
    }
    return kNoOffset;
}

u64 DynamicTexturePlaces::FitHigh(u64 begin, u64 end, u64 size, u64 alignment, bool isBackedOnly) const {
    u64 last = end;   // the slot's end is at most here
    while (last >= begin + size) {
        const u64 offset = AlignDown(last - size, alignment);
        if (offset < begin) break;
        const u64 chunk = GetChunk(offset + size - 1);
        if (GetChunk(offset) == chunk && IsUsable(chunk, isBackedOnly)) return offset;
        last = GetChunkBegin(chunk);
    }
    return kNoOffset;
}

u64 DynamicTexturePlaces::GetChunk(u64 offset) const { return (offset - m_Begin) / kChunkSize; }
u64 DynamicTexturePlaces::GetChunkBegin(u64 chunk) const { return m_Begin + chunk * kChunkSize; }

bool DynamicTexturePlaces::IsUsable(u64 chunk, bool isBackedOnly) const {
    return !isBackedOnly || (m_BackedChunks & (u64{1} << chunk)) != 0;
}

DynamicTexturePlaces::Slot* DynamicTexturePlaces::FindSlot(const DynamicTextureBlock* pBlock) {
    if (pBlock == nullptr) return nullptr;
    const auto it = std::find_if(m_Slots.begin(), m_Slots.end(), [&](const Slot& slot) { return slot.pBlock == pBlock; });
    return it != m_Slots.end() ? &*it : nullptr;
}

void DynamicTexturePlaces::Give(const DynamicTexture& texture) {
    if (texture.pBlock == nullptr || texture.textureId == RegisteredTextureData::NoTexture) return;
    const RegisteredTexture& registered = GetRenderManager().GetTexture(texture.textureId);
    if (registered.references < 1 || registered.pHandle == nullptr || registered.pHandle->pObject == nullptr) return;
    u64 address = 0;
    {
        const std::lock_guard lock(m_Mutex);
        if (m_State != State::Made || texture.pBlock->memory.pPool != m_pPool) return;
        address = m_PoolAddress + texture.pBlock->memory.offset;
    }
    engine::GetCalls().target_given(registered.pHandle->pObject->nvnTexture, address);
}

void DynamicTexturePlaces::BeginPresent() {
    const std::lock_guard lock(m_Mutex);
    m_Present++;
    u64 held = 0;
    for (const Slot& slot : m_Slots) {
        if (slot.pBlock != nullptr || slot.lastPresent + kReuseAfter > m_Present) held += slot.size;
    }
    m_Counts.peakHeldSize = std::max(m_Counts.peakHeldSize, held);
}

DynamicTexturePlaces::Counts DynamicTexturePlaces::GetCounts() {
    const std::lock_guard lock(m_Mutex);
    Counts counts = m_Counts;
    counts.slots = static_cast<u32>(m_Slots.size());
    counts.usedSlots = static_cast<u32>(std::count_if(m_Slots.begin(), m_Slots.end(), [](const Slot& slot) { return slot.pBlock != nullptr; }));
    counts.parkedNow = static_cast<u32>(m_Parked.size());
    counts.backedSize = static_cast<u64>(__builtin_popcountll(m_BackedChunks)) * kChunkSize;
    m_Counts.peakHeldSize = 0;
    return counts;
}

}  // namespace agl
