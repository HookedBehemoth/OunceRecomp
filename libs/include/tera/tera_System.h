#pragma once

#include "nn/os/os_Mutex.h"
#include "nn/os/os_ReaderWriterLock.h"
#include "nn/types.h"
#include "sead/sead_OffsetList.h"
#include "tera/tera_Node.h"

namespace tera {

class SceneListener;
struct GridMesh;
struct LodMesh;

// The grid meshes of one resolution along a patch's seams.
struct SeamMeshes {
    LodMesh* x;
    LodMesh* z;
};
static_assert(sizeof(SeamMeshes) == 0x10);

// The meshes the terrain draws its patches with, by resolution.
struct PatchMeshes {
    u8 unk_00[0x38];
    LodMesh* patches[6];        // +0x38: of 2, 4, 8, 16, 32 and 64 cells
    u8 unk_68[0x8];
    SeamMeshes half_seams;      // +0x70: of 2 cells
    u8 unk_80[0x120 - 0x80];
    SeamMeshes seams[5];        // +0x120: of 4 cells and up
};
static_assert(NN_OFFSETOF(PatchMeshes, patches) == 0x38);
static_assert(NN_OFFSETOF(PatchMeshes, half_seams) == 0x70);
static_assert(NN_OFFSETOF(PatchMeshes, seams) == 0x120);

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
class StreamListener {
public:
    virtual bool Notify(const StreamNotice& notice) = 0;
};

// Asks for a texture file.
struct StreamRequest {
    const char* name;             // +0x00: names the texture: the scene, its folder and the file
    const char* file;             // +0x08: "" without one
    u32 owner_type;               // +0x10
    u32 priority;                 // +0x14
    u8 unk_18;                    // +0x18: 1
    u8 unk_19;                    // +0x19: 1
    u8 unk_1a;                    // +0x1a: 1
    u8 no_variant;                // +0x1b
    u32 cpu_size;                 // +0x1c
    u32 gpu_size;                 // +0x20
    u32 file_request[2];          // +0x24: the descriptor's
    u32 unk_2c;
    u32 unk_30;                   // +0x30: 8
    u64 unk_38;                   // +0x38: the size of the resource's data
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
    u8 unk_0c;                  // +0x0c: 1
    u8 unk_0d;                  // +0x0d: 1
    TerrainTextureKey key;      // +0x10
    StreamListener* listener;   // +0x50
};
static_assert(NN_OFFSETOF(StreamDrop, key) == 0x10);
static_assert(NN_OFFSETOF(StreamDrop, listener) == 0x50);

// The memory of a texture of the stream manager
class StreamHeap;
struct StreamHeapBlock;

// The engine's (f_807999d0, f_807998c0; not ported): whether a block's memory may not be moved
void SetBlockLocked(StreamHeapBlock* block, void* memory, bool isLocked);
bool IsBlockLocked(StreamHeapBlock* block, void* memory);

struct StreamMemory {
    static constexpr u64 Block_Locked = 1u << 0;
    static constexpr u64 Block_FlagMask = 7;

    StreamHeapBlock* GetBlock() const { return reinterpret_cast<StreamHeapBlock*>(block & ~Block_FlagMask); }
    void Lock();
    void Unlock();
    void UnlockIfLocked();
    void Free(StreamHeap& heap);

    void* memory;      // +0x00
    u64 block;         // +0x08: the heap's block (bits 0..2: flags)
    u32 unk_10;
    s32 size;          // +0x14
};
static_assert(sizeof(StreamMemory) == 0x18);

// What a texture's owner is told
struct StreamNotice {
    static constexpr u32 Flag_LoadedNow = 1u << 0;   // (the two flags of a running job)
    static constexpr u32 Flag_Running = 1u << 1;
    static constexpr u32 Flag_Changed = 1u << 2;
    static constexpr u32 Flag_Moving = 1u << 3;
    static constexpr u32 Flag_Unk4 = 1u << 4;
    static constexpr u32 Flag_Shared = 1u << 5;

