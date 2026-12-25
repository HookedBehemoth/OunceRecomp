#include "guest_FixedAddresses.h"

#include <algorithm>
#include <iterator>
#include <utility>

#include "host/host_Log.h"

namespace guest {

namespace {

constexpr uint64_t HashName(const char* pName) {   // (FNV-1a)
    uint64_t hash = 1469598103934665603u;
    for (; *pName; ++pName) hash = (hash ^ static_cast<uint8_t>(*pName)) * 1099511628211u;
    return hash;
}

constexpr uint64_t AlignUp(uint64_t value, uint64_t alignment) { return (value + alignment - 1) & ~(alignment - 1); }

}  // namespace

int FixedAddresses::GetNameIndex(uint64_t owner, uint64_t name) {
    const Key* pEnd = m_Keys + m_KeyCount;
    const Key* pKey = std::find_if(std::cbegin(m_Keys), pEnd, [&](const Key& key) { return key.owner == owner && key.name == name; });
    if (pKey != pEnd) return pKey->nameIndex;
    Name* pNamesEnd = m_Names + m_NameCount;
    Name* pName = std::find_if(m_Names, pNamesEnd, [&](const Name& row) { return row.name == name; });
    if (pName == pNamesEnd) {
        if (m_NameCount == kNames) return 0;   // (its threads' windows are then the next free ones)
        m_Names[m_NameCount++] = {name, 0};
    }
    return pName->ownerCount++;
}

uint32_t FixedAddresses::ClaimWindow(uint64_t hash, const char* pName, uint64_t size) {
    constexpr int kMostLogged = 32;
    const uint32_t first = static_cast<uint32_t>(hash >> 40) % kWindows;
    uint32_t window = first, probes = 0;
    while (IsTaken(window)) {
        if (++probes == kWindows) return kWindows;
        window = (window + 1) % kWindows;
    }
    SetTaken(window);
    if (probes != 0 && m_LoggedProbes < kMostLogged) {
        ++m_LoggedProbes;
        host::Log("mem: thread %s, size %#llx: its address window %u was taken, %u on", pName, static_cast<unsigned long long>(size), first, probes);
    }
    return window;
}

FixedAddresses::Key* FixedAddresses::FindKey(uint64_t owner, const char* pName, uint64_t size) {
    const uint64_t name = HashName(pName);
    for (int i = 0; i < m_KeyCount; ++i) {
        Key& key = m_Keys[i];
        if (key.owner == owner && key.name == name && key.size == size) return &key;
    }
    if (m_KeyCount == kKeys) return nullptr;
    const int nameIndex = GetNameIndex(owner, name);
    const uint64_t hash = (name ^ static_cast<uint64_t>(nameIndex) * 0x9e3779b97f4a7c15u ^ size * 0xc2b2ae3d27d4eb4fu) * 0xff51afd7ed558ccdu;
    const uint32_t window = ClaimWindow(hash, pName, size);
    if (window == kWindows) return nullptr;
    Key& key = m_Keys[m_KeyCount++];
    key = {owner, name, size, nameIndex, window, GetWindowBase(window)};
    return &key;
}

/// A full window, or a region larger than one: the next windows free in a row, for this key from now on
bool FixedAddresses::MoveOn(Key& key, uint64_t size, uint64_t alignment) {
    const uint64_t count = (size + alignment + (uint64_t{1} << kWindowBits) - 1) >> kWindowBits;
    uint32_t window = (key.window + 1) % kWindows;
    for (uint32_t seen = 0;;) {
        uint32_t free = 0;
        while (free < count && window + free < kWindows && !IsTaken(window + free)) ++free;
        if (free == count) break;
        seen += free + 1;
        if (seen >= 2 * kWindows) return false;   // (each window looked at, a row across where it began too)
        window = (window + free + 1) % kWindows;
    }
    for (uint32_t i = 0; i < count; ++i) SetTaken(window + i);
    key.window = window + static_cast<uint32_t>(count) - 1;
    key.next = GetWindowBase(window);
    return true;
}

uint64_t FixedAddresses::Take(uint64_t owner, const char* pName, uint64_t size, uint64_t alignment) {
    Key* pKey = FindKey(owner, pName, size);
    const auto isFull = [&] { return AlignUp(pKey->next, alignment) + size > GetWindowBase(uint64_t{pKey->window} + 1); };
    if (!pKey || (isFull() && !MoveOn(*pKey, size, alignment))) {
        if (!std::exchange(m_IsFullLogged, true)) {
            host::Log("mem: no fixed address is free for thread %s's %#llx bytes (%d rows of %d in use): the system chooses such regions' addresses", pName,
                      static_cast<unsigned long long>(size), m_KeyCount, kKeys);
        }
        return 0;
    }
    const uint64_t address = AlignUp(pKey->next, alignment);
    pKey->next = address + size;
    return address;
}

void FixedAddresses::Forget(uint64_t owner) {
    const Key* pEnd = std::remove_if(m_Keys, m_Keys + m_KeyCount, [&](const Key& key) { return key.owner == owner; });
    m_KeyCount = static_cast<int>(pEnd - m_Keys);
}

}  // namespace guest
