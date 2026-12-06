#include <cstring>
#include <new>

#include "agl/agl_TexNameLock.h"
#include "gsys/gsys_ModelActorInfo.h"
#include "gsys/gsys_ResourceName.h"
#include "sead/sead_SafeString.h"

namespace gsys {

const agl::utl::ParameterTypeId ActorParamTypeId{&ActorParamTypeId};
const agl::utl::ParameterTypeId ActorSystemSettingTypeId{&ActorSystemSettingTypeId};

namespace {

enum class PathOrder { Less, Same, Greater };

/// A file's path against a path. (A path that ends with one of the texts is the same for the engine, too.)
PathOrder ComparePath(const TaggedFile& file, const char* pPath) {
    for (const char* pText : file.pTexts) {
        for (;; ++pText, ++pPath) {
            if (*pText != *pPath) break;
            if (*pText == '\0') return PathOrder::Same;
        }
        if (*pPath == '\0') return PathOrder::Greater;
        if (*pText != '\0') return static_cast<u8>(*pText) < static_cast<u8>(*pPath) ? PathOrder::Less : PathOrder::Greater;
    }
    return PathOrder::Less;
}

namespace RecordFlag {
constexpr u32 PreActorRenderer = 1u << 15;
constexpr u32 FarActor = 1u << 17;
constexpr u32 Unk22 = 1u << 22;   // (meaning unknown)
}  // namespace RecordFlag

const char* FindComponent(const ActorParam& param, const char* pName) {
    const ActorParam* pOwner = agl::utl::FindParameterOwner(&param, &ActorParam::ownComponents, ActorParamTypeId);
    const char* const* ppValue = pOwner->components.Find(CalcNameHash(pName));
    return ppValue ? *ppValue : "";
}

void FillFromSystemSetting(ActorInfoRecord& record, const ActorSystemSetting& setting) {
    const auto& type = ActorSystemSettingTypeId;
    record.unk98 = static_cast<u32>(agl::utl::GetInheritedValue(&setting, &ActorSystemSetting::unk40, &ActorSystemSetting::ownUnk40, type));
    record.unk94 = agl::CalcTextureNameHash(agl::utl::GetInheritedValue(&setting, &ActorSystemSetting::pUnk38, &ActorSystemSetting::ownUnk38, type));
    record.unk9c = static_cast<u8>(agl::utl::GetInheritedValue(&setting, &ActorSystemSetting::unk44, &ActorSystemSetting::ownUnk44, type));
}

void FillFromParam(ActorInfoRecord& record, const ActorParam& param) {
    record.fileName[sizeof(record.fileName) - 1] = '\0';
    CopyActorFileName(record.fileName, FindComponent(param, "ActorNameRef"));
    record.fileName[sizeof(record.fileName) - 1] = '\0';
    if (record.fileName[0] == '\0') CopyActorName(record.fileName, record.name);

    const char* pSettingRef = FindComponent(param, "SystemSetting");
    record.unk9c = 0;
    record.unk94 = agl::CalcTextureNameHash("ActorBase");
    record.unk98 = 3;
    if (pSettingRef[0] != '\0') {
        sead::FixedSafeString<0x100> path;
        ParamPathResolver& resolver = GetParamPathResolver();
        if (resolver.IsEnabled()) {
            resolver.Resolve(path, pSettingRef);
        } else {
            ResolveParamPath(path, pSettingRef);
        }
        if (ActorParamResource* pResource = AcquireSystemSetting(path.cstr())) {
            if (pResource->pParam && agl::utl::CastParameterObject(pResource->pParam, ActorSystemSettingTypeId))
                FillFromSystemSetting(record, *static_cast<const ActorSystemSetting*>(pResource->pParam));
            ReleaseActorParam(pResource);
        }
    }

    record.unkBc &= ~(RecordFlag::PreActorRenderer | RecordFlag::FarActor);
    if (GetTaggedFiles().HasTag(record.paramIndex, "UsePreActorRenderer")) record.unkBc |= RecordFlag::PreActorRenderer;
    if (GetTaggedFiles().HasTag(record.paramIndex, "IsFarActor")) record.unkBc |= RecordFlag::FarActor;
    record.unkBc |= RecordFlag::Unk22;
}

}  // namespace

u32 TaggedFileList::GetCount() const { return ppFiles ? fileCount : agl::utl::BymlArray::GetElementCount(paths) / 3; }

TaggedFile TaggedFileList::GetFile(u32 index) const {
    if (ppFiles) return *ppFiles[index];
    TaggedFile file;
    for (u32 i = 0; i < 3; ++i) file.pTexts[i] = agl::utl::BymlArray::GetString(paths, 3 * index + i);
    return file;
}

s32 TaggedFileList::Find(const char* pPath) const {
    const u32 count = GetCount();
    if (count == 0) return -1;
    u32 low = 0;
    u32 high = count - 1;
    while (low < high) {
        const u32 middle = (low + high) / 2;
        const PathOrder order = ComparePath(GetFile(middle), pPath);
        if (order == PathOrder::Same) return static_cast<s32>(middle);
        if (order == PathOrder::Less) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return ComparePath(GetFile(low), pPath) == PathOrder::Same ? static_cast<s32>(low) : -1;
}

s32 FindActorParamIndex(const char* pActorPath) {
    sead::FixedSafeString<0x100> path;
    path.format("Work/%s.engine__actor__ActorParam.gyml", pActorPath);
    return GetTaggedFiles().files.Find(path.cstr());
}

const ActorInfoValues* FindActorInfoValues(const char* pName) {
    const ActorInfoRows& rows = GetActorInfoRows();
    u32 low = 0;
    u32 high = rows.count;
    while (low < high) {
        const u32 middle = (low + high) / 2;
        if (std::strcmp(rows.ppRows[middle]->pRowName, pName) < 0) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return low < rows.count && std::strcmp(rows.ppRows[low]->pRowName, pName) == 0 ? rows.ppRows[low] : nullptr;
}

const char* const* ParamNameMap::Find(u64 hash) const {
    for (const ParamNameMap* pMap = this; pMap; pMap = pMap->pNext) {
        const ParamNameNode* pNode = pMap->pRoot;
        while (pNode) {
            if (pNode->hash == hash) return &pNode->pValue;
            pNode = hash < pNode->hash ? pNode->pLess : pNode->pGreater;
        }
    }
    return nullptr;
}

void FillActorInfoRecordFromParam(ActorInfoRecord& record) {
    sead::FixedSafeString<0x100> path;
    path.format("Actor/%s", record.name);
    ActorParamResource* pResource = AcquireActorParam(path.cstr());
    if (pResource && pResource->pParam) {
        FillFromParam(record, *static_cast<const ActorParam*>(pResource->pParam));
    } else {
        record.pUnkA0 = record.pUnkA8 = "";
    }
    if (pResource) ReleaseActorParam(pResource);
}

namespace {

constexpr char EmptyName[] = "";

namespace ValueRecordFlag {   // (meanings unknown)
constexpr u32 Unke6 = 1u << 15;
constexpr u32 Unke4 = 1u << 16;
constexpr u32 Unke1 = 1u << 17;
constexpr u32 Unke2 = 1u << 19;
constexpr u32 Unke3 = 1u << 20;
constexpr u32 Unke5 = 1u << 21;
constexpr u32 Unke0 = 1u << 22;
}  // namespace ValueRecordFlag

void SetFlag(u32& flags, u32 flag, u8 value) { flags = (value & 1u) != 0 ? flags | flag : flags & ~flag; }

void FillFromValues(ActorInfoRecord& record, const ActorInfoValues& values) {
    record.fileName[0] = '\0';
    CopyActorFileName(record.fileName, values.pPath);
    if (record.fileName[0] == '\0') {
        CopyActorName(record.fileName, record.name);
    }

    record.unk94 = agl::CalcTextureNameHash(values.pUnk50);
    record.unk98 = values.unk84;
    record.unk9c = values.unk90 == 1;
    SetFlag(record.unkBc, ValueRecordFlag::Unke6, values.unke6);
    SetFlag(record.unkBc, ValueRecordFlag::Unke1, values.unke1);
    SetFlag(record.unkBc, ValueRecordFlag::Unke4, values.unke4);
    SetFlag(record.unkBc, ValueRecordFlag::Unke2, values.unke2);
    SetFlag(record.unkBc, ValueRecordFlag::Unke3, values.unke3);
    SetFlag(record.unkBc, ValueRecordFlag::Unke5, values.unke5);
    SetFlag(record.unkBc, ValueRecordFlag::Unke0, values.unke0);

    const bool hasNames = values.unke6 != 0 && values.pUnk60[0] != '\0' && values.pUnk68[0] != '\0';
    record.pUnkA0 = hasNames ? values.pUnk68 : EmptyName;
    record.pUnkA8 = hasNames ? values.pUnk60 : EmptyName;
    for (s32 i = 0; i < 3; ++i) record.unkB0[i] = hasNames ? values.unk98[i] : 1.0f;
}

bool HasAnyArray(const ActorInfoValues& values) {
    using agl::utl::BymlArray;
    return BymlArray::GetCount(values.unk40) != 0 || BymlArray::GetCount(values.unk30) != 0 || BymlArray::GetCount(values.unk20) != 0;
}

}  // namespace

/// A path's file name up to its first dot. Without a slash the engine also drops the letter before the dot, and keeps a
/// path that starts with the dot whole.
void CopyActorFileName(char (&out)[0x40], const char* pPath) {
    if (pPath[0] == '\0') return;
    const char* pSlash = std::strrchr(pPath, '/');
    const char* pName = pSlash ? pSlash + 1 : pPath;
    if (pName[0] == '\0') return;
    usize length = std::strcspn(pName, ".");
    if (pSlash == nullptr && pName[length] == '.') length = length != 0 ? length - 1 : std::strlen(pName);
    if (length > sizeof(out) - 1) length = sizeof(out) - 1;
    std::memcpy(out, pName, length);
    out[length] = '\0';
}

void CopyActorName(char (&out)[0x40], const char (&name)[0x40]) {
    const usize length = strnlen(name, sizeof(out) - 1);
    std::memcpy(out, name, length);
    out[length] = '\0';
}

void FillActorInfoRecord(ActorInfoRecord& record, s32 fromParam) {
    sead::FixedSafeString<0x100> path;
    path.format("Actor/%s", record.name);
    record.paramIndex = FindActorParamIndex(path.cstr());
    record.pValues = FindActorInfoValues(record.name);

    const bool useParam = (fromParam & 1) != 0;
    if (!useParam && record.pValues) {
        FillFromValues(record, *record.pValues);
    } else {
        if (!useParam) record.pUnkA0 = record.pUnkA8 = EmptyName;
        FillActorInfoRecordFromParam(record);
    }
    record.unkC0 = record.pValues == nullptr || record.pValues->unkb4 != 0.0f;
}

void CalcActorInfoBounds(ActorInfoBounds& bounds, ActorInfoRecord& record) {
    if (bounds.flags & ActorInfoBounds::Done) return;
    bounds.pRecord = &record;
    if (record.pUnkA0[0] != '\0') {
        bounds.pBlock = new (AllocActorInfoMemory(sizeof(ActorInfoBoundsBlock), 8)) ActorInfoBoundsBlock;
        const u32 count = record.pValues ? agl::utl::BymlArray::GetCount(record.pValues->unk10) : 0;
        if (count != 0 && HasAnyArray(*record.pValues)) {
            if (void* pMemory = AllocActorInfoMemory(count * sizeof(ActorInfoBoundsEntry), 8)) {
                auto* pEntries = static_cast<ActorInfoBoundsEntry*>(pMemory);
                for (u32 i = 0; i < count; ++i) new (&pEntries[i]) ActorInfoBoundsEntry;
                bounds.pBlock->entryCount = count;
                bounds.pBlock->pEntries = pEntries;
            }
        }
    }
    bounds.flags |= ActorInfoBounds::Done;
}

}  // namespace gsys
