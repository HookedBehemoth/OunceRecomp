#pragma once

#include "engine/engine_Boundary.h"

#include "agl/agl_CompactibleHeap.h"
#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_TextureData.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Mutex.h"
#include "nn/os/os_ReaderWriterLock.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_OffsetList.h"
#include "sead/sead_Thread.h"
#include "sead/sead_TreeMap.h"
#include "tera/tera_Node.h"

namespace tera {

class SceneListener;
struct GridMesh;
struct LodMesh;
struct DrawOverride;
struct DrawResources;
struct GraphicsConfig;
struct TargetSet;

// The grid meshes of one resolution along a patch's seams.
struct SeamMeshes {
    LodMesh* x;
    LodMesh* z;
};
static_assert(sizeof(SeamMeshes) == 0x10);

// A path on the stack
struct PathBuffer {
    char* top = buffer;
    s32 size = sizeof(buffer);
    char buffer[0x100] = {};
};

// What a request of the stream manager gave.
enum class StreamResult : u32 {
    Busy = 0,         // try again later
    Queued = 1,
    Unchanged2 = 2,   // (2 to 5: there was no need to; 4 and 5: the texture is there)
    Unchanged3 = 3,
    Present = 4,
    PresentToo = 5,
    NotNeeded = 6,    // a post of a posted load, a cancel of one that is not
};

// Which terrain texture a request is for.
struct TerrainTextureKey {
    Scene* scene;             // +0x00
    Node* node;               // +0x08
    const Descriptor* desc;   // +0x10
    const Scene* scene_again; // +0x18
    u16 scene_id;             // +0x20
    u16 manager_serial;       // +0x22
    u32 serial;               // +0x24
    u32 node_id;              // +0x28
    u32 unk_2c;
    u8 kind;                  // +0x30
    u8 unk_31[0xf];
};
static_assert(sizeof(TerrainTextureKey) == 0x40);

struct StreamNotice;

// Is told of an event of a texture (one per event).
class GUEST_CLASS() StreamListener {
public:
    GUEST_VIRTUAL(0x0) bool Notify(const StreamNotice& notice);
};

// Asks for a texture file.
struct StreamRequest {
    const char* name;             // +0x00: names the texture: the scene, its folder and the file
    const char* file;             // +0x08: "" without one
    u32 owner_type;               // +0x10
    u32 priority;                 // +0x14
    u8 replaces_same;             // +0x18: StreamJobFlag::ReplaceSame (1)
    u8 replaces_other;            // +0x19: StreamJobFlag::ReplaceOther (1)
    u8 unk_1a;                    // +0x1a: StreamJobFlag::Unk3 (1)
    u8 no_variant;                // +0x1b
    u32 cpu_align;                // +0x1c
    u32 cpu_size;                 // +0x20
    u32 gpu_align;                // +0x24
    u32 gpu_size;                 // +0x28
    u32 unk_2c;
    u32 data_align;               // +0x30: 8
    u64 data_size;                // +0x38
    TerrainTextureKey key;        // +0x40
    StreamListener* listeners[6]; // +0x80
};

static_assert(NN_OFFSETOF(StreamRequest, key) == 0x40);
static_assert(NN_OFFSETOF(StreamRequest, listeners) == 0x80);
static_assert(sizeof(StreamRequest) == 0xb0);

// Takes a texture's request back or drops the texture.
struct StreamDrop {
    const char* name;           // +0x00
    u32 owner_type;             // +0x08
    u8 replaces_same;           // +0x0c: StreamJobFlag::ReplaceSame (1)
    u8 replaces_other;          // +0x0d: StreamJobFlag::ReplaceOther (1)
    TerrainTextureKey key;      // +0x10
    StreamListener* listener;   // +0x50
};
static_assert(NN_OFFSETOF(StreamDrop, key) == 0x10);
static_assert(NN_OFFSETOF(StreamDrop, listener) == 0x50);

// Other threads change the same bytes.
template <typename E>
inline void SetBits(E& value, E bits) { nn::os::AtomicRef<E>(value).fetch_or(bits); }
template <typename E>
inline void ClearBits(E& value, E bits) { nn::os::AtomicRef<E>(value).fetch_and(~bits); }

// The memory of a texture of the stream manager

struct StreamMemory : agl::TextureMemory {
    void Lock();
    void LockIfUnlocked();
    void Unlock();
    void UnlockIfLocked();
    void Free(agl::CompactibleHeap& from);
};
static_assert(sizeof(StreamMemory) == 0x18);

/// StreamNotice::flags
enum class StreamNoticeFlag : u32 {
    None = 0,
    LoadedNow = 1u << 0,   // (the two flags of a running job)
    Running = 1u << 1,
    Changed = 1u << 2,
    Moving = 1u << 3,
    Unk4 = 1u << 4,   // (the texture's StreamTextureTold::Unk6)
    Blank = 1u << 5,   // (the texture's)
};
NN_UTIL_ENUM_FLAGS(StreamNoticeFlag)

// What a texture's owner is told
struct StreamNotice {
    const char* name;         // +0x00
    StreamNoticeFlag flags;                // +0x08
    const void* texture;      // +0x10
    const void* data;         // +0x18
    u64 data_size;            // +0x20
    void* cpu_memory;         // +0x28
    s64 cpu_size;             // +0x30
    const agl::GPUMemAddress* gpu_memory;   // +0x38
    s64 gpu_size;             // +0x40
};
static_assert(NN_OFFSETOF(StreamNotice, gpu_size) == 0x40);

class StreamFileDevice;

struct StreamLoad;

// Makes a texture of its file
class GUEST_CLASS() StreamLoader {
public:
    GUEST_VIRTUAL(0x0) bool Load(StreamLoad& load, const char* const& path, const u8* file, u64 size);
};

class GUEST_CLASS() StreamOwner {
public:
    GUEST_VIRTUAL(0x0) s32 Notify(const StreamNotice& notice, s32 event);
};

struct StreamHeaps;

/// StreamTexture::flags
enum class StreamTextureFlag : u8 {
    None = 0,
    ReplaceSame = 1u << 0,   // (0, 1, 2 and 4: the request's)
    ReplaceOther = 1u << 1,
    NoVariant = 1u << 2,
    Blank = 1u << 3,   // its load failed: its memory is zero
    Unk4 = 1u << 4,   // (the request's unk_1a; no reader known)
};
NN_UTIL_ENUM_FLAGS(StreamTextureFlag)

/// StreamTexture::state
enum class StreamTextureState : u8 {
    None = 0,
    Movable = 1u << 0,   // its owner has not locked it: its memory is not locked
    Moving = 1u << 1,   // its memory is being moved
    Present = 1u << 2,   // in the list of the present ones
    Released = 1u << 3,   // in the list of the released ones
    Kept = 1u << 4,
};
NN_UTIL_ENUM_FLAGS(StreamTextureState)

/// StreamTexture::told
enum class StreamTextureTold : u8 {
    None = 0,
    Unk0 = 1u << 0,   // (into the notice of a running job)
    LoadedBefore = 1u << 1,   // (kept when its load is told anew)
    Loaded = 1u << 2,   // the events its listeners were told of
    Posted = 1u << 3,
    Dropped = 1u << 4,
    Retired = 1u << 5,
    Unk6 = 1u << 6,   // told on as StreamNoticeFlag::Unk4 (no writer known)
};
NN_UTIL_ENUM_FLAGS(StreamTextureTold)

// A texture of the stream manager; its data lie behind it.
struct StreamTexture {
    static constexpr usize kDataOffset = 0x138;

