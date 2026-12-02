#include <cstring>
#include <new>

#include "agl/agl_DrawContext.h"
#include "gsys/gsys_ModelActorInfo.h"
#include "sead/sead_SafeString.h"

namespace gsys {

namespace {

constexpr char EmptyName[] = "";

namespace RecordFlag {   // (meanings unknown)
constexpr u32 Unke6 = 1u << 15;
constexpr u32 Unke4 = 1u << 16;
constexpr u32 Unke1 = 1u << 17;
constexpr u32 Unke2 = 1u << 19;
constexpr u32 Unke3 = 1u << 20;
constexpr u32 Unke5 = 1u << 21;
constexpr u32 Unke0 = 1u << 22;
}  // namespace RecordFlag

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
    SetFlag(record.unkBc, RecordFlag::Unke6, values.unke6);
    SetFlag(record.unkBc, RecordFlag::Unke1, values.unke1);
    SetFlag(record.unkBc, RecordFlag::Unke4, values.unke4);
    SetFlag(record.unkBc, RecordFlag::Unke2, values.unke2);
    SetFlag(record.unkBc, RecordFlag::Unke3, values.unke3);
    SetFlag(record.unkBc, RecordFlag::Unke5, values.unke5);
    SetFlag(record.unkBc, RecordFlag::Unke0, values.unke0);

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
