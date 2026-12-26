#include "ounce/ounce_Passes.h"

#include "hos.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/os/os_ReaderWriterLock.h"
#include "vk_CommandList.h"

namespace {

constexpr int kMaxKeys = 256;
struct KeyEntry {
    uint64_t key = 0;
    uint64_t hash = 0;
};
KeyEntry g_keys[kMaxKeys];
int g_nkeys = 0;

nn::os::ReaderWriterLockType& KeysLock() {
    static nn::os::ReaderWriterLockType s_lock{};
    return s_lock;
}

uint64_t KeyHash(uint64_t a) {
    if (!hos_guest_range(a, 0x70)) return 0;
    const auto* p = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(a));
    uint64_t h = 0xcbf29ce484222325ull;
    for (int i = 0; i < 0x70; ++i) h = (h ^ p[i]) * 0x100000001b3ull;
    return h | 1;
}

void KeyNote(uint64_t key) {
    const uint64_t h = KeyHash(key);
    if (!h) return;
    auto& lock = KeysLock();
    nn::os::AcquireReadLock(&lock);
    int found = 0;
    for (int i = 0; i < g_nkeys; ++i) {
        if (g_keys[i].key == key) {
            found = g_keys[i].hash == h ? 1 : 2;
            break;
        }
    }
    nn::os::ReleaseReadLock(&lock);
    if (found == 1) return;

    nn::os::AcquireWriteLock(&lock);
    int i = 0;
    for (; i < g_nkeys; ++i) {
        if (g_keys[i].key == key) break;
    }
    if (i == g_nkeys && g_nkeys < kMaxKeys) ++g_nkeys;
    if (i < kMaxKeys) {
        g_keys[i].key = key;
        g_keys[i].hash = h;
    }
    nn::os::ReleaseWriteLock(&lock);
}

int KeysByBytes(uint64_t a, uint64_t* out, int cap) {
    const uint64_t h = KeyHash(a);
    int k = 0;
    auto& lock = KeysLock();
    nn::os::AcquireReadLock(&lock);
    for (int i = 0; i < g_nkeys && k < cap; ++i) {
        if (g_keys[i].hash == h) out[k++] = g_keys[i].key;
    }
    nn::os::ReleaseReadLock(&lock);
    return k;
}

int KeyKnown(uint64_t key) {
    int k = 0;
    auto& lock = KeysLock();
    nn::os::AcquireReadLock(&lock);
    for (int i = 0; i < g_nkeys; ++i) {
        if (g_keys[i].key == key) {
            k = 1;
            break;
        }
    }
    nn::os::ReleaseReadLock(&lock);
    return k;
}

void InlinePass(int nk, const uint64_t* ks, uint64_t drawctx, bool hasJobs) {
    const uint64_t cmd = hos_guest_range(drawctx + 216, 8)
                             ? *reinterpret_cast<const uint64_t*>(static_cast<uintptr_t>(drawctx + 216))
                             : 0;
    if (!nk) return;
    nn::gfx::NativeCommandList* const pList = nn::gfx::CommandBuffer(reinterpret_cast<NvnCommandBufferObject*>(cmd)).GetOpenList();
    for (int i = 0; i < nk; ++i) vk::NoteInlinePass(pList, ks[i], hasJobs);
}

}  // namespace

namespace ounce {

bool KnowsPass(const gsys::RenderPassKey& passKey) {
    const uint64_t key = reinterpret_cast<uint64_t>(&passKey);
    KeyNote(key);
    return vk::KnowsPassFormats(key);
}

void InlinePassNote(const void* pKey, void* pHolder, bool isViewPass, bool hasJobs) {
    const uint64_t key = reinterpret_cast<uint64_t>(pKey);
    const uint64_t drawctx = reinterpret_cast<uint64_t>(pHolder);
    uint64_t ks[8];
    if (isViewPass) InlinePass(KeyKnown(key), &key, drawctx, hasJobs);
    else InlinePass(KeysByBytes(key, ks, 8), ks, drawctx, hasJobs);
}

}  // namespace ounce
