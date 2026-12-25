#include <cstring>

#include "agl/agl_TexResMgr.h"
#include "agl/agl_TextureFile.h"
#include "engine/engine_Calls.h"

namespace agl {

namespace {

constexpr u64 MaxNameLength = 0x400000;

/// The develop heap's room beside the ring of missing names
constexpr u64 DevelopHeapExtra = 0x80000;
constexpr s32 HeapAlignment = 8;
constexpr s32 HeapDirection_Forward = 1;

/// The retry thread (sead::DelegateThread: a thread with its member call at +0xd8)
constexpr u64 RetryThreadSize = 0xe0;
constexpr u64 RetryThreadCallOffset = 0xd8;
constexpr s32 BlockType_NoBlock = 0;
constexpr s64 QuitMessage = 0x7fffffff;
constexpr s32 RetryThreadStackSize = 0x10000;
constexpr s32 RetryThreadQueueSize = 0x20;

/// A system texture's key and texture (the key's second word is left as it was)
void SetSystemTexture(SystemTexture& to, const SystemTexture& made) {
    to.key.hash = made.key.hash;
    to.key.pName = made.key.pName;
    to.pTexture = made.pTexture;
}

/// sead::DelegateThread's constructor: the thread, its table and its member call
sead::Thread* CreateRetryThread(const sead::SafeString& name, TextureMemberCall& call, sead::Heap* pHeap, s32 priority) {
    void* pThread = AllocateObject(RetryThreadSize, pHeap, HeapAlignment);
    ConstructThread(pThread, name, pHeap, priority, BlockType_NoBlock, QuitMessage, RetryThreadStackSize, RetryThreadQueueSize);
    auto* pBytes = static_cast<u8*>(pThread);
    *reinterpret_cast<const void**>(pBytes) = s_DelegateThreadVirtuals;
    *reinterpret_cast<TextureMemberCall**>(pBytes + RetryThreadCallOffset) = &call;
    return static_cast<sead::Thread*>(pThread);
}

/// A pool's nodes from the heap (f_809ee360, f_809ee3f0): none when the count is not positive or the heap is full
template <typename Node>
bool AllocatePool(sead::FreeList& pool, sead::Heap* pHeap, s32 count) {
    if (count < 1) return false;
    void* pNodes = pHeap->TryAlloc(static_cast<u64>(static_cast<u32>(count * static_cast<s32>(sizeof(Node)))), HeapAlignment);
    if (pNodes == nullptr) return false;
    pool.setWork(pNodes, sizeof(Node), count);
    return true;
}

/// A pool's address and offset: the texels' address, or null without the pool's (an engine texture info's)
u64 PoolAddress(u64 base, const void* pPool) {
    const u8* pObject = static_cast<const u8*>(pPool);
    if (pObject) pObject = *reinterpret_cast<const u8* const*>(pObject + 0x10);
    const u64 offset = pObject ? *reinterpret_cast<const u64*>(pObject + 0x100) : 0;
    return offset == 0 ? 0 : base + offset;
}

u32 CalcHash(const char* pName) {
    return pName[0] == '\0' ? 0 : CalcTextureNameHash(pName);
}

/// The ResString's text
const char* NameOf(const TexData& texture) {
    return reinterpret_cast<const char*>(texture.pName + 2);
}

}  // namespace

SystemTexture MakeSystemTexture(const SystemTextureArg& arg) {
    SystemTexture made;
    TexData* pTexture;
    if (const SystemTextureSource* pSource = arg.pInfo) {
        TextureInfoArg info;
        info.pName = arg.pName;
        info.width = pSource->width > 1 ? pSource->width : 1;
        // (the engine's helpers: a 3D texture's height, an array's layers)
        const u32 height = pSource->dimension == 3 ? pSource->height : 1;
        info.height = static_cast<s32>(height) > static_cast<s32>(pSource->height) ? height : pSource->height;
        constexpr u32 LayeredDimensions = 0x350;
        const u32 depth = pSource->dimension <= 9 && ((1u << pSource->dimension) & LayeredDimensions) != 0 ? pSource->depth : 1;
        info.arrayLength = static_cast<s32>(depth) > static_cast<s32>(pSource->depth) ? depth : pSource->depth;
        info.mipCount = pSource->mipCount;
        info.alignment = static_cast<u32>(pSource->alignment);
        info.imageSize = pSource->imageSize;
        info.format = pSource->format;
        info.dimension = pSource->dimension;
        for (s32 i = 0; i < 4; ++i) info.channelMapping[i] = pSource->swizzle[i];
        info.pTexels = reinterpret_cast<const void*>(PoolAddress(pSource->texelsBase, pSource->pPool));
        info.pTexels2 = reinterpret_cast<const void*>(PoolAddress(pSource->texelsBase2, pSource->pPool2));
        info.sampleCount = pSource->sampleCount;
        info.isLinear = pSource->flags64 & 1;
        TexNameKey key;
        key.hash = CalcHash(arg.pName);
        key.pName = arg.pName;
        pTexture = GetTextureDataMgr().AcquireFromInfo(info, key, nullptr, nullptr);
    } else {
        if (arg.pName[0] == '\0') {
            made.key.hash = 0xffffffffu;
            made.key.pName = engine::pEmptyString;
            return made;
        }
        // (the engine checks nothing here: a system texture's file is there)
        TextureFile file(0);
        engine::res::HandleStatus status = engine::res::HandleStatus::NoReason;
        const sead::SafeString path(arg.pName);
        const TexFileData& description = *file.Load(path, status);
        TexNameKey key;
        key.pName = NameOf(description);
        key.hash = CalcHash(key.pName);
        pTexture = GetTextureDataMgr().Acquire(description, key, nullptr, nullptr);
    }
    if (pTexture == nullptr) {
        made.key.hash = 0xffffffffu;
        made.key.pName = engine::pEmptyString;
        return made;
    }
    made.key.pName = NameOf(*pTexture);
    made.key.hash = CalcHash(made.key.pName);
    made.pTexture = pTexture;
    return made;
}

void TexResMgr::Initialize(const TexResMgrArg& arg) {
    pDevice = arg.pDevice;
    if (pPath != arg.pPath) {
        u64 length = 0;
        if (arg.pPath && arg.pPath[0] != '\0') {
            while (length != MaxNameLength && arg.pPath[1 + length] != '\0') ++length;
            length = length == MaxNameLength ? 0 : length + 1;
        }
        const s32 copied = static_cast<s32>(length) < pathCap - 1 ? static_cast<s32>(length) : pathCap - 1;
        std::memcpy(pPath, arg.pPath, static_cast<u64>(copied));
        pPath[copied] = '\0';
    }

    SetSystemTexture(errorTexture, MakeSystemTexture(arg.errorTexture));
    SetSystemTexture(defaultTexture, MakeSystemTexture(arg.defaultTexture));
    SetSystemTexture(fallbackTexture, MakeSystemTexture(arg.fallbackTexture));

    if (fallbackTexture.HasName()) {
        const sead::SafeString heapName("TextureResourceMgr::InitializeForDevelop");
        sead::Heap* pHeap = sead::CreateExpHeap(static_cast<u64>(static_cast<u32>(arg.missingNameCount)) * sizeof(sead::FixedSafeString<0x100>) +
                                              DevelopHeapExtra,
                                          heapName, arg.pDevelopParent ? arg.pDevelopParent : arg.pHeap, HeapAlignment,
                                          HeapDirection_Forward, false);
        retryThreadCall.pOwner = this;
        retryThreadCall.method.function = reinterpret_cast<u64>(GetRetryThreadFunction());
        retryThreadCall.method.adjustment = 0;
        retryThreadCall.pVirtuals = s_RetryThreadCallVirtuals;

        const sead::SafeString threadName("TextureResourceMgr::Retry");
        pRetryThread = CreateRetryThread(threadName, retryThreadCall, pHeap, arg.retryThreadPriority);
        SetThreadAffinity(pRetryThread, arg.retryThreadCores);
        pRetryThread->Start();

        const s32 count = arg.missingNameCount;
        if (count >= 1) {
            if (void* pRing = pHeap->TryAlloc(static_cast<u64>(count) * sizeof(sead::FixedSafeString<0x100>), HeapAlignment)) {
                pMissingNames = static_cast<sead::FixedSafeString<0x100>*>(pRing);
                missingNamesCap = count;
                missingNamesStart = 0;
                missingNamesCount = 0;
            }
        }

        selfOwner.Reset();
        selfOwner.pMgr = this;
        selfOwner.pVirtuals = s_TexResOwnerVirtuals;
        pHeap->Adjust();
        pDevelopHeap = pHeap;
    }

    if (AllocatePool<sead::TreeMap<TexNameKey, TexNameLock>::Node>(nameLocks.locks.freeNodes, arg.pHeap, arg.nameLockCount)) {
        nameLocks.locks.capacity = arg.nameLockCount;
    }
    if (AllocatePool<TexLockName>(nameLocks.names.freeObjects, arg.pHeap, arg.nameLockCount)) {
        nameLocks.names.capacity = arg.nameLockCount;
    }
    isInitialized = 1;
}

}  // namespace agl
