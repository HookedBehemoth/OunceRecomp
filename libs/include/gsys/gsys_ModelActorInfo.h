#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_ModelUnit.h"
#include "sead/sead_SafeString.h"
#include "nn/os/os_Mutex.h"

namespace gsys {

/// The actor table's record of a name, or null (actor_info_lookup, not ported)
/// Values of unknown use, one per entry of ActorInfoValues::animationResources
struct ActorInfoBoundsEntry {
    u16 unk00 = 1;
    u32 reserved04[9] = {};
};
static_assert(sizeof(ActorInfoBoundsEntry) == 0x28);

struct ActorInfoBoundsBlock {
    u64 reserved00 = 0;
    u16 unk08 = 1;
    u32 reserved0c[9] = {};
    u32 entryCount = 0;                         // +0x30
    ActorInfoBoundsEntry* pEntries = nullptr;   // +0x38
    u64 reserved40[2] = {};
};
static_assert(sizeof(ActorInfoBoundsBlock) == 0x50);
static_assert(NN_OFFSETOF(ActorInfoBoundsBlock, pEntries) == 0x38);

/// What is known of a record's actor besides (some of it)
struct ActorInfoBounds {
    const ActorInfoRecord* pRecord = nullptr;   // +0x00
    ActorInfoBoundsBlock* pBlock = nullptr;     // +0x08
    u8 reserved10[0x2c] = {};
    u32 flags = 0;   // +0x3c: bit 8: done
    static constexpr u32 Done = 1u << 8;
};
static_assert(sizeof(ActorInfoBounds) == 0x40);

/// Told of every new record
struct ActorInfoHook {
    virtual void OnRecord(ActorInfoRecord& record) = 0;
};

/// The actors' records by name; a name not met before gets the next record
struct ActorInfoTable {
    u32* pHashes = nullptr;                // +0x68: murmur3 of the name, 0: empty
    s16* pIndices = nullptr;               // +0x70: the record, < 0: none
    s32 slotsUsed = 0;                     // +0x78
    u32 slotCount = 0;                     // +0x7c
    nn::os::MutexType mutex;               // +0x80
    u32 recordCount = 0;                   // +0xa0
    ActorInfoRecord* pRecords = nullptr;   // +0xa8
    u32 boundsCount = 0;                   // +0xb0
    ActorInfoBounds* pBounds = nullptr;    // +0xb8
    u32 nextRecord = 0;                    // +0xc0: atomic
    ActorInfoHook* pHook = nullptr;        // +0x150: part of the table

    const ActorInfoRecord* Find(const char* pName);

private:
    static constexpr u32 NoRecord = 0xffff;
    s32 FindIndex(u32 hash) const;
    u32 Lookup(const char* pName);
    void Insert(u32 hash, s16 index);
    void InitRecord(const char* pName, s16 index);
};

/// A record from its name (gsys_ActorInfoParam.cpp); `fromParam`: not from the ActorInfo values
void FillActorInfoRecord(ActorInfoRecord& record, s32 fromParam);
void CalcActorInfoBounds(ActorInfoBounds& bounds, ActorInfoRecord& record);

/// The ActorParam file of an actor's path ("Actor/..."), or -1 (gsys_ActorInfoParam.cpp)
s32 FindActorParamIndex(const char* pActorPath);
const ActorInfoValues* FindActorInfoValues(const char* pName);
/// From the actor's ActorParam file and its SystemSetting
void FillActorInfoRecordFromParam(ActorInfoRecord& record);

/// A path's file name up to its first dot; and an actor's name (gsys_ActorInfoParam.cpp)
void CopyActorFileName(char (&out)[0x40], const char* pPath);
void CopyActorName(char (&out)[0x40], const char (&name)[0x40]);

/// The files a tag table knows, sorted; each is three texts, its path the three in a row
struct TaggedFile {
    const char* pTexts[3] = {};
};

struct TaggedFileList {
    agl::utl::BymlIter paths;                     // +0x00: three texts a file; without ppFiles
    u32 fileCount = 0;                            // +0x10
    const TaggedFile* const* ppFiles = nullptr;   // +0x18

    s32 Find(const char* pPath) const;

private:
    u32 GetCount() const;
    TaggedFile GetFile(u32 index) const;
};
static_assert(NN_OFFSETOF(TaggedFileList, ppFiles) == 0x18);

/// The tags' names, sorted
struct TagList {
    agl::utl::BymlIter names;                     // +0x00: a text a tag; without ppNames
    u32 count = 0;                                // +0x10
    const char* const* ppNames = nullptr;         // +0x18

    u32 GetCount() const { return ppNames ? count : agl::utl::BymlArray::GetElementCount(names); }
    s32 Find(const char* pName) const;
};
static_assert(NN_OFFSETOF(TagList, ppNames) == 0x18);

/// The files that have tags (the module's object at +0x40)
struct TaggedFiles {
    u8 reserved00[0x20] = {};
    TaggedFileList files;                         // +0x20
    u8 reserved40[0x10] = {};
    TagList tags;                                 // +0x50
    const u8* pBits = nullptr;                    // +0x70: a bit per tag, for each file