    u32 owner_type;            // +0x000
    u32 name_hash;             // +0x004
    const char* name;          // +0x008
    u32 retire_order;          // +0x010: low first
    StreamTextureFlag flags;                  // +0x014
    StreamTextureState state;                  // +0x015
    StreamTextureTold told;                   // +0x016
    u8 unk_017;
    StreamHeaps* heaps;        // +0x018: of the texture itself, of its memory
    StreamHeaps* cpu_heaps;    // +0x020
    StreamHeaps* gpu_heaps;    // +0x028
    StreamMemory cpu;          // +0x030
    StreamMemory gpu;          // +0x048
    u16 cpu_align;             // +0x060
    u16 gpu_align;             // +0x062
    u16 data_align;            // +0x064
    u16 data_size;             // +0x066
    u8 unk_068[0x88 - 0x68];
    sead::ListNode locked_node;   // +0x088: in the manager's locked textures
    const char* file;          // +0x098
    const agl::GPUMemAddress* gpu_memory;   // +0x0a0: where its GPU memory is, null when it has none any more
    StreamListener* listeners[5];   // +0x0a8: the request's
    StreamOwner* owner;        // +0x0d0
    TerrainTextureKey key;     // +0x0d8: (the owner's; terrain textures')
    agl::GPUMemAddress gpu_place;   // +0x118

    bool IsLocked() const { return locked_node.isLinked(); }
    // Which of two textures goes first
    bool IsBefore(const StreamTexture& other) const;
    StreamNotice MakeNotice(StreamNoticeFlag flags) const;
    agl::GPUMemAddress FindGpuMemory() const;
    // (null without an alignment)
    u8* GetData() const;
    void ClearMemory();
    void NotifyRelease();
};
static_assert(NN_OFFSETOF(StreamTexture, told) == 0x16);
static_assert(NN_OFFSETOF(StreamTexture, locked_node) == 0x88);
static_assert(NN_OFFSETOF(StreamTexture, listeners) == 0xa8);
static_assert(NN_OFFSETOF(StreamTexture, cpu) == 0x30);
static_assert(NN_OFFSETOF(StreamTexture, gpu) == 0x48);
static_assert(NN_OFFSETOF(StreamTexture, data_align) == 0x64);
static_assert(NN_OFFSETOF(StreamTexture, gpu_memory) == 0xa0);
static_assert(NN_OFFSETOF(StreamTexture, owner) == 0xd0);
static_assert(NN_OFFSETOF(StreamTexture, key) == 0xd8);
static_assert(sizeof(StreamTexture) == StreamTexture::kDataOffset);

// A heap that the textures themselves are in (the engine's own; its vtable not labelled: +0x20 as
// tera::StreamManager::RemoveHeaps calls it)
struct GUEST_CLASS() StreamFrameHeap {
    GUEST_VIRTUAL(0x20) void unk_20();
    GUEST_VIRTUAL(0x38) void* Alloc(u64 size, s32 align, u32 a, u32 b, u32 c);
    GUEST_VIRTUAL(0x40) void Free(u64 address);

    const void* pVtable;
    u8 unk_008[0x1ed8 - 0x8];
    u64 first;   // +0x1ed8
    u64 last;    // +0x1ee0