    const char* name;         // +0x00
    u32 flags;                // +0x08
    const void* texture;      // +0x10
    const void* data;         // +0x18
    u64 data_size;            // +0x20
    void* cpu_memory;         // +0x28
    s64 cpu_size;             // +0x30
    const void* scene;        // +0x38
    s64 gpu_size;             // +0x40
};
static_assert(NN_OFFSETOF(StreamNotice, gpu_size) == 0x40);

class StreamOwner {
public:
    virtual s32 Notify(const StreamNotice& notice, s32 event) = 0;
};

struct StreamHeaps;

// A texture of the stream manager; its data lie behind it.
struct StreamTexture {
    static constexpr u8 Flag_Shared = 1u << 3;
    static constexpr u8 State_Unk0 = 1u << 0;
    static constexpr u8 State_Moving = 1u << 1;      // its memory is being moved
    static constexpr u8 State_Present = 1u << 2;     // in the list of the present ones
    static constexpr u8 State_Released = 1u << 3;    // in the list of the released ones
    static constexpr u8 State_Kept = 1u << 4;
    static constexpr u8 Told_Unk0 = 1u << 0;         // (into the notice of a running job)
    static constexpr u8 Told_Unk1 = 1u << 1;
    static constexpr u8 Told_Loaded = 1u << 2;       // the events its listeners were told of
    static constexpr u8 Told_Posted = 1u << 3;
    static constexpr u8 Told_Dropped = 1u << 4;
    static constexpr u8 Told_Retired = 1u << 5;
    static constexpr u8 Told_Unk6 = 1u << 6;
    static constexpr usize kDataOffset = 0x138;

    u8 unk_000[0x4];
    u32 name_hash;             // +0x004
    const char* name;          // +0x008
    u32 retire_order;          // +0x010: low first
    u8 flags;                  // +0x014
    u8 state;                  // +0x015
    u8 told;                   // +0x016
    u8 unk_017;
    StreamHeaps* heaps;        // +0x018: of the texture itself, of its memory
    StreamHeaps* cpu_heaps;    // +0x020
    StreamHeaps* gpu_heaps;    // +0x028
    StreamMemory cpu;          // +0x030
    StreamMemory gpu;          // +0x048
    u8 unk_060[0x4];
    u16 data_align;            // +0x064
    u16 data_size;             // +0x066
    u8 unk_068[0x88 - 0x68];
    sead::ListNode locked_node;   // +0x088: in the manager's locked textures
    const char* file;          // +0x098
    const void* scene;         // +0x0a0
    StreamListener* listeners[5];   // +0x0a8: the request's
    StreamOwner* owner;        // +0x0d0
    u8 texture[0x60];          // +0x0d8

    bool IsLocked() const { return locked_node.isLinked(); }
    // Which of two textures goes first
    bool IsBefore(const StreamTexture& other) const;
    StreamNotice MakeNotice(u32 flags) const;
    void NotifyRelease();
};
static_assert(NN_OFFSETOF(StreamTexture, told) == 0x16);
static_assert(NN_OFFSETOF(StreamTexture, locked_node) == 0x88);
static_assert(NN_OFFSETOF(StreamTexture, listeners) == 0xa8);
static_assert(NN_OFFSETOF(StreamTexture, cpu) == 0x30);
static_assert(NN_OFFSETOF(StreamTexture, gpu) == 0x48);
static_assert(NN_OFFSETOF(StreamTexture, data_align) == 0x64);
static_assert(NN_OFFSETOF(StreamTexture, scene) == 0xa0);
static_assert(NN_OFFSETOF(StreamTexture, owner) == 0xd0);
static_assert(NN_OFFSETOF(StreamTexture, texture) == 0xd8);
static_assert(sizeof(StreamTexture) == StreamTexture::kDataOffset);

// A heap that textures live in (the engine's own; slots 8, 9 and 20 are used here).
class StreamHeap {
public:
    virtual void unk_00() = 0;
    virtual void unk_08() = 0;
    virtual void unk_10() = 0;
    virtual void unk_18() = 0;
    virtual void unk_20() = 0;
    virtual void unk_28() = 0;
    virtual void unk_30() = 0;
    virtual void unk_38() = 0;
    virtual void FreeBlock(u64 address) = 0;   // +0x40
    virtual void Free(u64 address) = 0;        // +0x48
    virtual void unk_50() = 0;
    virtual void unk_58() = 0;
    virtual void unk_60() = 0;
    virtual void unk_68() = 0;
    virtual void unk_70() = 0;
    virtual void unk_78() = 0;
    virtual void unk_80() = 0;
    virtual void unk_88() = 0;
    virtual void unk_90() = 0;
    virtual void unk_98() = 0;
    virtual bool Contains(u64 address) = 0;    // +0xa0