    bool HasTag(s32 fileIndex, const char* pTag) const;
};
static_assert(NN_OFFSETOF(TaggedFiles, files) == 0x20);
static_assert(NN_OFFSETOF(TaggedFiles, tags) == 0x50);
static_assert(NN_OFFSETOF(TaggedFiles, pBits) == 0x70);

/// The ActorInfo rows, sorted by name
struct ActorInfoRows {
    u32 count = 0;                              // +0x38
    const ActorInfoValues* const* ppRows = nullptr;   // +0x40
};

/// A parameter object by name (the engine's search tree: smaller hashes left); a map without a name asks the next
struct ParamNameNode {
    const ParamNameNode* pLess = nullptr;      // +0x00
    const ParamNameNode* pGreater = nullptr;   // +0x08
    u8 reserved10[8] = {};
    u64 hash = 0;                              // +0x18
    u8 reserved20[8] = {};
    const char* pValue = nullptr;              // +0x28
};
static_assert(NN_OFFSETOF(ParamNameNode, pValue) == 0x28);

struct ParamNameMap {
    u8 reserved00[8] = {};
    const ParamNameNode* pRoot = nullptr;      // +0x08
    u8 reserved10[0x20] = {};
    const ParamNameMap* pNext = nullptr;       // +0x30

    const char* const* Find(u64 hash) const;
};
static_assert(NN_OFFSETOF(ParamNameMap, pNext) == 0x30);

extern const agl::utl::ParameterTypeId ActorParamTypeId;
extern const agl::utl::ParameterTypeId ActorSystemSettingTypeId;

/// An actor's parameter files, by kind (engine__actor__ActorParam)
struct ActorParam : agl::utl::InheritedParameterObj<ActorParam> {
    u8 reserved28[0x18] = {};
    ParamNameMap components;                   // +0x40
    u8 reserved78[0xa] = {};
    u8 ownComponents = 0;                      // +0x82
};
static_assert(NN_OFFSETOF(ActorParam, components) == 0x40);
static_assert(NN_OFFSETOF(ActorParam, ownComponents) == 0x82);
/// ActorParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&ActorParamTypeId,
                                 agl::utl::Inherit<&ActorParam::components, &ActorParam::ownComponents>>
InheritedValues(const ActorParam*) { return {}; }

/// An actor's SystemSetting file (field visitor f_83bfa2c0)
struct ActorSystemSetting : agl::utl::InheritedParameterObj<ActorSystemSetting> {
    u8 reserved28[0x10] = {};
    const char* pClassName = "";               // +0x38: ClassName, into ActorInfoRecord::classNameHash
    s32 calcPriority = 0;                      // +0x40: CalcPriority
    s32 coreUsedLevel = 0;                     // +0x44: CoreUsedLevel
    u8 isCalcNodePushBack = 0;                 // +0x48: IsCalcNodePushBack
    u8 ownCalcPriority = 0;                    // +0x49
    u8 ownClassName = 0;                       // +0x4a
    u8 ownIsCalcNodePushBack = 0;              // +0x4b
    u8 ownCoreUsedLevel = 0;                   // +0x4c
};
static_assert(NN_OFFSETOF(ActorSystemSetting, pClassName) == 0x38);
static_assert(NN_OFFSETOF(ActorSystemSetting, isCalcNodePushBack) == 0x48);
static_assert(NN_OFFSETOF(ActorSystemSetting, ownCoreUsedLevel) == 0x4c);
/// ActorSystemSetting's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&ActorSystemSettingTypeId,
                                 agl::utl::Inherit<&ActorSystemSetting::calcPriority, &ActorSystemSetting::ownCalcPriority>,
                                 agl::utl::Inherit<&ActorSystemSetting::pClassName, &ActorSystemSetting::ownClassName>,
                                 agl::utl::Inherit<&ActorSystemSetting::isCalcNodePushBack, &ActorSystemSetting::ownIsCalcNodePushBack>,
                                 agl::utl::Inherit<&ActorSystemSetting::coreUsedLevel, &ActorSystemSetting::ownCoreUsedLevel>>
InheritedValues(const ActorSystemSetting*) { return {}; }

/// A loaded parameter file (GameBancParamResource is the stage's)
struct ActorParamResource {
    u8 reserved00[0x150] = {};
    const void* pParam = nullptr;              // +0x150: an object of the file's type
};
static_assert(NN_OFFSETOF(ActorParamResource, pParam) == 0x150);

/// Another way to a file's path
struct ParamPathResolver {
    virtual void Resolve(sead::BufferedSafeString& out, const char* pReference) = 0;
    virtual bool IsEnabled() = 0;

protected:
    ~ParamPathResolver() = default;
};

// ---- engine calls (not ported) ----

ParamPathResolver& GetParamPathResolver();
const TaggedFiles& GetTaggedFiles();
const ActorInfoRows& GetActorInfoRows();
/// A parameter file, with a reference; null without one
ActorParamResource* AcquireActorParam(const char* pActorPath);
ActorParamResource* AcquireSystemSetting(const char* pPath);
void ReleaseActorParam(ActorParamResource* pResource);
/// A physics file's path from a reference to it; false for another kind
bool ResolvePhysicsPath(sead::BufferedSafeString& out, const char* pReference, s32 unk);

// ---- gsys_ResourcePath.cpp ----

/// A file's path from a reference to it: the reference without "Work/", the ending as the built files have it
void ResolveParamPath(sead::BufferedSafeString& out, const char* pReference);

/// Find in the actors' table
const ActorInfoRecord* FindActorInfo(const char* pName);
ActorInfoTable& GetActorInfoTable();
/// Of the actor info's heap; may be null
void* AllocActorInfoMemory(u64 size, s32 alignment);

}  // namespace gsys
