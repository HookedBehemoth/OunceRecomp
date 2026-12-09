#include "agl/agl_TexNameLock.h"

#include <cstring>

#include "agl/agl_TexResMgr.h"

namespace agl {

TexNameKey TexNameKey::Make(const char* pName) {
    TexNameKey key;
    key.hash = CalcTextureNameHash(pName);
    key.pName = pName;
    return key;
}

s32 TexNameKey::Compare(const TexNameKey& other) const {
    if (hash != other.hash) return hash < other.hash ? -1 : 1;
    return pName == other.pName ? 0 : std::strcmp(pName, other.pName);
}

TexNameLock* TexNameLocks::FindOrCreate(const TexNameKey& key) {
    if (auto* pNode = locks.Find(key)) return &pNode->value;

    // (the engine's list has no offset of its own: the link is TexLockName::link, always)
    TexLockName* pName = nullptr;
    if (static_cast<s32>(names.count) < names.capacity) pName = new (names.freeObjects.get()) TexLockName;
    pName->link.insertBefore(names.head);
    ++names.count;
    pName->text.copy(key.pName);
    pName->text.terminate();
    TexNameKey ownKey;
    ownKey.hash = key.hash;
    ownKey.pName = pName->text.cstr();
    TexNameLock& lock = locks.Insert(ownKey)->value;
    nn::os::InitializeMutex(&lock.mutex, true, 0);
    lock.key = ownKey;
    lock.pName = pName;
    return &lock;
}

TexNameLock* TexNameLocks::Acquire(const TexNameKey& key) {
    nn::os::LockMutex(&mutex);
    TexNameLock* pLock = FindOrCreate(key);
    ++pLock->holders;
    nn::os::UnlockMutex(&mutex);
    nn::os::LockMutex(&pLock->mutex);
    return pLock;
}

void TexNameLocks::Release(TexNameLock* pLock) {
    nn::os::UnlockMutex(&pLock->mutex);
    nn::os::LockMutex(&mutex);
    if (--pLock->holders == 0) {
        TexLockName* pName = pLock->pName;
        if (auto* pNode = locks.Find(pLock->key)) {
            nn::os::FinalizeMutex(&pNode->value.mutex);
            locks.Erase(*pNode);
        }
        pName->link.unlink();
        --names.count;
        names.freeObjects.put(pName);
    }
    nn::os::UnlockMutex(&mutex);
}

TexNameLockGuard::TexNameLockGuard(TexResMgr& mgr, const TexNameKey& key) : m_pLock(mgr.nameLocks.Acquire(key)), m_pMgr(&mgr) {}

TexNameLockGuard::~TexNameLockGuard() {
    Release();
}

void TexNameLockGuard::Release() {
    if (m_pLock == nullptr) return;
    TexNameLock* pLock = m_pLock;
    m_pLock = nullptr;
    m_pMgr->nameLocks.Release(pLock);
}

}  // namespace agl