    struct Block {
        u8 unk_00[0x18];
        u64 address;   // +0x18
    };
    nn::os::ReaderWriterLockType lock;   // +0x08
    u8 unk_038[0x1ed8 - 0x38];
    const Block* first;   // +0x1ed8 (a frame heap: the addresses themselves)
    const Block* last;    // +0x1ee0

    bool HasBlockAt(u64 address) const { return first->address <= address && address < last->address; }
    bool HasAddress(u64 address) const {
        return reinterpret_cast<u64>(first) <= address && address < reinterpret_cast<u64>(last);
    }
};
static_assert(NN_OFFSETOF(StreamHeap, first) == 0x1ed8);

// The heaps of one group of textures
struct StreamHeaps {
    u8 unk_000[0x298];
    StreamHeap* whole;    // +0x298: holds the three
    StreamHeap* frame;    // +0x2a0
    StreamHeap* cpu;      // +0x2a8
    StreamHeap* gpu;      // +0x2b0
};
static_assert(NN_OFFSETOF(StreamHeaps, whole) == 0x298);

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

// What a job of the stream manager does
struct StreamJobInfo {
    static constexpr u32 kOwnerTera = 0x54657261;   // "Tera"

    static constexpr u16 Flag_Drop = 1u << 0;          // it drops a texture (else it loads one)
    static constexpr u16 Flag_ReplaceSame = 1u << 1;   // a waiting job of the same kind is taken away
    static constexpr u16 Flag_ReplaceOther = 1u << 2;
    static constexpr u16 Flag_Unk3 = 1u << 3;
    static constexpr u16 Flag_Waiting = 1u << 5;
    static constexpr u16 Flag_LoadedNow = 1u << 6;
    static constexpr u16 Flag_Running = 1u << 7;
    static constexpr u16 Flag_NoVariant = 1u << 8;
    static constexpr u16 kMadeFlagsClear = 0x1ff;      // the flags that making a job sets anew

    u16 flags = Flag_NoVariant;           // +0x00
    u32 name_hash = 0xffffffff;           // +0x04
    const char* name = nullptr;           // +0x08
    const char* file = nullptr;           // +0x10
    u32 owner_type = 0;                   // +0x18
    u32 priority = 0;                     // +0x1c: high first
    u32 unk_20 = 0;
    u16 unk_24 = 0;                       // +0x24: the request's unk_30
    u16 data_size = 0;                    // +0x26
    u32 cpu_size = 0;                     // +0x28
    u32 gpu_size = 0;                     // +0x2c
    u32 file_request[2] = {};             // +0x30
    u32 time = 0;                         // +0x38: when it was made
    u32 other_time = 0;                   // +0x3c
    const u32* now = nullptr;             // +0x40: the manager's clock
    StreamTexture* texture = nullptr;     // +0x48
    StreamListener* listeners[6] = {};    // +0x50
    TerrainTextureKey key;                // +0x80: (the owner's; terrain textures')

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

// Is told that there are jobs.
class StreamJobSignal {
public:
    virtual void unk_00() = 0;
    virtual void unk_08() = 0;
    virtual void Signal(u32 a, u32 b) = 0;   // +0x10
};

struct StreamPost {
    StreamResult result;
    StreamJob* job;   // the waiting one, null without
};

// A part of a memory block
struct StreamMemoryPool {
    u8 unk_00[0x18];
    u64 address;   // +0x18
};

struct StreamMemoryBlock {
    u8 unk_000[0x100];
    u8* cpu_address;                // +0x100
    u8 unk_108[0x8];
    const StreamMemoryPool* pool;   // +0x110
};
static_assert(NN_OFFSETOF(StreamMemoryBlock, pool) == 0x110);

// Where a texture's GPU memory is
struct StreamGpuMemory {
    struct Block {
        u8 unk_00[0x10];
        const StreamMemoryBlock* memory;   // +0x10
    };
    u64 offset;           // +0x00
    u32 unk_08;
    u32 unk_0c;
    u64 unk_10;
    const Block* block;   // +0x18

