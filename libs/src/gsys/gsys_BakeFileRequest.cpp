#include <cstring>

#include "gsys/gsys_BakeStream.h"

namespace gsys {

void BakeFileQueue::Remove(const BakeFileRequest& request) {
    if (unk50 == nullptr) return;
    nn::os::LockMutex(&mutex);
    for (u64 i = read; i < write; ++i) {
        Entry& entry = capacity != 0 ? pEntries[static_cast<u64>(capacity - 1) & i] : pEntries[0];
        if (entry.pRequest == &request) entry.pRequest = nullptr;
    }
    nn::os::UnlockMutex(&mutex);
}

bool BakeFileRequest::IsFile(const sead::BufferedSafeString& path) {
    name.terminate();
    return std::strcmp(name.cstr(), path.cstr()) == 0;
}

void BakeFileRequest::Unload() {
    BakeFileOwner* pDestroyer = pOwner != nullptr ? pOwner : pDefaultOwner;
    if (pDestroyer != nullptr && pObject != nullptr) pDestroyer->Destroy(pObject);
    pObject = nullptr;
    unk38 = nullptr;
    for (BakeFileHandle& handle : handles) handle.Release();
    ReleaseResourceLoad(load);
}

bool BakeFileRequest::Request(const sead::BufferedSafeString& path) {
    nn::os::LockMutex(&mutex);
    bool isTaken = false;
    switch (state) {
    case State::Idle:
        name.copy(path.cstr());
        if (GetBakeFileQueue().Push(*this)) {
            state = State::Queued;
            isTaken = true;
        }
        break;
    case State::Queued:
        isTaken = IsFile(path);
        if (!isTaken) {
            GetBakeFileQueue().Remove(*this);
            state = State::Idle;
        }
        break;
    case State::Loading:
        isTaken = IsFile(path);
        break;
    case State::Loaded:
        isTaken = IsFile(path);
        if (!isTaken) {
            Unload();
            state = State::Idle;
        }
        break;
    }
    nn::os::UnlockMutex(&mutex);
    return isTaken;
}

}  // namespace gsys