    bool HasAddress(u64 address) const { return first <= address && address < last; }
};
static_assert(NN_OFFSETOF(StreamFrameHeap, first) == 0x1ed8);

// The heaps of one group of textures
struct StreamHeaps {
    agl::ResourceHeapMemory memory;     // +0x000: the GPU memory (its start the heaps' address) and its pool (0x298)
    sead::Heap* whole;        // +0x298: holds the three
    StreamFrameHeap* frame;   // +0x2a0
    agl::CompactibleHeap* cpu;   // +0x2a8
    agl::CompactibleHeap* gpu;   // +0x2b0
    u8 unk_2b8[0x2d0 - 0x2b8];
};
static_assert(NN_OFFSETOF(StreamHeaps, whole) == 0x298);
static_assert(sizeof(StreamHeaps) == 0x2d0);

// The time a group of heaps took, kept by the stream manager (+0x7fc8; its meaning is a guess)
struct StreamHeapsTiming {
    const StreamHeaps* heaps;   // +0x00: whose
    u64 unk_08;                 // +0x08: cleared with start and end
    u64 start;                  // +0x10
    u64 end;                    // +0x18
    u64 unk_20;
    u64 unk_28;
    u64 unk_30;
    u64 unk_38;
    u64 unk_40;
    u8 reserved_48[0x18];
};
static_assert(NN_OFFSETOF(StreamHeapsTiming, unk_40) == 0x40);
static_assert(sizeof(StreamHeapsTiming) == 0x60);

// The shown scenes' resources marked to be looked at again, with isRefresh their textures' streaming refreshed
GUEST_CALL() void InvalidateShownScenes(GraphicsConfig* pGraphics, bool isRefresh);

// A name shared by the jobs and textures that use it
struct StreamName {
    StreamName* next_free;   // +0x00 (or its list node)
    u64 unk_08;
    u32 hash;                // +0x10
    u16 uses;                // +0x14
    u8 length;               // +0x16
    char text[0xa1];         // +0x17
};
static_assert(sizeof(StreamName) == 0xb8);

/// StreamJobInfo::flags
enum class StreamJobFlag : u16 {
    None = 0,
    Drop = 1u << 0,   // it drops a texture (else it loads one)
    ReplaceSame = 1u << 1,   // a waiting job of the same kind is taken away
    ReplaceOther = 1u << 2,
    Unk3 = 1u << 3,   // the request's unk_1a, into StreamTextureFlag::Unk4
    Waiting = 1u << 5,
    LoadedNow = 1u << 6,
    Running = 1u << 7,
    NoVariant = 1u << 8,
};
NN_UTIL_ENUM_FLAGS(StreamJobFlag)

// What a job of the stream manager does
struct StreamJobInfo {
    static constexpr u32 kOwnerTera = 0x54657261;   // "Tera"

    static constexpr StreamJobFlag kMadeFlagsClear = static_cast<StreamJobFlag>(0x1ff);      // the flags that making a job sets anew

    StreamJobFlag flags = StreamJobFlag::NoVariant;           // +0x00
    u32 name_hash = 0xffffffff;           // +0x04
    const char* name = nullptr;           // +0x08
    const char* file = nullptr;           // +0x10
    u32 owner_type = 0;                   // +0x18
    u32 priority = 0;                     // +0x1c: high first
    u32 unk_20 = 0;                       // +0x20: 0 (no reader known)
    u16 data_align = 0;                   // +0x24
    u16 data_size = 0;                    // +0x26
    u32 cpu_align = 0;                    // +0x28: (the four are 0 until the file tells them)
    u32 cpu_size = 0;                     // +0x2c
    u32 gpu_align = 0;                    // +0x30
    u32 gpu_size = 0;                     // +0x34
    u32 time = 0;                         // +0x38: when it was made
    u32 other_time = 0;                   // +0x3c
    const u32* now = nullptr;             // +0x40: the manager's clock
    StreamTexture* texture = nullptr;     // +0x48
    StreamListener* listeners[6] = {};    // +0x50: the first is a StreamLoader, the last a StreamOwner
    TerrainTextureKey key;                // +0x80: (the owner's; terrain textures')

    StreamLoader* GetLoader() const { return reinterpret_cast<StreamLoader*>(listeners[0]); }
    u32 GetAge() const { return *now >= time ? *now - time : *now - time + 0x80000001u; }
    bool IsSameTexture(const StreamJobInfo& other) const {
        return owner_type == other.owner_type && name_hash == other.name_hash && name == other.name;
    }
};
static_assert(NN_OFFSETOF(StreamJobInfo, now) == 0x40);
static_assert(NN_OFFSETOF(StreamJobInfo, listeners) == 0x50);
static_assert(NN_OFFSETOF(StreamJobInfo, key) == 0x80);
static_assert(sizeof(StreamJobInfo) == 0xc0);

struct StreamJob {
    StreamJob* next_free;   // +0x00 (or its list nodes, to +0x20)
    u8 unk_08[0x18];
    StreamJobInfo info;     // +0x20

    // Which of two jobs comes first
    bool IsBefore(const StreamJob& other) const;
};
static_assert(NN_OFFSETOF(StreamJob, info) == 0x20);
static_assert(sizeof(StreamJob) == 0xe0);

// The next one first (a binary heap)
template <typename T>
struct StreamQueue {
    T** items;           // +0x00
    s32 capacity;        // +0x08
    s32 count;           // +0x0c

    T** Find(const T& item);
    T** SiftUp(T** at);
    void SiftDown(T** at);
    void Push(T* item);
    void Erase(T** at);
};
static_assert(sizeof(StreamQueue<StreamJob>) == 0x10);

// Another priority for what loads or holds a texture, asked for by its name; the update applies them
struct StreamPriorityChange {
    u32 owner_type;     // +0x00
    u32 name_hash;      // +0x04
    const char* name;   // +0x08: a shared one
    u32 priority;       // +0x10
    u32 reserved_14;
};
static_assert(sizeof(StreamPriorityChange) == 0x18);

// The changes waiting, a ring
struct StreamPriorityRing {
    StreamPriorityChange* items;   // +0x00
    s32 capacity;                  // +0x08
    s32 first;                     // +0x0c
    s32 count;                     // +0x10
    u32 reserved_14;
};
static_assert(sizeof(StreamPriorityRing) == 0x18);

// StreamJobInfo::owner_type as a map's key
struct StreamOwnerType {
    u32 type;

