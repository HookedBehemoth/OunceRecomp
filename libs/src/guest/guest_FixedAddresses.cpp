#include "guest_FixedAddresses.h"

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

int FixedAddresses::FindNameIndex(const Thread* pOwner, uint64_t name) {
    int index = 0;
    for (int i = 0; i < m_NameCount; ++i) {
        if (m_Names[i].name != name) continue;
        if (m_Names[i].pOwner == pOwner) return m_Names[i].index;
        ++index;
    }
    if (m_NameCount < kNames) m_Names[m_NameCount++] = {pOwner, name, index};
    return index;
}

uint32_t FixedAddresses::ClaimWindow(uint64_t hash, const char* pName, uint64_t size) {
    const uint32_t first = static_cast<uint32_t>(hash >> 40) % kWindows;
    uint32_t window = first, probes = 0;
    while (IsTaken(window)) {
        if (++probes == kWindows) host::Fatal("mem: the fixed address regions' %u windows are taken", kWindows);
        window = (window + 1) % kWindows;
    }
    SetTaken(window);
    if (probes != 0) {
        host::Log("mem: thread %s, size %#llx: its address window %u was taken, %u on", pName, static_cast<unsigned long long>(size), first, probes);
    }
    return window;
}

FixedAddresses::Key& FixedAddresses::FindKey(const Thread* pOwner, const char* pName, uint64_t size) {
    const uint64_t name = HashName(pName);
    for (int i = 0; i < m_KeyCount; ++i) {
        Key& key = m_Keys[i];
        if (key.pOwner == pOwner && key.name == name && key.size == size) return key;
    }
    if (m_KeyCount == kKeys) host::Fatal("mem: more than %d fixed address windows asked for", kKeys);
    const uint64_t index = static_cast<uint64_t>(FindNameIndex(pOwner, name));
    const uint64_t hash = (name ^ index * 0x9e3779b97f4a7c15u ^ size * 0xc2b2ae3d27d4eb4fu) * 0xff51afd7ed558ccdu;
    const uint32_t window = ClaimWindow(hash, pName, size);
    Key& key = m_Keys[m_KeyCount++];
    key = {pOwner, name, size, window, GetWindowBase(window)};
    return key;
}

/// A full window, or a region larger than one: the next windows free in a row, for this key from now on
void FixedAddresses::MoveOn(Key& key, uint64_t size, uint64_t alignment) {
    const uint32_t count = static_cast<uint32_t>((size + alignment + (uint64_t{1} << kWindowBits) - 1) >> kWindowBits);
    uint32_t window = (key.window + 1) % kWindows;
    for (;;) {
        uint32_t free = 0;
        while (free < count && window + free < kWindows && !IsTaken(window + free)) ++free;
        if (free == count) break;
        window = (window + free + 1) % kWindows;
    }
    for (uint32_t i = 0; i < count; ++i) SetTaken(window + i);
    key.window = window + count - 1;
    key.next = GetWindowBase(window);
}

uint64_t FixedAddresses::Take(const Thread* pOwner, const char* pName, uint64_t size, uint64_t alignment) {
    Key& key = FindKey(pOwner, pName, size);
    if (AlignUp(key.next, alignment) + size > GetWindowBase(uint64_t{key.window} + 1)) MoveOn(key, size, alignment);
    const uint64_t address = AlignUp(key.next, alignment);
    key.next = address + size;
    return address;
}

}  // namespace guest
