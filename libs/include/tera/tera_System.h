#pragma once

#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "sead/sead_OffsetList.h"
#include "tera/tera_Node.h"

namespace tera {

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

// Loads the texture files of the tera resources and frees their memory.
struct StreamManager {
    u8 unk_00[0x50];
    nn::os::MutexType mutex;                 // +0x50
    u8 unk_70[0x3120 - 0x70];
    sead::OffsetList<StreamLoad> loads;      // +0x3120

    bool HasLoadsOf(const Scene& scene);

    // The engine's (not ported): lets go of a resource's texture (f_83ac8310), takes back a load that has not started
    // (f_80b2e5f0), loads at once (f_83ac75e0) and posts a load (f_80b61a40). The last three return the engine's
    // result codes (0: try again later).
    bool ReleaseTexture(Scene& scene, Node& node, const u8& descriptorId, bool notify);
    u32 CancelLoad(Scene& scene, Node& node, const u8& descriptorId);
    u32 Load(Scene& scene, Node& node, const u8& descriptorId, u32 priority, bool notify);
    u32 PostLoad(Scene& scene, Node& node, const u8& descriptorId, u32 priority, bool notify);
};
static_assert(NN_OFFSETOF(StreamManager, mutex) == 0x50);
static_assert(NN_OFFSETOF(StreamManager, loads) == 0x3120);

// The engine's graphics system (a singleton).
struct System {
    static constexpr u32 Flag_Polishing = 1u << 0;  // the terrain is being edited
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
    u8 unk_204[0xaa8 - 0x204];
    u32 flags;                      // +0xaa8

    static System* s_pInstance;
};
static_assert(NN_OFFSETOF(System, patch_meshes) == 0x78);
static_assert(NN_OFFSETOF(System, streams) == 0x80);
static_assert(NN_OFFSETOF(System, unk_0a8) == 0xa8);
static_assert(NN_OFFSETOF(System, unk_200) == 0x200);
static_assert(NN_OFFSETOF(System, flags) == 0xaa8);

}  // namespace tera