    s32 Compare(const StreamOwnerType& other) const { return type < other.type ? -1 : type > other.type ? 1 : 0; }
};

// What a stream manager is made with (terrain_tera_mgr_init fills it)
struct StreamManagerArg {
    sead::Heap* heap;               // +0x00: its own heap's parent
    sead::Heap* timing_heap;        // +0x08: null: no timing
    StreamFileDevice* file_device;  // +0x10
    s32 owner_type_count;           // +0x18: room in the owners' map
    s32 job_count;                  // +0x1c: 0: no jobs, names nor thread
    s32 texture_count;              // +0x20: the present ones'
    s32 thread_priority;            // +0x24: -1: the default
    u32 thread_cores;               // +0x28
    u32 reserved_2c;
    u64 move_work_size;             // +0x30: a compaction's work area, for each of the two; 0: none compacts
    s32 move_job_count;             // +0x38
    f32 release_free_share;         // +0x3c: StreamManager's
    s32 release_max_textures;       // +0x40: StreamManager's
    u32 reserved_44;
    u64 unpack_size;                // +0x48
};
static_assert(NN_OFFSETOF(StreamManagerArg, file_device) == 0x10);
static_assert(NN_OFFSETOF(StreamManagerArg, thread_cores) == 0x28);
static_assert(NN_OFFSETOF(StreamManagerArg, move_work_size) == 0x30);
static_assert(NN_OFFSETOF(StreamManagerArg, unpack_size) == 0x48);

/// StreamManager::flags
enum class StreamManagerFlag : u8 {
    None = 0,
    Compacts = 1u << 1,   // its heaps are compacted (it has the movers)
};
NN_UTIL_ENUM_FLAGS(StreamManagerFlag)

/// The order a compaction's moves are placed in, in the manager's place for it (an agl::HeapMoveComparator)
struct StreamMoveOrder {
    const void* pVirtuals;
    u8 reserved_08[0x18];
};
static_assert(sizeof(StreamMoveOrder) == 0x20);
/// Its table (vt_tera_move_comparator): by the allocations' owners
extern const u8 s_MoveOrderVirtuals[];

struct StreamPost {
    StreamResult result;
    StreamJob* job;   // the waiting one, null without
};

// The load of a texture's file: asked first for the memory it needs, then with that memory
struct StreamLoad {
    const char* name;                     // +0x00
    u32 flags;                            // +0x08: 0
    const TerrainTextureKey* key;         // +0x10
    ResourceData* data;                   // +0x18
    u64 data_size;                        // +0x20
    u8* cpu_memory;                       // +0x28
    s64 cpu_memory_size;                  // +0x30
    const agl::GPUMemAddress* gpu_memory;    // +0x38
    s64 gpu_memory_size;                  // +0x40
    u32 cpu_align;                        // +0x48
    u32 cpu_size;                         // +0x4c: 0: the first call
    u32 gpu_align;                        // +0x50
    u32 gpu_size;                         // +0x54
    u8 failed;                            // +0x58
};
static_assert(NN_OFFSETOF(StreamLoad, key) == 0x10);
static_assert(NN_OFFSETOF(StreamLoad, gpu_memory) == 0x38);
static_assert(NN_OFFSETOF(StreamLoad, cpu_align) == 0x48);
static_assert(NN_OFFSETOF(StreamLoad, failed) == 0x58);

// A terrain texture's file ("TARB"), then its content (packed or not)
struct TileFile {
    char magic[4];       // +0x00
    u8 unk_04[0x6];
    u16 content_offset;  // +0x0a
    u8 unk_0c[0x4];
    u32 packed_size;     // +0x10: 0: not packed
};
static_assert(NN_OFFSETOF(TileFile, packed_size) == 0x10);

// Makes the texture and copies the texels to the GPU (the end of tera::StreamManager::LoadTile)
void UploadTexels(const StreamLoad& load, const Descriptor& desc, const u8* texels);
/// A resource's stream texture was moved: its data over the new memory (tera::OnTextureMoved; the owner is not read)
GUEST_REPLACE() void OnTextureMoved(void* owner, const StreamNotice& notice);

// Decodes a texture's texels; false for a format without a decoder
bool DecodeTexels(u8* out, const u8* file, const Descriptor& desc);

/// TileContent::flags
enum class TileContentFlag : u8 {
    None = 0,
    Encoded = 1u << 7,
};
NN_UTIL_ENUM_FLAGS(TileContentFlag)

struct TileContent {
    // Data of the file: an offset from itself, 0 for none
    struct Data {
        s32 offset;
        u32 size;

        const u8* Get() const { return offset != 0 ? reinterpret_cast<const u8*>(this) + offset : nullptr; }
    };

