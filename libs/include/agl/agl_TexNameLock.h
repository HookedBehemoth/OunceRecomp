#pragma once

#include "nn/os/os_Mutex.h"
#include "sead/sead_Hash.h"
#include "sead/sead_ObjList.h"
#include "sead/sead_SafeString.h"
#include "sead/sead_TreeMap.h"

namespace agl {

inline u32 CalcTextureNameHash(const char* pStr) {
    return pStr ? sead::HashCRC32::calcStringHash(pStr) : 0;
}

/// A texture's name with its hash; ordered by hash, then by text
struct TexNameKey {
    u32 hash = 0;
    u32 reserved04 = 0;
    const char* pName = nullptr;

    static TexNameKey Make(const char* pName);
    s32 Compare(const TexNameKey& other) const;
    bool operator==(const TexNameKey& other) const { return Compare(other) == 0; }
};
static_assert(NN_OFFSETOF(TexNameKey, pName) == 0x08);
static_assert(sizeof(TexNameKey) == 0x10);

/// A name's text, for as long as someone holds its lock
struct TexLockName {
    sead::FixedSafeString<0x100> text;
    sead::ListNode link{};                  // +0x110
};
static_assert(NN_OFFSETOF(TexLockName, link) == 0x110);
static_assert(sizeof(TexLockName) == 0x120);

/// The lock of one texture name
struct TexNameLock {
    nn::os::MutexType mutex;
    TexNameKey key;                         // +0x20
    TexLockName* pName = nullptr;           // +0x30
    s32 holders = 0;                        // +0x38
};
static_assert(NN_OFFSETOF(TexNameLock, key) == 0x20);
static_assert(NN_OFFSETOF(TexNameLock, pName) == 0x30);
static_assert(NN_OFFSETOF(TexNameLock, holders) == 0x38);

/// The locks of the names in use. A name is cut to 255 characters. The engine has no check for a full pool: it writes through null.
struct TexNameLocks {
    nn::os::MutexType mutex;
    sead::TreeMap<TexNameKey, TexNameLock> locks;   // +0x20
    sead::ObjList<TexLockName> names;               // +0x40: its offset is not kept (the engine's code knows the link's)

    TexNameLock* Acquire(const TexNameKey& key);
    void Release(TexNameLock* pLock);

private:
    TexNameLock* FindOrCreate(const TexNameKey& key);
};
static_assert(NN_OFFSETOF(TexNameLocks, locks) == 0x20);
static_assert(NN_OFFSETOF(TexNameLocks, names) == 0x40);
static_assert(sizeof(TexNameLocks) == 0x70);
static_assert(sizeof(sead::TreeMap<TexNameKey, TexNameLock>::Node) == 0x68);

}  // namespace agl
