#include "agl/agl_TextureData.h"

#include <cstring>
#include <new>

#include "agl/agl_DrawHolder.h"
#include "agl/agl_TexResMgr.h"
#include "agl/agl_TextureRegistry.h"
#include "gsys/gsys_FrameTimer.h"
#include "nn/gfx/gfx_Device.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Thread.h"
#include "nn/os/os_Tick.h"
#include "nn/util/util_Hash.h"
#include "nn/util/util_BitUtil.h"
#include "nn/util/util_ContainerOf.h"

namespace agl {

namespace detail {

constexpr s64 WaitsPerSecond = 10000;
constexpr u64 MinUnitSize = 0x300;
constexpr u32 ContainerSignature = 0x4349445f;   // '_DIC'
constexpr u64 MaxNameLength = 0x3ffffc;
constexpr u64 ContainerTexturesOffset = 0x38;    // the resource: the container, the mips' pointers,
constexpr u64 ContainerTextureOffset = 0xb0;     // the nn::gfx::Texture,
constexpr u64 ContainerViewOffset = 0x188;       // the nn::gfx::TextureView,
constexpr u64 ContainerUserDataOffset = 0x1d0;   // then the user data
constexpr u64 ViewOwnerOffset = 0x40;            // the view's texture description

// the dictionaries' root key: an empty ResString
const u64 s_EmptyName = 0;

void WaitUntilReady(const TextureDataUnit& data) {
    while (!data.Has(TextureDataUnit::Flag::Ready)) {
        static const s64 s_TickFrequency = nn::os::GetSystemTickFrequency();
        nn::os::SleepThread(nn::os::ConvertToTimeSpan(s_TickFrequency / WaitsPerSecond));
    }
}

TextureDataUnit* DataOfShareLink(sead::ListNode* pLink) { return nn::util::ContainerOf(pLink, &TextureDataUnit::shareLink); }

/// The key of a texture's own name (its hash, its text)
TexNameKey KeyOf(const TextureDataUnit& data) {
    const char* pText = reinterpret_cast<const char*>(data.texture.pName) + 2;
    return TexNameKey::Make(pText);
}

TexData*& ViewOwner(const TexData& texture) {
    return *reinterpret_cast<TexData**>(reinterpret_cast<u8*>(const_cast<nn::gfx::TextureView*>(texture.pView)) + ViewOwnerOffset);
}

/// A ResString's copy, 8-byte aligned: its length, its text and its end; the bytes it took
u64 CopyResString(u8* pTo, const u8* pString) {
    const char* pText = reinterpret_cast<const char*>(pString + 2);
    u64 taken = 8;
    if (pText[0] != '\0') {
        u64 length = 0;
        while (length != MaxNameLength && pText[1 + length] != '\0') ++length;
        taken = ((length == MaxNameLength ? 0 : length + 1) + 0xa) & 0x7ffffff8;
    }
    const u64 length = std::strlen(pText);
    *reinterpret_cast<u16*>(pTo) = static_cast<u16>(length);
    if (length != 0) std::memmove(pTo + 2, pText, length);
    const u64 pad = 2 - (length & 1);
    std::memset(pTo + 2 + (length & 0xffff), 0, pad);
    return taken;
}

/// The user data's entries copied beside the texture, with their names and values, and a dictionary of them
/// (f_8079d540)
void CopyUserData(TexFileData& to, const void* pUserData, s32 count, u8* pAt) {
    struct Entry {
        const u8* pName;
        void* pValues;
        s32 count;
        u8 type;
        u8 unk15[0x2b];
    };
    static_assert(sizeof(Entry) == 0x40);
    auto* pEntries = reinterpret_cast<Entry*>(nn::util::AlignUp(reinterpret_cast<u64>(pAt), 8));
    to.pUserData = pEntries;
    auto* pDic = reinterpret_cast<nn::util::ResDic*>(pEntries + count);
    u8* pNext = reinterpret_cast<u8*>(pDic) + static_cast<u64>(count) * 0x10 + 0x1c;
    to.pUserDataDic = pDic;
    std::memset(pDic, 0, static_cast<u64>(count) * 0x10 + 0x18);
    pDic->signature = ContainerSignature;
    pDic->count = count;
    pDic->entries[0].pKey = reinterpret_cast<const nn::util::ResString*>(pNext - 4);
    const auto* pFrom = static_cast<const Entry*>(pUserData);
    for (s32 i = 0; i < count; ++i) {
        Entry& entry = pEntries[i];
        std::memcpy(&entry, &pFrom[i], sizeof(Entry));
        u8* pName = reinterpret_cast<u8*>(nn::util::AlignUp(reinterpret_cast<u64>(pNext), 8));
        entry.pName = pName;
        const u64 nameSize = CopyResString(pName, pFrom[i].pName);
        pNext = reinterpret_cast<u8*>(nn::util::AlignUp(nameSize + reinterpret_cast<u64>(pName), 8));
        pDic->entries[1 + i].pKey = reinterpret_cast<const nn::util::ResString*>(entry.pName);
        entry.pValues = pNext;
        const s64 values = pFrom[i].count;
        switch (pFrom[i].type) {
        case 2: {
            auto** ppStrings = static_cast<u8**>(entry.pValues);
            pNext += values * 8;
            for (s64 v = 0; v < values; ++v) {
                ppStrings[v] = pNext;
                pNext += CopyResString(pNext, static_cast<const u8* const*>(pFrom[i].pValues)[v]);
            }
            break;
        }
        case 0:
        case 1:
            std::memcpy(pNext, pFrom[i].pValues, static_cast<u64>(values) * 4);
            pNext += values * 4;
            break;
        case 3:
            std::memcpy(pNext, pFrom[i].pValues, static_cast<u32>(pFrom[i].count));
            pNext += static_cast<u32>(pFrom[i].count);
            break;
        default:
            break;
        }
    }
    pDic->Build();
}

/// A description's copy over a resource: its container, mips' pointers, objects and user data there (f_83537190)
void CopyDescription(TexFileData& to, const TexFileData& from, u8* pResource) {
    std::memcpy(&to, &from, sizeof(TexFileData));
    to.pContainer = reinterpret_cast<TexContainer*>(pResource);
    to.ppMips = reinterpret_cast<const u8* const*>(pResource + ContainerTexturesOffset);
    to.pTexture = reinterpret_cast<nn::gfx::Texture*>(pResource + ContainerTextureOffset);
    to.pView = reinterpret_cast<const nn::gfx::TextureView*>(pResource + ContainerViewOffset);
    std::memcpy(pResource, from.pContainer, sizeof(TexContainer));
    if (from.pUserDataDic != nullptr && from.pUserDataDic->count != 0) {
        CopyUserData(to, from.pUserData, from.pUserDataDic->count, pResource + ContainerUserDataOffset);
    }
}

/// The mips' pointers over a block (its texels after the block's header)
void PlaceMips(TexData& texture, const u8* const* ppFrom, u16 count, u64 block) {
    auto** ppMips = const_cast<const u8**>(texture.ppMips);
    const u64 first = reinterpret_cast<u64>(ppFrom[0]);
    for (u16 i = 0; i < count; ++i) {
        ppMips[i] = reinterpret_cast<const u8*>(block - first + TextureMemory::HeaderSize + reinterpret_cast<u64>(ppFrom[i]));
    }
}

/// The container's memory and pool: the texels' offset in the pool
void PlaceContainer(TexData& texture, u64 block, TexturePoolContext& pool) {
    TexContainer& container = *texture.pContainer;
    container.pMemory = reinterpret_cast<void*>(block);
    container.pPool = &pool;
    container.pCurrentPool = &pool;
    container.offset = static_cast<s64>(reinterpret_cast<u64>(texture.ppMips[0]) - pool.base);
}

/// The view's description of its texture: all its levels and layers (texview_info_default, then the texture's)
struct ViewInfo {
    u8 dimension = 1;          // +0x00
    u8 unk01 = 0;
    u8 unk02[2] = {};
    u32 format = 0;            // +0x04
    u8 swizzle[4] = {2, 3, 4, 5};   // +0x08
    u32 unk0c = 0;
    u16 firstLevel = 0;        // +0x10
    u16 levels = 1;            // +0x12
    u8 unk14[0xc] = {};
    u32 firstLayer = 0;        // +0x20
    u32 layers = 1;            // +0x24
    u8 unk28[8] = {};
    nn::gfx::Texture* pTexture = nullptr;   // +0x30
};
static_assert(sizeof(ViewInfo) == sizeof(nn::gfx::TextureViewInfoData));

/// The nn::gfx pool of a texture pool context
const nn::gfx::MemoryPool* GetGfxPool(const TexturePoolContext& pool) {
    return reinterpret_cast<const nn::gfx::MemoryPool*>(pool.gfxPool);
}

template <typename T>
T ReadAt(const TexData& texture, u64 offset) {
    T value;
    std::memcpy(&value, reinterpret_cast<const u8*>(&texture) + offset, sizeof(T));
    return value;
}

void FinalizeTexture(nn::gfx::Texture& texture) {
    nn::gfx::Texture::Finalize(texture.GetNvnTexture());
    static_cast<nn::gfx::TextureObject&>(texture).SetFinalized();
}

/// texdata_finalize_texture, texdata_finalize_view
void FinalizeObjects(TexData& texture) {
    FinalizeTexture(*texture.pTexture);
    static_cast<nn::gfx::TextureViewObject*>(const_cast<nn::gfx::TextureView*>(texture.pView))->Finalize();
}

/// texdata_init_nvn_texture: the texture's objects over its memory, registered by its name
void InitializeObjects(TexData& texture) {
    ViewOwner(texture) = &texture;
    RenderManager& manager = GetRenderManager();
    TexContainer& container = *texture.pContainer;
    const s64 offset = container.offset - static_cast<s64>(reinterpret_cast<u64>(container.pMemory)) +
                       static_cast<s64>(reinterpret_cast<u64>(texture.ppMips[0])) - static_cast<s64>(TextureMemory::HeaderSize);
    texture.pTexture->Initialize(static_cast<const nn::gfx::Device*>(manager.pDevice), texture.GetInfo(),
                                 GetGfxPool(*container.pCurrentPool), offset, texture.imageSize);
    ViewInfo info;
    info.dimension = ReadAt<u8>(texture, 0x5c);
    info.format = ReadAt<u32>(texture, 0x1c);
    std::memcpy(info.swizzle, reinterpret_cast<const u8*>(&texture) + 0x58, 4);
    info.levels = texture.mipCount;
    info.layers = ReadAt<u32>(texture, 0x30);
    info.pTexture = texture.pTexture;
    auto& view = *const_cast<nn::gfx::TextureView*>(texture.pView);
    view.Initialize(static_cast<const nn::gfx::Device*>(manager.pDevice),
                    *reinterpret_cast<const nn::gfx::TextureViewInfoData*>(&info));
    const char* pName = reinterpret_cast<const char*>(texture.pName) + 2;
    const s32 id = RegisterTexture(manager, view.GetNvnTexture(), view.GetNvnTextureView(), pName);
    if (id == -1) FinalizeObjects(texture);
    texture.slot = nn::gfx::DescriptorSlot{static_cast<u64>(static_cast<s64>(id))};
}

bool IsRegisteredSlot(const TexData& texture) { return texture.slot.IsValid(); }

/// texdata_unregister: the texture's id released and its objects finalized; forget: the id and view forgotten too
void Unregister(TexData& texture, bool forget) {
    if (forget) ViewOwner(texture) = nullptr;
    if (IsRegisteredSlot(texture)) {
        UnregisterTexture(GetRenderManager(), static_cast<s32>(texture.slot.GetIndex()));
        FinalizeObjects(texture);
    }
    if (forget) texture.slot = nn::gfx::DescriptorSlot{~u64{0}};
}

void SetRegistered(TextureDataUnit& data) {
    if (IsRegisteredSlot(data.texture)) {
        data.Set(TextureDataUnit::Flag::Registered);
    } else {
        data.Clear(TextureDataUnit::Flag::Registered);
    }
}

/// texdata_copy_texels: the texels into the texture's block (unless the back end has them), then its objects
void LoadTexels(TextureDataUnit& data, TexturePoolContext& pool, const void* pSource, bool madeByGame) {
    const void* pTexels = OnTextureLoad(data, pSource, madeByGame) ? nullptr : pSource;   // DEVIATION(texture-texels-host-store)
    if (pTexels != nullptr) {
        u8* pTo = static_cast<u8*>(data.memory.pAddress) + TextureMemory::HeaderSize;
        const u64 offset = reinterpret_cast<u64>(pTo) - pool.base;
        const u32 size = data.texture.imageSize;
        std::memcpy(pTo, pTexels, size);
        if (NvnMemoryPoolObject* pNvnPool = pool.GetNvnPool()) {
            nn::gfx::ResourceBackend& backend = nn::gfx::GetResourceBackend();
            if (NN_UTIL_HAS_ANY(backend.MemoryPoolGetFlags(pNvnPool), nn::gfx::NvnMemoryPoolFlags::CpuCached)) {
                const u64 first = nn::util::AlignDown(offset, 0x40);
                backend.MemoryPoolFlushMappedRange(pNvnPool, static_cast<s64>(first), nn::util::AlignUp(offset + size, 0x40) - first);
            }
        }
    }
    InitializeObjects(data.texture);
    SetRegistered(data);
    OnTextureInitialized(data, pSource, madeByGame);   // DEVIATION(texture-host-events)
}

/// texdata_rebind: the texture's objects over a block of a pool (its mips' pointers from the description), and its
/// listeners told
void Rebind(TextureDataUnit& data, u64 block, const TexData& description, TexturePoolContext& pool) {
    PlaceMips(data.texture, description.ppMips, description.mipCount, block);
    PlaceContainer(data.texture, block, pool);
    if (!data.Has(TextureDataUnit::Flag::Registered)) {
        InitializeObjects(data.texture);
        SetRegistered(data);
    } else {
        // the same object and id over the new memory
        GraphicsDevice& device = GetGraphicsDevice();
        auto& view = *const_cast<nn::gfx::TextureView*>(data.texture.pView);
        SetTextureMoving(view.GetNvnTexture());   // DEVIATION(texture-host-events)
        nn::os::LockMutex(&device.texturePoolMutex);
        FinalizeTexture(*data.texture.pTexture);
        data.texture.pTexture->Initialize(static_cast<const nn::gfx::Device*>(GetRenderManager().pDevice),
                                          data.texture.GetInfo(), GetGfxPool(pool), data.texture.pContainer->offset,
                                          data.texture.imageSize);
        nn::gfx::RegisterTexture(&device.texturePool, static_cast<s32>(data.texture.slot.GetIndex()), view.GetNvnTexture(),
                                 view.GetNvnTextureView());
        nn::os::UnlockMutex(&device.texturePoolMutex);
        SetTextureMoving(nullptr);
    }
    for (TextureListener* pListener : data.listeners) pListener->pUser->Notify(data.texture, pListener->pArg);
}

/// The texture's name, a ResString of its own, and its container's dictionary header (f_809eeec0)
void SetName(TextureDataUnit& data, const char* pName) {
    u64 length = 0;
    if (pName != nullptr) {
        while (length < MaxNameLength && pName[length] != '\0') ++length;
        if (length == MaxNameLength) length = 0;
    }
    if (length > TextureDataUnit::NameCapacity - 2) length = TextureDataUnit::NameCapacity - 2;
    data.nameLength = static_cast<u16>(length);
    if (length != 0) std::memmove(data.name, pName, length);
    std::memset(data.name + length, 0, 2 - (length & 1));
    data.dic.signature = ContainerSignature;
    data.dic.count = 1;
    data.dic.entries[0].pKey = reinterpret_cast<const nn::util::ResString*>(&s_EmptyName);
}

/// The container's one texture, its dictionary built, the view's owner, and the description in place: the slot kept
void SetDescription(TextureDataUnit& data, TexFileData& description) {
    description.pName = reinterpret_cast<const u8*>(&data.nameLength);
    TexContainer& container = *description.pContainer;
    container.pDic = &data.dic;
    container.count = 1;
    container.ppTextures = &data.pTextureArray;
    data.dic.Build();
    *reinterpret_cast<TexData**>(reinterpret_cast<u8*>(const_cast<nn::gfx::TextureView*>(description.pView)) + ViewOwnerOffset) = &data.texture;
    description.slot = data.texture.slot;
    std::memcpy(&data.texture, &description, sizeof(TexFileData));
}

// a texture info's format and dimensions as nn::gfx's (f_809ef1a0 and its tables)
constexpr u32 InfoFormats[] = {
    0x0201, 0x0203, 0x0202, 0x0204, 0x0a01, 0x0a03, 0x0a02, 0x0a04, 0x0a05, 0x0901, 0x0903, 0x0902, 0x0904, 0x0701, 0x0601, 0x0301,
    0x0501, 0x1403, 0x1404, 0x1405, 0x1201, 0x1203, 0x1202, 0x1204, 0x1205, 0x0f05, 0x0d05, 0x0000, 0x0000, 0x0b01, 0x0b03, 0x0b02,
    0x0b04, 0x0b06, 0x0e01, 0x0e03, 0x1703, 0x1704, 0x1705, 0x1501, 0x1503, 0x1502, 0x1504, 0x1505, 0x1903, 0x1904, 0x1905, 0x1a01,
    0x1a06, 0x1b01, 0x1b06, 0x1c01, 0x1c06, 0x1d01, 0x1d02, 0x1e01, 0x1e02, 0x1f05, 0x1f0a, 0x2001, 0x2006, 0x2d01, 0x2d06, 0x2e01,
    0x2e06, 0x2f01, 0x2f06, 0x3001, 0x3006, 0x3101, 0x3106, 0x3201, 0x3206, 0x3301, 0x3306, 0x3401, 0x3406, 0x3501, 0x3506, 0x3601,
    0x3606, 0x3701, 0x3706, 0x3801, 0x3806, 0x3901, 0x3906, 0x3a01, 0x3a06, 0x0a07, 0x0000, 0x1407, 0x1307, 0x1607,
};
static_assert(sizeof(InfoFormats) / sizeof(InfoFormats[0]) == 0x5e);
constexpr u8 InfoStorageDimensions[10] = {1, 2, 3, 1, 2, 2, 2, 0, 2, 2};
constexpr u8 InfoViewDimensions[10] = {0, 1, 2, 4, 5, 6, 7, 1, 3, 8};

template <typename T>
void WriteAt(TexData& texture, u64 offset, T value) {
    std::memcpy(reinterpret_cast<u8*>(&texture) + offset, &value, sizeof(T));
}

/// A description of a texture info (f_809eef80, f_809ef070)
void MakeDescriptionOfInfo(TextureDataUnit& data, const TextureInfoArg& info) {
    TexFileData description;
    std::memset(&description, 0, sizeof(description));
    u8* pResource = data.pResource;
    description.pContainer = reinterpret_cast<TexContainer*>(pResource);
    description.ppMips = reinterpret_cast<const u8* const*>(pResource + ContainerTexturesOffset);
    description.pTexture = reinterpret_cast<nn::gfx::Texture*>(pResource + ContainerTextureOffset);
    description.pView = reinterpret_cast<const nn::gfx::TextureView*>(pResource + ContainerViewOffset);
    if (info.pUserData != nullptr && info.userDataCount != 0) {
        CopyUserData(description, info.pUserData, info.userDataCount, pResource + ContainerUserDataOffset);
    }
    const auto* pInfo = reinterpret_cast<const u8*>(&info);
    WriteAt<u64>(description, 0x00, 0x49545242);   // 'BRTI'
    WriteAt<u64>(description, 0x08, 0);
    const u32 format = info.format - 1 < 0x5e ? InfoFormats[info.format - 1] : 0;
    WriteAt<u32>(description, 0x1c, format);
    WriteAt<u32>(description, 0x24, info.width);
    WriteAt<u32>(description, 0x28, info.height);
    WriteAt<u32>(description, 0x2c, info.volumeDepth);
    WriteAt<u32>(description, 0x30, info.arrayLength);
    description.mipCount = static_cast<u16>(info.mipCount);
    WriteAt<u16>(description, 0x18, static_cast<u16>(info.sampleCount));
    WriteAt<u8>(description, 0x11, info.dimension < 10 ? InfoStorageDimensions[info.dimension] : 0);
    WriteAt<u16>(description, 0x12, info.isLinear);
    WriteAt<u32>(description, 0x20, 0x21);
    WriteAt<u8>(description, 0x10, pInfo[0xd5]);
    u64 textureLayout;
    std::memcpy(&textureLayout, pInfo + 0xd6, sizeof(textureLayout));
    WriteAt<u64>(description, 0x34, textureLayout);
    description.imageSize = static_cast<u32>(info.imageSize);
    description.alignment = info.alignment;
    WriteAt<u8>(description, 0x5c, info.dimension < 10 ? InfoViewDimensions[info.dimension] : 1);
    for (u64 i = 0; i < 4; ++i) WriteAt<u8>(description, 0x58 + i, static_cast<u8>(info.channelMapping[i] > 5 ? 0 : info.channelMapping[i]));
    reinterpret_cast<u8*>(&description)[0x10] |= 8;
    SetDescription(data, description);
}

}  // namespace detail

using namespace detail;

bool detail::IsLocked(const TextureMemory& memory) {
    if (CompactibleHeap* pHeap = memory.GetHeap()) return pHeap->IsLocked(memory.GetAddress());
    return memory.Has(TextureMemory::Flag::Locked);
}

u32 detail::HashOf(const TextureDataUnit& data) { return KeyOf(data).hash; }

u64 CalcUserDataSize(const void* pUserData, s32 count) {
    // An entry: its name (a ResString), its values (+0x08), their count (+0x10) and their type (+0x14): 0 integers,
    // 1 floats, 2 strings, 3 bytes. Each name and string a copy, 8-byte aligned, of its length, its text and an end.
    struct Entry {
        const u8* pName;
        const void* pValues;
        s32 count;
        u8 type;
        u8 unk15[0x2b];
    };
    static_assert(sizeof(Entry) == 0x40);
    constexpr u64 MaxLength = 0x400000;
    const auto stringSize = [](const u8* pString) -> u64 {
        const char* pText = reinterpret_cast<const char*>(pString + 2);
        if (pText[0] == '\0') return 8;
        u64 length = 0;
        while (length != MaxLength && pText[1 + length] != '\0') ++length;
        length = length == MaxLength ? 0 : length + 1;
        return (length + 0xa) & 0x7ffffff8;
    };
    if (count == 0) return 0;
    const auto* pEntries = static_cast<const Entry*>(pUserData);
    const u64 entries = static_cast<u32>(count);
    u64 size = ((static_cast<u64>((static_cast<u32>(count) << 4) + 0x1c) + 7) & 0x1fffffff0ull) + (entries << 6);
    for (u64 i = 0; i < entries; ++i) {
        const Entry& entry = pEntries[i];
        size = nn::util::AlignUp(size + stringSize(entry.pName), 8);
        const s64 values = entry.count;
        switch (entry.type) {
        case 0:
        case 1:
            size += static_cast<u64>(values) << 2;
            break;
        case 2:
            size += static_cast<u64>(values) << 3;
            for (s64 v = 0; v < values; ++v) size += stringSize(static_cast<const u8* const*>(entry.pValues)[v]);
            break;
        case 3:
            size += static_cast<u32>(values);
            break;
        default:
            break;
        }
    }
    return size;
}

// ---- TextureMemory ----

void TextureMemory::Share(const TextureMemory& other) {
    pAddress = other.pAddress;
    size = other.size;
    heapAndFlags = (other.heapAndFlags & ~nn::util::ToUnderlying(OwnFlags)) | (heapAndFlags & nn::util::ToUnderlying(OwnFlags));
}

TextureMemory& TextureMemory::Take(TextureMemory& other) {
    CompactibleHeap* pHeap = other.GetHeap();
    if (pHeap != nullptr) nn::os::AcquireWriteLock(&pHeap->GetLock());
    pAddress = other.pAddress;
    other.pAddress = nullptr;
    heapAndFlags = other.heapAndFlags;
    other.heapAndFlags = 0;
    owner = other.owner;
    other.owner = 0;
    size = other.size;
    other.size = 0;
    if (pHeap != nullptr) nn::os::ReleaseWriteLock(&pHeap->GetLock());
    return *this;
}

void TextureMemory::Free() { FreeFrom(*GetHeap()); }

void TextureMemory::Free(CompactibleHeap& heap, TextureMemory& memory) { memory.FreeFrom(heap); }

void TextureMemory::FreeFrom(CompactibleHeap& heap) {
    nn::os::AcquireWriteLock(&heap.GetLock());
    heap.Free(GetAddress());
    size = 0;
    pAddress = nullptr;
    heapAndFlags &= nn::util::ToUnderlying(OwnFlags);
    nn::os::ReleaseWriteLock(&heap.GetLock());
}

void TextureMemory::SetOwner(u32 newOwner) {
    if (CompactibleHeap* pHeap = GetHeap()) pHeap->SetOwner(GetAddress(), newOwner);
    owner = newOwner;
}

void TextureMemory::SetEvictable(bool evictable) {
    if (CompactibleHeap* pHeap = GetHeap()) pHeap->SetEvictable(GetAddress(), evictable);
    heapAndFlags = (heapAndFlags & ~nn::util::ToUnderlying(Flag::Evictable)) | (evictable ? nn::util::ToUnderlying(Flag::Evictable) : 0);
}

void TextureMemory::SetUnk2(bool on) { heapAndFlags = (heapAndFlags & ~nn::util::ToUnderlying(Flag::Unk2)) | (on ? nn::util::ToUnderlying(Flag::Unk2) : 0); }

// ---- TextureDataUnit ----

TextureDataUnit& TextureDataUnit::GetMemoryOwner() {
    return *DataOfShareLink(shareLink.chainFirst());
}

void TextureDataUnit::ShareMemory(TextureDataUnit& other) {
    shareLink.insertAfter(*other.shareLink.chainLast());
    memory.Share(other.memory);
    pins.exchange(0);
}

void TextureDataUnit::LeaveMemory() {
    if (shareLink.prev == nullptr && shareLink.next != nullptr) {
        // the next texture owns the memory now
        TextureDataUnit& next = *DataOfShareLink(shareLink.next);
        next.memory.SetOwner(next.memory.owner);
        next.pins.store(pins.load());
    }
    shareLink.unlink();
    memory.size = 0;
    memory.pAddress = nullptr;
    memory.heapAndFlags = 0;
}

void TextureDataUnit::ReleaseMemory() {
    if (memory.pAddress == nullptr) return;
    if (shareLink.prev == nullptr && shareLink.next == nullptr) {
        memory.FreeFrom(*memory.GetHeap());
        return;
    }
    LeaveMemory();
}

void TextureDataUnit::Pin() {
    TextureDataUnit& owner = GetMemoryOwner();
    if (owner.pins.fetch_add(1) == 0) owner.UpdateLock();
}

void TextureDataUnit::Unpin() {
    TextureDataUnit& owner = GetMemoryOwner();
    if (owner.pins.fetch_sub(1) == 1) owner.UpdateLock();
}

void TextureDataUnit::UpdateLock() {
    LockState();
    const u64 address = memory.GetAddress();
    const bool locked = IsLocked(memory);
    if (pins.load() == 0) {
        if (locked) {
            if (CompactibleHeap* pHeap = memory.GetHeap()) pHeap->SetLocked(address, false);
            memory.Clear(TextureMemory::Flag::Locked);
        }
    } else if (!locked) {
        if (CompactibleHeap* pHeap = memory.GetHeap()) pHeap->SetLocked(address, true);
        memory.Set(TextureMemory::Flag::Locked);
    }
    UnlockState();
}

namespace {

/// The sead thread running (its object, the thread registry's value)
void* GetCurrentThread() { return reinterpret_cast<void*>(nn::os::GetTlsValue(gsys::s_pThreadRegistry->threadSlot)); }

}  // namespace

void TextureDataUnit::LockState() {
    void* const pSelf = GetCurrentThread();
    for (;;) {
        void* pHolder = nullptr;
        if (pPinOwner.compare_exchange_weak(pHolder, pSelf, nn::os::MemoryOrder_Acquire)) {
            pinDepth = 1;
            return;
        }
        if (pHolder == pSelf) {
            ++pinDepth;
            return;
        }
    }
}

void TextureDataUnit::UnlockState() {
    if (pPinOwner.load(nn::os::MemoryOrder_Relaxed) != GetCurrentThread()) return;
    if (--pinDepth == 0) pPinOwner.exchange(nullptr, nn::os::MemoryOrder_Release);
}

// ---- TextureDataMgr: finding and references ----

TextureDataUnit* TextureDataMgr::FindData(const TexNameKey& key) const {
    const auto* pNode = textures.Find(key);
    return pNode ? pNode->value : nullptr;
}

TexData* TextureDataMgr::Find(const char* pName) {
    const ScopedLock scopedLock(mutex);
    TextureDataUnit* pData = FindData(TexNameKey::Make(pName));
    return pData ? &pData->texture : nullptr;
}

TexData* TextureDataMgr::Find(const TexNameKey& key) {
    const ScopedLock scopedLock(mutex);
    TextureDataUnit* pData = FindData(key);
    return pData ? &pData->texture : nullptr;
}

void TextureDataMgr::AddReference(TextureDataUnit& data, TextureListener* pListener) {
    if (data.references++ == 0 && data.cacheLink.isLinked()) {
        if (data.shareLink.prev == nullptr) data.memory.SetEvictable(false);
        cache.erase(&data);
        OnTextureCached(data, false);   // DEVIATION(texture-host-events)
    }
    if (pListener) data.listeners.pushBack(pListener);
}

TextureDataUnit* TextureDataMgr::Take(const TexNameKey& key, TextureListener* pListener) {
    const bool held = nn::os::IsMutexLockedByCurrentThread(&mutex);
    TextureDataUnit* pData;
    {
        const ScopedLock scopedLock(mutex);
        pData = FindData(key);
        if (pData == nullptr) return nullptr;
        AddReference(*pData, pListener);
    }
    if (!held) WaitUntilReady(*pData);
    return pData;
}

TexData* TextureDataMgr::TakeTexture(const TexNameKey& key, TextureListener* pListener) {
    TextureDataUnit* pData = Take(key, pListener);
    return pData ? &pData->texture : nullptr;
}

TexData* TextureDataMgr::Acquire(const TexFileData& description, const TexNameKey& key, TextureListener* pListener, Result* pResult) {
    if (TextureDataUnit* pFound = Take(key, pListener)) {
        if (pResult) *pResult = Result::Found;
        return &pFound->texture;
    }
    u64 size = TextureDataUnit::ResourceSize;
    if (description.pUserDataDic && description.pUserDataDic->count != 0) {
        size = CalcUserDataSize(description.pUserData, description.pUserDataDic->count) + TextureDataUnit::ResourceSize;
    }
    TextureDataUnit* pData = AllocateData(size);
    if (pData == nullptr) {
        if (pResult) *pResult = Result::NoUnit;
        return nullptr;
    }
    const Result result = Create(pData, description, description.ppMips[0], key, pListener);
    if (pResult) *pResult = result;
    return result >= Result::Made ? &pData->texture : nullptr;
}

TexData* TextureDataMgr::AcquireFromInfo(const TextureInfoArg& info, TextureListener* pListener, Result* pResult) {
    return AcquireFromInfo(info, TexNameKey::Make(info.pName), pListener, pResult);
}

TexData* TextureDataMgr::AcquireFromInfo(const TextureInfoArg& info, const TexNameKey& key, TextureListener* pListener, Result* pResult) {
    if (TextureDataUnit* pFound = Take(key, pListener)) {
        if (pResult) *pResult = Result::Found;
        return &pFound->texture;
    }
    u64 size = TextureDataUnit::ResourceSize;
    if (info.pUserData) size = CalcUserDataSize(info.pUserData, info.userDataCount) + TextureDataUnit::ResourceSize;
    TextureDataUnit* pData = AllocateData(size);
    if (pData == nullptr) {
        if (pResult) *pResult = Result::NoUnit;
        return nullptr;
    }
    const Result result = CreateFromInfo(pData, info, info.pTexels, key, pListener);
    if (pResult) *pResult = result;
    return result >= Result::Made ? &pData->texture : nullptr;
}

s32 TextureDataMgr::Release(const TexNameKey& key, TextureListener* pListener) {
    const ScopedLock scopedLock(mutex);
    TextureDataUnit* pData = FindData(key);
    if (pData == nullptr || pData->cacheLink.isLinked()) return -1;
    if (pListener) pData->listeners.erase(pListener);
    if (--pData->references != 0) return pData->references;
    // the listeners left keep their references
    if (pData->listeners.size() != 0) {
        pData->references = static_cast<u16>(pData->listeners.size());
        return pData->references;
    }
    if (!pData->shareLink.isLinked()) pData->memory.SetEvictable(true);
    if (pData->shareLink.prev != nullptr) {
        // (an alias: its memory is its target's)
        Evict(*pData);
        return 0;
    }
    cache.pushBack(pData);
    OnTextureCached(*pData, true);   // DEVIATION(texture-host-events)
    return pData->references;
}

bool TextureDataMgr::Pin(const TexNameKey& key) {
    const ScopedLock scopedLock(mutex);
    TextureDataUnit* pData = FindData(key);
    if (pData == nullptr) return false;
    pData->Pin();
    return true;
}

bool TextureDataMgr::Unpin(const TexNameKey& key) {
    const ScopedLock scopedLock(mutex);
    TextureDataUnit* pData = FindData(key);
    if (pData == nullptr) return false;
    pData->Unpin();
    return true;
}

// ---- making and destroying ----

bool TextureDataMgr::EvictOldest() {
    if (cache.size() == 0) return false;
    TextureDataUnit* pOldest = *cache.begin();
    cache.erase(pOldest);
    Evict(*pOldest);
    return true;
}

TextureDataUnit* TextureDataMgr::AllocateData(u64 resourceSize) {
    const ScopedLock scopedLock(mutex);
    const u64 wanted = resourceSize + sizeof(TextureDataUnit);
    const u64 size = wanted < MinUnitSize ? MinUnitSize : wanted;
    // (a large one from the heap's end)
    const s32 alignment = wanted > MinUnitSize ? -8 : 8;
    for (;;) {
        if (void* pMemory = pUnitHeap->TryAlloc(size, alignment)) {
            auto* pData = new (pMemory) TextureDataUnit;
            pData->listeners.init(0);
            pData->pResource = reinterpret_cast<u8*>(pData) + sizeof(TextureDataUnit);
            pData->resourceSize = size - sizeof(TextureDataUnit);
            std::memset(pData->pResource, 0, pData->resourceSize);
            pData->pUnk1a0 = reinterpret_cast<u8*>(pData) + 0x1b8;
            pData->unk1a8 = 4;
            pData->pTextureArray = &pData->texture;
            pData->dic.count = 1;
            pData->nameEntry.pKey = reinterpret_cast<const nn::util::ResString*>(&pData->nameLength);
            pData->memory.owner = static_cast<u32>((reinterpret_cast<u64>(pData) - reinterpret_cast<u64>(this)) >> 3);
            return pData;
        }
        if (!EvictOldest()) return nullptr;
    }
}

namespace {

/// texheap_alloc_inner: a block for the memory, its header first; its record given the memory's owner and flags
bool AllocateIn(CompactibleHeap& heap, TextureMemory& memory, u64 size, s32 alignment, u32 headerSize) {
    nn::os::AcquireWriteLock(&heap.GetLock());
    const u64 address = heap.Allocate(size, alignment, headerSize, CompactibleHeap::Search::BySize, true);
    if (address != 0) {
        memory.pAddress = reinterpret_cast<void*>(address);
        memory.heapAndFlags = (memory.heapAndFlags & nn::util::ToUnderlying(TextureMemory::OwnFlags)) | reinterpret_cast<u64>(&heap);
        memory.size = static_cast<u32>(headerSize + size);
        HeapBlock* pBlock = heap.FindBlock(address);
        pBlock->info.use.owner = memory.owner;
        using nn::util::ToUnderlying;
        const u8 locked = IsLocked(memory) ? ToUnderlying(HeapBlockFlag::Locked) : 0;
        pBlock->flags = static_cast<HeapBlockFlag>(ToUnderlying(pBlock->flags & ~(HeapBlockFlag::Locked | HeapBlockFlag::Evictable | HeapBlockFlag::Unk2)) | locked | (memory.heapAndFlags & nn::util::ToUnderlying(TextureMemory::Flag::Evictable)) |
                                        (memory.heapAndFlags & nn::util::ToUnderlying(TextureMemory::Flag::Unk2)));
    }
    nn::os::ReleaseWriteLock(&heap.GetLock());
    return address != 0;
}

}  // namespace

bool TextureDataUnit::AllocateMemory(CompactibleHeap& heap, u64 size, s32 alignment) {
    if (memory.pAddress == nullptr) {
        Pin();
        if (AllocateIn(heap, memory, size, alignment, TextureMemory::HeaderSize)) return true;
        Unpin();
        return false;
    }
    // (a Replace: a new block for the texture and its aliases, locked; the old one let go)
    TextureMemory fresh;
    fresh.heapAndFlags = nn::util::ToUnderlying(TextureMemory::Flag::Locked);
    fresh.owner = memory.owner;
    fresh.SetEvictable(memory.Has(TextureMemory::Flag::Evictable));
    fresh.SetUnk2(memory.Has(TextureMemory::Flag::Unk2));
    if (!AllocateIn(heap, fresh, size, alignment, TextureMemory::HeaderSize)) return false;
    ReleaseMemory();
    LockState();
    memory.Take(fresh);
    pins.exchange(1);
    UnlockState();
    return true;
}

bool TextureDataMgr::AllocateMemory(TextureDataUnit& data, u64 size, u32 alignment) {
    return data.AllocateMemory(*pHeap, size, static_cast<s32>(alignment));
}

void TextureDataMgr::Insert(TextureDataUnit& data) {
    const TexNameKey key = KeyOf(data);
    if (auto* pNode = textures.Insert(key)) {
        pNode->value = &data;
    } else if (auto* pFound = textures.Find(key)) {
        pFound->value = &data;
    }
    data.Set(TextureDataUnit::Flag::InMap);
}

TextureDataUnit* TextureDataMgr::TakeOtherOf(const TexNameKey& key, TextureDataUnit*& pData, TextureListener* pListener, bool held) {
    TextureDataUnit* pOther = FindData(key);
    if (pOther == nullptr) return nullptr;
    AddReference(*pOther, pListener);
    Evict(*pData);
    pData = pOther;
    nn::os::UnlockMutex(&mutex);
    if (!held) WaitUntilReady(*pOther);
    return pOther;
}

TextureDataMgr::Result TextureDataMgr::Create(TextureDataUnit*& pData, const TexFileData& description, const void* pTexels, const TexNameKey& key,
                           TextureListener* pListener) {
    TextureDataUnit& data = *pData;
    const bool held = nn::os::IsMutexLockedByCurrentThread(&mutex);
    if (data.memory.pAddress == nullptr) {
        for (;;) {
            const bool allocated = AllocateMemory(data, description.imageSize, description.alignment);
            if (allocated) {
                data.Set(TextureDataUnit::Flag::OwnMemory);
                break;
            }
            data.Clear(TextureDataUnit::Flag::OwnMemory);
            nn::os::LockMutex(&mutex);
            // (another thread made it meanwhile)
            if (TakeOtherOf(key, pData, pListener, held)) return Result::Found;
            if (!EvictOldest()) {
                Evict(data);
                nn::os::UnlockMutex(&mutex);
                return Result::NotFound;
            }
            nn::os::UnlockMutex(&mutex);
        }
    } else {
        data.Set(TextureDataUnit::Flag::OwnMemory);
    }

    SetName(data, key.pName);
    TexFileData copy;
    CopyDescription(copy, description, data.pResource);
    SetDescription(data, copy);
    data.texture.imageSize = description.imageSize;
    data.texture.alignment = description.alignment;
    const u64 block = data.memory.GetAddress();
    if (description.mipCount != 0) PlaceMips(data.texture, description.ppMips, description.mipCount, block);
    PlaceContainer(data.texture, block, pool);
    LoadTexels(data, pool, pTexels, false);

    nn::os::LockMutex(&mutex);
    if (!data.Has(TextureDataUnit::Flag::InMap)) {
        if (TakeOtherOf(key, pData, pListener, held)) return Result::Found;
        Insert(data);
    }
    AddReference(data, pListener);
    if (pTexels != nullptr || data.SharesMemory()) {
        if (!data.SharesMemory()) data.Unpin();
        data.Set(TextureDataUnit::Flag::Ready);
    }
    nn::os::UnlockMutex(&mutex);
    return Result::Made;
}

TextureDataMgr::Result TextureDataMgr::CreateFromInfo(TextureDataUnit*& pData, const TextureInfoArg& info, const void* pTexels, const TexNameKey& key,
                                   TextureListener* pListener) {
    TextureDataUnit& data = *pData;
    const bool held = nn::os::IsMutexLockedByCurrentThread(&mutex);
    for (;;) {
        bool placed = true;
        if (data.memory.pAddress == nullptr) {
            placed = AllocateMemory(data, info.imageSize, info.alignment);
            data.flags = static_cast<u8>((data.flags & ~nn::util::ToUnderlying(TextureDataUnit::Flag::OwnMemory)) | (placed ? nn::util::ToUnderlying(TextureDataUnit::Flag::OwnMemory) : 0));
        } else {
            data.Set(TextureDataUnit::Flag::OwnMemory);
        }
        if (placed) break;
        nn::os::LockMutex(&mutex);
        if (TakeOtherOf(key, pData, pListener, held)) return Result::Found;
        if (!EvictOldest()) {
            Evict(data);
            nn::os::UnlockMutex(&mutex);
            return Result::NotFound;
        }
        nn::os::UnlockMutex(&mutex);
    }
    SetName(data, key.pName);
    MakeDescriptionOfInfo(data, info);
    const u64 block = data.memory.GetAddress();
    const auto* ppFrom = reinterpret_cast<const u8* const*>(&info.pTexels);
    if (info.mipCount != 0) PlaceMips(data.texture, ppFrom, static_cast<u16>(info.mipCount), block);
    PlaceContainer(data.texture, block, pool);
    LoadTexels(data, pool, pTexels, true);

    nn::os::LockMutex(&mutex);
    if (!data.Has(TextureDataUnit::Flag::InMap)) {
        if (TakeOtherOf(key, pData, pListener, held)) return Result::Found;
        Insert(data);
    }
    AddReference(data, pListener);
    if (pTexels != nullptr || data.SharesMemory()) {
        if (!data.SharesMemory()) data.Unpin();
        data.Set(TextureDataUnit::Flag::Ready);
    }
    nn::os::UnlockMutex(&mutex);
    return Result::Made;
}

void TextureDataMgr::DestroyData(TextureDataUnit& data, bool unregister) {
    const u8 was = data.flags.fetch_and(static_cast<u8>(~nn::util::ToUnderlying(TextureDataUnit::Flag::OwnMemory)));
    if ((was & nn::util::ToUnderlying(TextureDataUnit::Flag::Registered)) != 0) {
        Unregister(data.texture, unregister);
        data.Clear(TextureDataUnit::Flag::Registered);
    }
    if (data.memory.pAddress == nullptr) return;
    if (!data.SharesMemory()) {
        data.memory.Free();
        return;
    }
    data.LeaveMemory();
}

void TextureDataMgr::Evict(TextureDataUnit& data) {
    OnTextureDestroyed(data);   // DEVIATION(texture-host-events)
    DropReplace(data);
    if (data.Has(TextureDataUnit::Flag::InMap)) {
        if (auto* pNode = textures.Find(KeyOf(data))) textures.Erase(*pNode);
    }
    if (data.Has(TextureDataUnit::Flag::OwnMemory)) DestroyData(data, true);
    data.~TextureDataUnit();
    pUnitHeap->Free(&data);
}

void TextureDataMgr::EvictAll() {
    const ScopedLock scopedLock(mutex);
    while (EvictOldest()) {
    }
}

TexData* TextureDataMgr::MakeAlias(const TexNameKey& alias, const TexNameKey& target, TextureListener* pListener, Result* pResult) {
    const ScopedLock scopedLock(mutex);
    Result result = Result::NotFound;
    if (pResult == nullptr) pResult = &result;
    TextureDataUnit* pTarget = FindData(target);
    if (pTarget == nullptr) {
        *pResult = Result::NotFound;
        return nullptr;
    }
    TextureDataUnit* pData = FindData(alias);
    const bool known = pData != nullptr;
    if (known) {
        DropReplace(*pData);
        if (pData->memory.pAddress && !pData->SharesMemory() && pData->references != 0) FreeMemoryLater(*pData);
        DestroyData(*pData, false);
    } else {
        pData = AllocateData(TextureDataUnit::ResourceSize);
        if (pData == nullptr) {
            *pResult = Result::NoUnit;
            return nullptr;
        }
    }
    pData->ShareMemory(*pTarget);
    *pResult = Create(pData, pTarget->texture, nullptr, alias, pListener);
    if (known) {
        for (TextureListener* pItem : pData->listeners) pItem->pUser->Notify(pData->texture, pItem->pArg);
    }
    return *pResult >= Result::Made ? &pData->texture : nullptr;
}

void TextureDataMgr::FreeMemoryLater(TextureDataUnit& data) {
    const ScopedLock scopedLock(delayedFreeMutex);
    auto* pRecord = static_cast<DelayedFree*>(AllocateObject(sizeof(DelayedFree), pUnitHeap, -8));
    new (pRecord) DelayedFree;
    pRecord->memory.Take(data.memory);
    pRecord->frames = ReplaceFrames;
    pRecord->memory.SetOwner(0);
    delayedFrees.pushBack(pRecord);
    data.memory.SetOwner(static_cast<u32>((reinterpret_cast<u64>(&data) - reinterpret_cast<u64>(this)) >> 3));
    replacePending.exchange(1);
}

// ---- the update ----

bool TextureDataMgr::Update() {
    if (!NN_UTIL_HAS_ANY(mgrFlags, Flag::Initialized)) return false;
    const ScopedLock updateLock(updateMutex);
    if (compactionRequested == 0 && NN_UTIL_HAS_ANY(mgrFlags, Flag::Compaction)) compactionRequested = 1;
    if (compactionRequested != 0) {
        ++pHeap->GetCompaction()->frames;
        pCompactionThread->SendMessage(nn::util::ToUnderlying(ThreadMessage::Compaction), sead::MessageQueue::BlockType::NoBlock);
    }
    if (replacePending.load() != 0) {
        if (pReplaceThread != nullptr) {
            pReplaceThread->SendMessage(nn::util::ToUnderlying(ThreadMessage::Replace), sead::MessageQueue::BlockType::NoBlock);
        } else if (RunReplaceSteps()) {
            replacePending.store(0);
        }
    }
    bool moved = false;
    if (pHeap->GetMover().movesReady == 1) moved = ApplyMoves();
    // (the host's: more free bytes asked for while VRAM is short) DEVIATION(texture-eviction-vram)
    const u64 threshold = GetTextureEvictionThreshold(pHeap->GetFreeSize(), cacheThreshold);
    if (pHeap->GetCompaction()->state == HeapCompaction::State::Idle && pHeap->GetFreeSize() < threshold && cache.size() != 0) {
        const ScopedLock scopedLock(mutex);
        if (static_cast<s32>(cache.size()) < cacheMinimum && cache.begin() != cache.end()) {
            // few cached: the lowest and the highest in the heap go first
            const u64 start = pHeap->GetStart();
            const u64 end = pHeap->GetEnd();
            TextureDataUnit* pLowest = nullptr;
            TextureDataUnit* pHighest = nullptr;
            u64 lowest = end;
            u64 highest = start;
            for (TextureDataUnit* pData : cache) {
                const u64 address = pData->memory.GetAddress();
                if (start <= address && address < end) {
                    if (address < lowest) {
                        lowest = address;
                        pLowest = pData;
                    }
                    if (highest < address) {
                        highest = address;
                        pHighest = pData;
                    }
                }
            }
            if (pLowest != nullptr) {
                cache.erase(pLowest);
                Evict(*pLowest);
            }
            if (pHighest != nullptr && pHighest != pLowest) {
                cache.erase(pHighest);
                Evict(*pHighest);
            }
        }
        while (pHeap->GetFreeSize() < threshold && cache.size() != 0) {
            TextureDataUnit* pOldest = cache.popFront();
            Evict(*pOldest);
        }
    }
    return moved;
}

bool TextureDataMgr::ApplyMoves() {
    const ScopedLock scopedLock(mutex);
    const ScopedLock delayedLock(delayedFreeMutex);
    CompactibleHeap& heap = *pHeap;
    nn::os::AcquireWriteLock(&heap.GetLock());
    HeapMover& mover = heap.GetMover();
    nn::os::LockMutex(&mover.recordMutex);
    const u8 ready = mover.movesReady;
    if (ready == 1) {
        bool all = true;
        for (HeapMoveRecord* pRecord : mover.records) {
            if ((pRecord->flags & (HeapMoveRecordFlag::Active | HeapMoveRecordFlag::Applied)) != HeapMoveRecordFlag::Active) continue;
            if (pRecord->owner != 0) {
                auto& data = *reinterpret_cast<TextureDataUnit*>(reinterpret_cast<u8*>(this) + u64{pRecord->owner} * 8);
                CompactibleHeap* pDataHeap = data.memory.GetHeap();
                const bool held = pDataHeap != nullptr && pDataHeap->LockMove(data.memory.GetAddress());
                if (IsLocked(data.memory)) {
                    // (being written: next frame)
                    if (held) data.memory.GetHeap()->UnlockMove(data.memory.GetAddress());
                    all = false;
                    continue;
                }
                // the texture and its aliases over the new block
                TextureDataUnit* pEach = &data;
                do {
                    pEach->memory.pAddress = reinterpret_cast<void*>(pRecord->newAddress);
                    if (pEach->shareLink.prev == nullptr) {
                        HeapMoveJob& job = *pRecord->pJob;
                        if (job.state == HeapMoveJob::State::Moved) {
                            job.state = HeapMoveJob::State::MovedRebound;
                        } else if (job.state == HeapMoveJob::State::MovedFromWork) {
                            job.state = HeapMoveJob::State::MovedFromWorkRebound;
                        }
                    }
                    RebindMoved(*pEach, pool);
                    sead::ListNode* pNext = pEach->shareLink.next;
                    pEach = pNext != nullptr ? DataOfShareLink(pNext) : nullptr;
                } while (pEach != nullptr);
                if (held) data.memory.GetHeap()->UnlockMove(data.memory.GetAddress());
            } else {
                // (a memory waiting to be freed)
                for (DelayedFree* pFree : delayedFrees) {
                    if (pFree->memory.GetAddress() == pRecord->oldAddress) {
                        pFree->memory.pAddress = reinterpret_cast<void*>(pRecord->newAddress);
                        break;
                    }
                }
            }
            pRecord->flags = pRecord->flags | HeapMoveRecordFlag::Applied;
        }
        if (all) mover.movesReady = 0;
    }
    nn::os::UnlockMutex(&mover.recordMutex);
    nn::os::ReleaseWriteLock(&heap.GetLock());
    return (ready & 1) != 0;
}

void detail::RebindMoved(TextureDataUnit& data, TexturePoolContext& pool) {
    if (data.shareLink.prev == nullptr) {
        if (NvnMemoryPoolObject* pNvnPool = pool.GetNvnPool()) {
            const u64 texels = data.memory.GetAddress() + TextureMemory::HeaderSize;
            const u64 offset = texels - pool.base;
            const u32 size = data.texture.imageSize;
            nn::gfx::ResourceBackend& backend = nn::gfx::GetResourceBackend();
            if (NN_UTIL_HAS_ANY(backend.MemoryPoolGetFlags(pNvnPool), nn::gfx::NvnMemoryPoolFlags::CpuCached)) {
                const u64 first = nn::util::AlignDown(offset, 0x40);
                backend.MemoryPoolFlushMappedRange(pNvnPool, static_cast<s64>(first), nn::util::AlignUp(offset + size, 0x40) - first);
            }
        }
    }
    Rebind(data, data.memory.GetAddress(), data.texture, pool);
}

}  // namespace agl