    u8* GetCpuAddress() const {
        if (block == nullptr || block->memory == nullptr || block->memory->cpu_address == nullptr) return nullptr;
        return block->memory->cpu_address + offset;
    }
};

// The load of a terrain texture's file: asked first for the memory it needs, then with that memory
struct TileLoad {
    u8 unk_00[0x10];
    const TerrainTextureKey* key;         // +0x10
    ResourceData* data;                   // +0x18
    u8 unk_20[0x8];
    u8* cpu_memory;                       // +0x28
    u8 unk_30[0x8];
    const StreamGpuMemory* gpu_memory;    // +0x38
    u8 unk_40[0x8];
    u32 align;                            // +0x48
    u32 size;                             // +0x4c: 0: the first call
    u32 gpu_request[2];                   // +0x50
    u8 failed;                            // +0x58
};
static_assert(NN_OFFSETOF(TileLoad, key) == 0x10);
static_assert(NN_OFFSETOF(TileLoad, gpu_memory) == 0x38);
static_assert(NN_OFFSETOF(TileLoad, align) == 0x48);
static_assert(NN_OFFSETOF(TileLoad, failed) == 0x58);

// A terrain texture's file ("TARB"), then its content (packed or not)
struct TileFile {
    char magic[4];       // +0x00
    u8 unk_04[0x6];
    u16 content_offset;  // +0x0a
    u8 unk_0c[0x4];
    u32 packed_size;     // +0x10: 0: not packed
};
static_assert(NN_OFFSETOF(TileFile, packed_size) == 0x10);

// The engine's (not ported): zstd (f_8010b380) and the end of f_80c17040, which makes the texture and copies the texels
// to the GPU
u64 DecompressFrames(void* workspace, void* out, u64 outSize, const void* in, u64 inSize);
void UploadTexels(const TileLoad& load, const Descriptor& desc, const u8* texels);

// Decodes a texture's texels; false for a format without a decoder
bool DecodeTexels(u8* out, const u8* file, const Descriptor& desc);

struct TileContent {
    // Data of the file: an offset from itself, 0 for none
    struct Data {
        s32 offset;
        u32 size;

        const u8* Get() const { return offset != 0 ? reinterpret_cast<const u8*>(this) + offset : nullptr; }
    };
    static constexpr u8 Flag_Encoded = 1u << 7;

    u8 unk_00[0x8];
    u8 flags;                // +0x08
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

// Loads the texture files of the tera resources and frees their memory.
struct StreamManager {
    using TextureLists = sead::OffsetList<StreamTexture>[0x100];
    u8 unk_00[0x18];
    sead::OffsetList<StreamHeaps> heaps;     // +0x18
    nn::os::MutexType drop_mutex;            // +0x30
    nn::os::MutexType mutex;                 // +0x50
    nn::os::MutexType heap_mutex;            // +0x70
    u8 unk_90[0xb0 - 0x90];
    nn::os::MutexType resource_mutex;        // +0xb0
    sead::OffsetList<StreamTexture> present_textures[0x100];   // +0xd0: by the name hash's low byte
    sead::OffsetList<StreamTexture> textures[0x100];           // +0x18d0: the released ones, the same
    sead::OffsetList<StreamTexture> all_textures;   // +0x30d0: the released ones
    sead::OffsetList<StreamTexture> locked_textures;   // +0x30e8
    StreamQueue<StreamTexture> present_queue;   // +0x3100: the first one to go first
    StreamJob* free_jobs;                    // +0x3110
    u8 unk_3118[0x8];
    sead::OffsetList<StreamJob> loads;       // +0x3120: the waiting jobs
    StreamQueue<StreamJob> queue;            // +0x3138: the same
    sead::OffsetList<StreamJob> jobs_by_name[0x100];   // +0x3148
    sead::OffsetList<StreamJob> second_jobs;   // +0x4948: loads of a texture that is made
    sead::OffsetList<StreamJob> second_jobs_by_name[0x100];   // +0x4960
    u8 unk_6160[0x18];
    nn::os::MutexType name_mutex;            // +0x6178
    StreamName* free_names;                  // +0x6198
    u8 unk_61a0[0x8];
    sead::OffsetList<StreamName> names[0x100];   // +0x61a8: by the hash's low byte
    const char* pooled_names;                // +0x79a8: equal names have equal addresses there
    const char* pooled_names_end;            // +0x79b0
    StreamJob* current_job;                  // +0x79b8
    u32 clock;                               // +0x79c0
    u32 job_clock;                           // +0x79c4: the clock at the last made job
    nn::os::MutexType unpack_mutex;          // +0x79c8
    u8 unk_79e8[0x8];
    u64 unpack_address;                      // +0x79f0: where files are unpacked
    const StreamMemoryBlock* unpack_block;   // +0x79f8
    u8 unk_7a00[0x28];
    u32 unpack_size;                         // +0x7a28
    u8 unk_7a2c[0x4];
    u8 layout_version[2];                    // +0x7a30: the files' GPU texels must have the same
    u8 unk_7a32[0xe];
    void* unpack_workspace;                  // +0x7a40
    u32 unk_7a48;                            // +0x7a48: cleared when a texture is retired
    u8 unk_7a4c[0x7a90 - 0x7a4c];
    StreamJobSignal* job_signal;             // +0x7a90
    u32 signaled_jobs;                       // +0x7a98
    u32 unk_7a9c;
    Scene* scenes[0x10];                     // +0x7aa0
    struct LayoutMiss {
        u32 unk_0;
        u32 slots;                           // +0x4: the resource slots whose files have another layout version
    };
    LayoutMiss layout_misses[0x10];          // +0x7b20
    u8 unk_7ba0[0x7ee0 - 0x7ba0];
    u8 request_listeners[6][0x20];           // +0x7ee0: StreamListeners
    u8 unk_7fa0[0x20];
    u16 serial;                              // +0x7fc0