    u8 unk_00[0x8];
    TileContentFlag flags;                // +0x08
    u8 unk_09[0x3];
    u8 extra_version;        // +0x0c
    u8 unk_0d[0xd];
    u8 layout_version[2];    // +0x1a
    Data texels;             // +0x1c
    Data extra;              // +0x24
    Data gpu_texels;         // +0x2c: in the GPU's layout
};
static_assert(NN_OFFSETOF(TileContent, texels) == 0x1c);
static_assert(NN_OFFSETOF(TileContent, gpu_texels) == 0x2c);

enum class StreamLoadResult : u32 {
    Loaded = 1,
    Blank = 3,     // there was no data
    Present = 4,
    NoMemory = 5,
    Refused = 9,   // by its loader
};

// Memory for a texture: where the texture itself and its two memories are, and the heaps they are from
struct StreamAllocation {
    StreamHeaps* heaps;       // +0x00
    StreamTexture* texture;   // +0x08
    StreamHeaps* cpu_heaps;   // +0x10
    void* cpu_memory;         // +0x18
    StreamHeaps* gpu_heaps;   // +0x20
    void* gpu_memory;         // +0x28
};
static_assert(sizeof(StreamAllocation) == 0x30);

// A read file
struct StreamFile;
class GUEST_CLASS() StreamFileOwner {
public:
    GUEST_VIRTUAL(0x0) void Release(StreamFile* file);

private:
    const void* m_pVirtuals;
};

struct StreamFile {
    const u8* data;           // +0x00
    u64 size;                 // +0x08
    StreamFileOwner* owner;   // +0x10
    u64 unk_18;
};

struct StreamFileRequest {
    void* editor;      // +0x00: the system's
    const char* path;  // +0x08
    u32 name_hash;     // +0x10
    bool no_variant;   // +0x14
};
static_assert(NN_OFFSETOF(StreamFileRequest, no_variant) == 0x14);

// Reads files
class GUEST_CLASS() StreamFileDevice {
public:
    // 1 and 3 are good
    GUEST_VIRTUAL(0x10) u32 Read(StreamFile* out, const StreamFileRequest& request);

private:
    const void* m_pVirtuals;
    StreamFileOwner m_Owner;   // +0x08: of the files it read into the stream manager's memory

};
/// The one of a stream manager that was given none
extern StreamFileDevice s_DefaultFileDevice;

// Loads the texture files of the tera resources and frees their memory.
struct StreamManager {
    using TextureLists = sead::OffsetList<StreamTexture>[0x100];
    /// Made ready: its heap, the memory files are unpacked in, the jobs and names, its thread, the
    /// present textures' queue, the owners' map and the compactions' movers and work areas
    GUEST_REPLACE() void Initialize(const StreamManagerArg& arg);
    /// The loads that were put off posted again; whether there were any
    GUEST_CALL() bool PostDelayedLoads();
    /// The heaps' compaction asked for, and its textures given back when it is done; whether there is room again
    GUEST_CALL() bool UpdateCompaction();

    sead::Heap* heap;                        // +0x00
    u64 reserved_08;
    sead::Heap* timing_heap;                 // +0x10
    sead::OffsetList<StreamHeaps> heaps;     // +0x18
    nn::os::MutexType drop_mutex;            // +0x30
    nn::os::MutexType mutex;                 // +0x50
    nn::os::MutexType heap_mutex;            // +0x70
    nn::os::MutexType priority_mutex;        // +0x90
    nn::os::MutexType resource_mutex;        // +0xb0
    sead::OffsetList<StreamTexture> present_textures[0x100];   // +0xd0: by the name hash's low byte
    sead::OffsetList<StreamTexture> textures[0x100];           // +0x18d0: the released ones, the same
    sead::OffsetList<StreamTexture> all_textures;   // +0x30d0: the released ones
    sead::OffsetList<StreamTexture> locked_textures;   // +0x30e8
    StreamQueue<StreamTexture> present_queue;   // +0x3100: the first one to go first
    StreamJob* free_jobs;                    // +0x3110
    StreamJob* job_storage;                  // +0x3118
    sead::OffsetList<StreamJob> loads;       // +0x3120: the waiting jobs
    StreamQueue<StreamJob> queue;            // +0x3138: the same
    sead::OffsetList<StreamJob> jobs_by_name[0x100];   // +0x3148
    sead::OffsetList<StreamJob> second_jobs;   // +0x4948: loads of a texture that is made
    sead::OffsetList<StreamJob> second_jobs_by_name[0x100];   // +0x4960
    StreamPriorityRing priority_changes;     // +0x6160
    nn::os::MutexType name_mutex;            // +0x6178
    StreamName* free_names;                  // +0x6198
    StreamName* name_storage;                // +0x61a0
    sead::OffsetList<StreamName> names[0x100];   // +0x61a8: by the hash's low byte
    const char* pooled_names;                // +0x79a8: equal names have equal addresses there
    const char* pooled_names_end;            // +0x79b0
    StreamJob* current_job;                  // +0x79b8
    u32 clock;                               // +0x79c0
    u32 job_clock;                           // +0x79c4: the clock at the last made job
    nn::os::MutexType unpack_mutex;          // +0x79c8
    agl::GPUMemBlockBase unpack_memory;      // +0x79e8: where files are unpacked
    u32 unpack_size;                         // +0x7a28
    u8 unk_7a2c[0x4];
    u8 layout_version[2];                    // +0x7a30: the files' GPU texels must have the same
    u8 reserved_7a32[0x6];
    sead::Heap* sharc_heap;                  // +0x7a38: "resource sharc deploy work"
    u8* unpack_workspace;                    // +0x7a40
    u32 failed_allocations;                  // +0x7a48: since a texture was retired
    u8 unk_7a4c[0x4];
    u64 asked_cpu;                           // +0x7a50: the memory asked for so far, with the alignments
    u64 asked_gpu;                           // +0x7a58
    u32 reserved_7a60[2];
    s64 made_tick;                           // +0x7a68: the tick of its constructor
    sead::ThreadCall thread_call;            // +0x7a70: the thread's work (its constructor sets it)
    sead::Thread* thread;                    // +0x7a90: runs the jobs and the compactions
    u32 signaled_jobs;                       // +0x7a98
    u32 unk_7a9c;
    Scene* scenes[0x10];                     // +0x7aa0
    struct LayoutMiss {
        u32 descriptor_version;              // the scene's
        u32 slots;                           // +0x4: the resource slots whose files have another layout version
    };
    LayoutMiss layout_misses[0x10];          // +0x7b20
    StreamFileDevice* file_device;           // +0x7ba0: null: the default one
    sead::TreeMap<StreamOwnerType, StreamListener*> owner_listeners;   // +0x7ba8: what a type of owner is told with
    agl::HeapMover* compaction_cpu;          // +0x7bc8: null: none compacts
    agl::HeapMover* compaction_gpu;          // +0x7bd0
    u8* move_work_cpu;                       // +0x7bd8: the CPU heaps' compactions copy through it
    nn::gfx::MemoryPool move_work_pool;      // +0x7be0: nn::gfx's view of the block's pool
    agl::GPUMemBlockBase move_work_block;    // +0x7d00: the GPU heaps' work area
    u8 move_work_pool_place[0x120];          // +0x7d40: the block's pool
    u32 move_work_size;                      // +0x7e60: of each area
    u32 reserved_7e64;
    u8* move_work_gpu;                       // +0x7e68
    u32 compaction_state;                    // +0x7e70: 0: none, 2: asked for by the update, 1: the thread's
    u32 reserved_7e74;
    StreamMoveOrder move_order;              // +0x7e78: the movers'
    u8 reserved_7e98[0x20];
    // With less of the heaps free than the share, the update destroys released textures, not with this many or more
    s32 release_max_textures;                // +0x7eb8
    f32 release_free_share;                  // +0x7ebc
    u64 free_cpu;                            // +0x7ec0: the free memory at the last allocation
    u64 free_gpu;                            // +0x7ec8
    u64 range_cpu;                           // +0x7ed0: the heaps' ranges, summed when a group goes
    u64 range_gpu;                           // +0x7ed8
    u8 request_listeners[6][0x20];           // +0x7ee0: StreamListeners
    u8 terrain_listener[0x20];               // +0x7fa0: a StreamListener: owner_listeners' of the terrain
    u16 serial;                              // +0x7fc0
    u8 reserved_7fc2;
    StreamManagerFlag flags;                 // +0x7fc3
    u32 reserved_7fc4;
    StreamHeapsTiming* timing;               // +0x7fc8

