#pragma once

#include "nn/os/os_Mutex.h"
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

// A file load of the stream manager.
struct StreamLoad {
    static constexpr u32 kOwnerTera = 0x54657261;  // "Tera"

    u8 unk_00[0x38];
    u32 owner_type;             // +0x38
    u8 unk_3c[0xa0 - 0x3c];
    const Scene* scene;         // +0xa0
};
static_assert(NN_OFFSETOF(StreamLoad, owner_type) == 0x38);
static_assert(NN_OFFSETOF(StreamLoad, scene) == 0xa0);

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

// A listener of the stream manager (one per event).
struct StreamListener {
    u8 unk_00[0x20];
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
struct StreamMemory {
    void* memory;      // +0x00
    u64 block;         // +0x08: the heap's block (bits 0..2: flags)
    u32 unk_10;
    s32 size;          // +0x14
};
static_assert(sizeof(StreamMemory) == 0x18);

// What a texture's owner is told
struct StreamNotice {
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

// A texture of the stream manager; its data lie behind it.
struct StreamTexture {
    static constexpr u8 Flag_Shared = 1u << 3;
    static constexpr usize kDataOffset = 0x138;

    u8 unk_000[0x4];
    u32 name_hash;             // +0x004
    const char* name;          // +0x008
    u8 unk_010[0x4];
    u8 flags;                  // +0x014
    u8 unk_015[0x30 - 0x15];
    StreamMemory cpu;          // +0x030
    StreamMemory gpu;          // +0x048
    u8 unk_060[0x4];
    u16 data_align;            // +0x064
    u16 data_size;             // +0x066
    u8 unk_068[0xa0 - 0x68];
    const void* scene;         // +0x0a0
    u8 unk_0a8[0xd0 - 0xa8];
    StreamOwner* owner;        // +0x0d0
    u8 texture[0x60];          // +0x0d8

    void NotifyRelease();
};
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
    u8 unk_008[0x1ed8 - 0x8];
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

// Loads the texture files of the tera resources and frees their memory.
struct StreamManager {
    u8 unk_00[0x18];
    sead::OffsetList<StreamHeaps> heaps;     // +0x18
    nn::os::MutexType drop_mutex;            // +0x30
    nn::os::MutexType mutex;                 // +0x50
    nn::os::MutexType heap_mutex;            // +0x70
    u8 unk_90[0xb0 - 0x90];
    nn::os::MutexType resource_mutex;        // +0xb0
    u8 unk_d0[0x18d0 - 0xd0];
    sead::OffsetList<StreamTexture> textures[0x100];  // +0x18d0: by the name hash's low byte
    u8 unk_30d0[0x3120 - 0x30d0];
    sead::OffsetList<StreamLoad> loads;      // +0x3120
    u8 unk_3138[0x79a8 - 0x3138];
    const char* pooled_names;                // +0x79a8: equal names have equal addresses there
    const char* pooled_names_end;            // +0x79b0
    u8 unk_79b8[0x7ee0 - 0x79b8];
    StreamListener request_listeners[6];     // +0x7ee0
    u8 unk_7fa0[0x20];
    u16 serial;                              // +0x7fc0

    bool HasLoadsOf(const Scene& scene);
    StreamTexture* FindTexture(sead::OffsetList<StreamTexture> (&lists)[0x100], const char* name, u32 hash) const;
    // Frees the memory at an address; false when it is not in a heap of textures
    bool FreeMemory(u64 address);

    // The terrain's requests
    void MakeRequest(StreamRequest* out, PathBuffer& name, PathBuffer& file, Scene& scene, Node& node,
                     const Descriptor& desc, u32 priority);
    bool ReleaseTexture(Scene& scene, Node& node, const u8& descriptorId, bool notify);
    StreamResult CancelLoad(Scene& scene, Node& node, const u8& descriptorId);
    StreamResult PostLoad(Scene& scene, Node& node, const u8& descriptorId, u32 priority, bool notify);
    // The engine's (f_83ac75e0, not ported): loads at once
    StreamResult Load(Scene& scene, Node& node, const u8& descriptorId, u32 priority, bool notify);

    // The engine's loader of all textures (not ported): f_807db1e0, f_83ac7130, f_83ac7d40 and f_83ac8550
    StreamResult Cancel(const StreamDrop& drop);
    StreamResult Post(const StreamRequest& request, bool limited);
    void Drop(const StreamDrop& drop);
    void DestroyTexture(StreamTexture* texture);

private:
    void MakeDrop(StreamDrop* out, const char* name, Scene& scene, Node& node, const Descriptor& desc);
};
static_assert(NN_OFFSETOF(StreamManager, heaps) == 0x18);
static_assert(NN_OFFSETOF(StreamManager, mutex) == 0x50);
static_assert(NN_OFFSETOF(StreamManager, resource_mutex) == 0xb0);
static_assert(NN_OFFSETOF(StreamManager, textures) == 0x18d0);
static_assert(NN_OFFSETOF(StreamManager, loads) == 0x3120);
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