    StreamListener* GetRequestListener(u32 i) { return reinterpret_cast<StreamListener*>(request_listeners[i]); }

    bool HasLoadsOf(const Scene& scene);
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
    void DestroyTexture(StreamTexture* texture);
    // The engine's (f_807dc980, not ported): loads a job's texture
    u32 LoadTexture(StreamJobInfo& info);
    // Takes a texture out of use: it is in the released ones then
    void RetireTexture(StreamTexture* texture, u32 noticeFlags);

    // Loads a terrain texture from its file; false when its node is gone or the file is bad
    bool LoadTile(TileLoad& load, const u8* file);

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
    StreamJob* FindJob(const StreamJobInfo& info);
    void ReleaseNames(const StreamJobInfo& info);
    StreamPost FinishPost(StreamJob* job, StreamResult queued);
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
static_assert(NN_OFFSETOF(StreamManager, job_signal) == 0x7a90);
static_assert(NN_OFFSETOF(StreamManager, scenes) == 0x7aa0);
static_assert(NN_OFFSETOF(StreamManager, pooled_names) == 0x79a8);
static_assert(NN_OFFSETOF(StreamManager, request_listeners) == 0x7ee0);
static_assert(NN_OFFSETOF(StreamManager, serial) == 0x7fc0);

// The engine's graphics system (a singleton).
struct System {
    static constexpr u32 Flag_Polishing = 1u << 0;  // the terrain is being edited
    static constexpr u32 Flag_Unk5 = 1u << 5;
    static constexpr u32 Flag_Draw = 3u << 2;       // both bits: the patches are selected
    static constexpr u32 Flag_UpdateViews = 3u << 5;  // both bits: the views are updated every frame

    u8 unk_000[0x78];
    PatchMeshes* patch_meshes;      // +0x078
    StreamManager* streams;         // +0x080
    u8 unk_088[0xa8 - 0x88];
    f32 unk_0a8;                    // +0x0a8: into the view blocks
    f32 unk_0ac;
    u8 unk_0b0[0x200 - 0xb0];
    u32 unk_200;                    // +0x200
    u8 unk_204[0x438 - 0x204];
    u8 scene_listener[0x8];         // +0x438: a SceneListener
    u8 unk_440[0xaa8 - 0x440];
    u32 flags;                      // +0xaa8

    SceneListener& GetSceneListener() { return *reinterpret_cast<SceneListener*>(scene_listener); }

    static System* s_pInstance;
};
static_assert(NN_OFFSETOF(System, patch_meshes) == 0x78);
static_assert(NN_OFFSETOF(System, streams) == 0x80);
static_assert(NN_OFFSETOF(System, unk_0a8) == 0xa8);
static_assert(NN_OFFSETOF(System, unk_200) == 0x200);
static_assert(NN_OFFSETOF(System, flags) == 0xaa8);
static_assert(NN_OFFSETOF(System, scene_listener) == 0x438);

}  // namespace tera