    StreamListener* GetRequestListener(u32 i) { return reinterpret_cast<StreamListener*>(request_listeners[i]); }

    bool HasLoadsOf(const Scene& scene);
    // Forgets the layout misses of a scene
    bool ResetLayoutMisses(const Scene& scene);
    // Whether it loads the textures of a scene
    bool HasScene(const Scene& scene) { return nn::os::AtomicRef<Scene*>(scenes[scene.id & 0xfu]).load() == &scene; }
    StreamTexture* FindTexture(TextureLists& lists, const char* name, u32 hash) const;
    // Frees the memory at an address; false when it is not in a heap of textures
    bool FreeMemory(u64 address);

    // The terrain's requests
    void MakeRequest(StreamRequest* out, PathBuffer& name, PathBuffer& file, Scene& scene, Node& node,
                     const Descriptor& desc, u32 priority);
    bool ReleaseTexture(Scene& scene, Node& node, const u8& descriptorId, bool notify);
    StreamResult CancelLoad(Scene& scene, Node& node, const u8& descriptorId);
    StreamResult PostLoad(Scene& scene, Node& node, const u8& descriptorId, u32 priority, bool notify);
    // Loads at once
    u32 Load(Scene& scene, Node& node, const u8& descriptorId, u32 priority, bool notify);

    // The loader of all textures
    StreamPost Cancel(const StreamDrop& drop);
    StreamPost Post(const StreamRequest& request, bool limited);
    void Drop(const StreamDrop& drop);
    GUEST_REPLACE() void DestroyTexture(StreamTexture* texture);
    // Loads a job's texture now (a StreamLoadResult or the file device's)
    GUEST_REPLACE() u32 LoadTexture(StreamJobInfo& info);
    // The largest free part of the CPU's and of the GPU's memory, over all heaps
    void GetLargestFree(u64* cpu, u64* gpu);
    // Memory for a texture; the oldest released textures go when there is too little. heaps is null without.
    StreamAllocation Allocate(u64 textureSize, u32 cpuSize, s32 cpuAlign, u32 gpuSize, s32 gpuAlign);
    // Takes a texture out of use: it is in the released ones then
    void RetireTexture(StreamTexture* texture, StreamNoticeFlag noticeFlags);

    // Loads a terrain texture from its file (of the path, which is not read); false when its node is gone or the file is bad
    GUEST_REPLACE() bool LoadTile(StreamLoad& load, const char* const& path, const u8* file);

    // A group of heaps taken away: after the drop lock (polled), the timing of the group closed, a
    // compaction of its heaps finished, its textures dropped and destroyed, the group unlinked, its heaps and memory
    // ended and the object freed; then the sums of the heaps' use made again and the shown scenes' resources marked
    GUEST_REPLACE() bool RemoveHeaps(StreamHeaps* group);
    // The compactions running finished (the engine's)
    GUEST_CALL() void DrainCompaction();
    // The jobs and present textures of a group retired (the engine's)
    GUEST_CALL() void DropTexturesOf(StreamHeaps* group);
    // The released textures in a group's heaps destroyed (all with a null group), told first with isNotify
    GUEST_CALL() void DestroyReleased(StreamHeaps* group, bool isNotify);

    // The shared names
    const char* AcquireName(const char* text, u32 hash);
    void ReleaseName(const char* text, u32 hash);

    // The jobs (the mutex held)
    void MakeInfo(StreamJobInfo* out, const StreamRequest& request);
    void MakeInfo(StreamJobInfo* out, const StreamDrop& drop);
    StreamJob* AllocJob();
    void FreeJob(StreamJob* job);
    StreamResult QueueJob(StreamJob* job);
    void RemoveJob(StreamJob* job);
    void RebuildQueue();
    // Takes a waiting job for the same texture away; the new one gets the lower priority of the two
    void TakeWaitingJob(StreamJobInfo* info, bool anyKind);

private:
    // Initialize's: the jobs, the priorities' changes and the names; the thread; the compactions
    void AllocateJobs(const StreamManagerArg& arg);
    void StartThread(const StreamManagerArg& arg);
    void InitCompaction(const StreamManagerArg& arg);

