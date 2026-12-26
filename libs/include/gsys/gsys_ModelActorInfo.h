#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_ModelUnit.h"
#include "sead/sead_SafeString.h"
#include "nn/os/os_Mutex.h"
#include "settings/ActorParam.h"
#include "settings/ActorSystemSetting.h"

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
    /// By the tag's number; negative: not there
    bool HasTag(s32 fileIndex, s32 tag) const;
};
static_assert(NN_OFFSETOF(TaggedFiles, files) == 0x20);
static_assert(NN_OFFSETOF(TaggedFiles, tags) == 0x50);
static_assert(NN_OFFSETOF(TaggedFiles, pBits) == 0x70);

/// The module of the parameter files
struct ParamFileModule {
    u8 reserved00[0x40] = {};
    const TaggedFiles* pTaggedFiles = nullptr;    // +0x40
};
static_assert(NN_OFFSETOF(ParamFileModule, pTaggedFiles) == 0x40);
extern const ParamFileModule* const s_pParamFileModule;
inline const TaggedFiles& GetTaggedFiles() { return *s_pParamFileModule->pTaggedFiles; }

/// The tags the game asks for by number, and their numbers in the files' table
enum KnownTag : u32 {
    Tag_RoomCullingIgnore = 50,
    Tag_Count = 62,
};
extern const s32 s_TagIndices[Tag_Count];

/// The ActorInfo rows, sorted by name
struct ActorInfoRows {
    u32 count = 0;                              // +0x38
    const ActorInfoValues* const* ppRows = nullptr;   // +0x40
};



using engine::actor::ActorParam;

using engine::actor::ActorSystemSetting;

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