    StreamJob* FindJob(const StreamJobInfo& info);
    void ReleaseNames(const StreamJobInfo& info);
    StreamPost FinishPost(StreamJob* job, StreamResult queued);
    StreamAllocation AllocateFor(const StreamJobInfo& info);
    void FreeAllocation(StreamAllocation* allocation);
    StreamTexture* MakeTexture(const StreamAllocation& allocation, const StreamJobInfo& info);
    u32 FillTexture(StreamJobInfo& info, StreamAllocation* allocation, const StreamFile& file, u32 status,
                    StreamTexture** out);
    StreamTexture* ReuseTexture(const StreamJobInfo& info);
    void AddPresent(StreamJobInfo& info, StreamTexture* texture, bool isNew);
    void TellLoaded(StreamJobInfo& info, bool isChanged);
    void TellPosted(StreamJobInfo& info);
    bool TellDropped(StreamJobInfo& info);
    const TileContent* Unpack(const TileFile& file);
    void RetireByName(const StreamJobInfo& info);
    void MakeDrop(StreamDrop* out, const char* name, Scene& scene, Node& node, const Descriptor& desc);
};
static_assert(NN_OFFSETOF(StreamManager, heaps) == 0x18);
static_assert(NN_OFFSETOF(StreamManager, mutex) == 0x50);
static_assert(NN_OFFSETOF(StreamManager, resource_mutex) == 0xb0);
static_assert(NN_OFFSETOF(StreamManager, textures) == 0x18d0);
static_assert(NN_OFFSETOF(StreamManager, locked_textures) == 0x30e8);
static_assert(NN_OFFSETOF(StreamManager, free_jobs) == 0x3110);
static_assert(NN_OFFSETOF(StreamManager, loads) == 0x3120);
static_assert(NN_OFFSETOF(StreamManager, jobs_by_name) == 0x3148);
static_assert(NN_OFFSETOF(StreamManager, name_mutex) == 0x6178);
static_assert(NN_OFFSETOF(StreamManager, names) == 0x61a8);
static_assert(NN_OFFSETOF(StreamManager, clock) == 0x79c0);
static_assert(NN_OFFSETOF(StreamManager, unpack_workspace) == 0x7a40);
static_assert(NN_OFFSETOF(StreamManager, priority_mutex) == 0x90);
static_assert(NN_OFFSETOF(StreamManager, priority_changes) == 0x6160);
static_assert(NN_OFFSETOF(StreamManager, sharc_heap) == 0x7a38);
static_assert(NN_OFFSETOF(StreamManager, thread_call) == 0x7a70);
static_assert(NN_OFFSETOF(StreamManager, thread) == 0x7a90);
static_assert(NN_OFFSETOF(StreamManager, owner_listeners) == 0x7ba8);
static_assert(NN_OFFSETOF(StreamManager, move_work_pool) == 0x7be0);
static_assert(NN_OFFSETOF(StreamManager, move_work_block) == 0x7d00);
static_assert(NN_OFFSETOF(StreamManager, move_work_gpu) == 0x7e68);
static_assert(NN_OFFSETOF(StreamManager, move_order) == 0x7e78);
static_assert(NN_OFFSETOF(StreamManager, release_max_textures) == 0x7eb8);
static_assert(NN_OFFSETOF(StreamManager, terrain_listener) == 0x7fa0);
static_assert(NN_OFFSETOF(StreamManager, flags) == 0x7fc3);
static_assert(NN_OFFSETOF(StreamManager, scenes) == 0x7aa0);
static_assert(NN_OFFSETOF(StreamManager, pooled_names) == 0x79a8);
static_assert(NN_OFFSETOF(StreamManager, request_listeners) == 0x7ee0);
static_assert(NN_OFFSETOF(StreamManager, serial) == 0x7fc0);
static_assert(NN_OFFSETOF(StreamManager, compaction_cpu) == 0x7bc8);
static_assert(NN_OFFSETOF(StreamManager, range_gpu) == 0x7ed8);
static_assert(NN_OFFSETOF(StreamManager, timing) == 0x7fc8);

/// System::flags
enum class SystemFlag : u32 {
    None = 0,
    Polishing = 1u << 0,   // the terrain is being edited (a normal map that is not compressed keeps its first level only)
    KeepBlank = 1u << 1,   // textures whose file is bad are kept, with zeros
    Runs = 1u << 2,
    TimeStands = 1u << 4,      // System::time does not run
    Unk5 = 1u << 5,
    LayersDrawn = 1u << 10,    // the layer renderer's Draw
    CountsFrames = 1u << 15,   // System::cascade_time counts the frames
    Draw = 3u << 2,   // both bits: the patches are selected
    UpdateViews = 3u << 5,   // both bits: the views are updated every frame
    FilesRenamed = 1u << 28,   // a scene's descriptors name other files: all that is loaded goes at the next step
};
NN_UTIL_ENUM_FLAGS(SystemFlag)

/// Two buffers in GPU memory that are given back some frames after they were last needed (System +0x918; what they hold is unknown: the
/// game asks for them nowhere)
struct DelayedBuffers {
    struct Buffer {
        agl::GPUMemBlockBase block;     // +0x00
        u64 fields40[5];                // +0x40
        s32 item_count;                 // +0x68
        void* items;                    // +0x70: on a heap
        u64 fields78[2];                // +0x78
        u8 reserved_88[0x2f0 - 0x88];

        /// Its memory and its items given back
        void Release();
    };
    Buffer buffers[2];                  // +0x000
    u8 reserved_5e0[0x871 - 0x5e0];
    u8 frames_left;                     // +0x871: 0: not asked for
    u8 reserved_872[6];
};
static_assert(NN_OFFSETOF(DelayedBuffers::Buffer, item_count) == 0x68);
static_assert(sizeof(DelayedBuffers::Buffer) == 0x2f0);
static_assert(NN_OFFSETOF(DelayedBuffers, frames_left) == 0x871);
static_assert(sizeof(DelayedBuffers) == 0x878);

// The engine's graphics system (a singleton).
struct System {
    u8 unk_000[0x20];
    sead::Heap* temp_heap;          // +0x020
    u8 unk_028[0x40];
    GraphicsConfig* graphics;       // +0x068: the terrain's graphics (its shown scenes)
    u8 unk_070[0x8];
    const DrawResources* resources; // +0x078: the patches' meshes and the programs
    StreamManager* streams;         // +0x080
    u8 unk_088[0x90 - 0x88];
    u8 busy;                        // +0x090: the terrain does not draw
    // A scene's levels' modes (tera::Scene::Init): a level below the third count is 3, below the second 2, below the
    // first 1, else 0
    u8 level_count_1;               // +0x091
    u8 level_count_2;               // +0x092
    u8 level_count_3;               // +0x093
    f32 material_default;           // +0x094: a scene's materials' +4 and +8 until the file names them
    u8 unk_098[0xa0 - 0x98];
    f32 unk_0a0;                    // +0x0a0: (these are for the view blocks)
    u8 unk_0a4[0x4];
    f32 unk_0a8;                    // +0x0a8: the view block's member 8, x
    f32 unk_0ac;                    // +0x0ac: its y
    f32 unk_0b0;                    // +0x0b0: twice it: the view block's member 6, y
    f32 unk_0b4;                    // +0x0b4: how fast the phase runs
    f32 unk_0b8;                    // +0x0b8: half of it: its x
    f32 unk_0bc;                    // +0x0bc: twice it: its z
    u8 unk_0c0[0x1c0 - 0xc0];
    u32 target_set_count;           // +0x1c0
    u8 reserved1c4[0x4];
    TargetSet* target_sets;         // +0x1c8: one for each core
    void* editor;                   // +0x1d0: into the file requests
    u8 unk_1d8[0x200 - 0x1d8];
    u32 draw_off;                   // +0x200: no patches are selected
    u8 unk_204[0x438 - 0x204];
    u8 scene_listener[0x8];         // +0x438: a SceneListener
    u8 unk_440[0x4d0 - 0x440];
    InlineString<char, 0x100> cache_root;  // +0x4d0: the folder of the cache
    u8 unk_5e0[0x918 - 0x5e0];
    DelayedBuffers* delayed_buffers;   // +0x918
    f64 cascade_time;                    // +0x920: the cascade blocks' time
    f64 time;                       // +0x928
    u8 unk_930[0xa40 - 0x930];
    const DrawOverride* draw_override;   // +0xa40
    nn::os::MutexType mutex_a48;    // +0xa48
    nn::os::MutexType mutex_a68;    // +0xa68
    u8 unk_a88[0xaa8 - 0xa88];
    SystemFlag flags;                      // +0xaa8

    // True when a texture's file exists
    bool HasFile(const Scene& scene, const Node& node, const Descriptor& desc) const;
    // The engine's (f_8348b090 with the system's device, not ported)
    static void FindFile(void* device, bool* exists, const char* path);

    SceneListener& GetSceneListener() { return *reinterpret_cast<SceneListener*>(scene_listener); }

    bool IsTerrainDrawn() const;
    /// Each frame: the time by the step (unless isStopped, or in a world that waits for its freeze: DEVIATION(world-freeze)), the
    /// loads put off, the textures that go, and the shown scenes
    GUEST_REPLACE() void Step(bool isStopped, f32 step);
    /// Every scene's textures given back, for the files' new names
    GUEST_CALL() void UnloadAll();
    /// The worker's targets end: the holder's target popped, the textures drawn into waited for, the stand-ins
    /// compressed into their textures and given back, the slots emptied
    GUEST_REPLACE() void EndTargets(agl::DrawHolder& holder);
    /// The worker's slot shows the texture's layer and level (flags 1: the targets begun; 2: kept apart)
    GUEST_CALL() void SetTarget(agl::DrawHolder& holder, const agl::TextureData* pTexture, u32 level, u32 layer,
                                                u32 slot, u32 flags);

    static System& GetInstance();
};

/// The graphics system (the engine's)
extern System* const s_pSystem;
static_assert(NN_OFFSETOF(System, temp_heap) == 0x20);
static_assert(NN_OFFSETOF(System, cache_root) == 0x4d0);
static_assert(NN_OFFSETOF(System, graphics) == 0x68);
static_assert(NN_OFFSETOF(System, busy) == 0x90);
static_assert(NN_OFFSETOF(System, target_set_count) == 0x1c0);
static_assert(NN_OFFSETOF(System, target_sets) == 0x1c8);
static_assert(NN_OFFSETOF(System, mutex_a48) == 0xa48);
static_assert(NN_OFFSETOF(System, mutex_a68) == 0xa68);
static_assert(NN_OFFSETOF(System, resources) == 0x78);
static_assert(NN_OFFSETOF(System, streams) == 0x80);
static_assert(NN_OFFSETOF(System, unk_0a8) == 0xa8);
static_assert(NN_OFFSETOF(System, level_count_1) == 0x91);
static_assert(NN_OFFSETOF(System, material_default) == 0x94);
static_assert(NN_OFFSETOF(System, draw_off) == 0x200);
static_assert(NN_OFFSETOF(System, draw_override) == 0xa40);
static_assert(NN_OFFSETOF(System, flags) == 0xaa8);
static_assert(NN_OFFSETOF(System, delayed_buffers) == 0x918);
static_assert(NN_OFFSETOF(System, time) == 0x928);
static_assert(NN_OFFSETOF(System, scene_listener) == 0x438);

}  // namespace tera
