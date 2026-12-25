#pragma once

#include "nn/util/util_EnumFlags.h"
#include "tera/tera_Height.h"

namespace gsys {
struct ResourceReleaseQueue;
struct StageParamOwner;
}  // namespace gsys

namespace tera {

// The game's parts the terrain's place comes from: an actor, or what it rides on.
struct TerrainCarrier {
    u8 unk_000[0x10];
    nn::util::Float3 position;         // +0x010
};
static_assert(NN_OFFSETOF(TerrainCarrier, position) == 0x10);

struct TerrainCarrierOwner {
    u8 unk_000[0x180];
    const TerrainCarrier* carrier;     // +0x180
};
static_assert(NN_OFFSETOF(TerrainCarrierOwner, carrier) == 0x180);

struct TerrainCarrierLink {
    u8 unk_000[0x20];
    const TerrainCarrierOwner* owner;  // +0x020
};
static_assert(NN_OFFSETOF(TerrainCarrierLink, owner) == 0x20);

struct TerrainActorParts {
    u8 unk_000[0x50];
    const TerrainCarrierLink* link;    // +0x050
};
static_assert(NN_OFFSETOF(TerrainActorParts, link) == 0x50);

/// TerrainActor::flags
enum class TerrainActorFlag : u8 {
    None = 0,
    Carried = 1u << 1,
};
NN_UTIL_ENUM_FLAGS(TerrainActorFlag)

// The actor that places a terrain.
struct TerrainActor {
    u8 unk_000[0x270];
    const TerrainActorParts* parts;    // +0x270
    u8 unk_278[0x2ec - 0x278];
    nn::util::Float3 position;         // +0x2ec
    u8 unk_2f8[0x519 - 0x2f8];
    TerrainActorFlag flags;                          // +0x519

    const nn::util::Float3& GetTerrainPosition() const;
};
static_assert(NN_OFFSETOF(TerrainActor, parts) == 0x270);
static_assert(NN_OFFSETOF(TerrainActor, position) == 0x2ec);
static_assert(NN_OFFSETOF(TerrainActor, flags) == 0x519);

// The actor's terrain: its settings and the file name endings the stage picks for its textures.
struct TerrainComponent {
    SceneSettings settings;            // +0x00 (its actor at +0x18)
    u8 unk_28[0x48 - sizeof(SceneSettings)];
    const char* colour_variant;        // +0x48: of the normal and custom textures
    const char* bake_variant;          // +0x50: of the baked light textures

    // The two endings of the stage that runs now ("" without one); gives its flag
    bool FindVariants();

    // (the engine's)
    static gsys::StageParamOwner* s_pStage;
    static gsys::ResourceReleaseQueue* s_pReleaseQueue;
};
static_assert(NN_OFFSETOF(TerrainComponent, colour_variant) == 0x48);
static_assert(NN_OFFSETOF(TerrainComponent, bake_variant) == 0x50);

// Makes a loaded scene the game's: called once by the scene load.
struct GameSceneSetup {
    const void* vtable;
    TerrainComponent* component;             // +0x08
    const char* const* name;                 // +0x10: the terrain's
    const u32* child_ascend_second;          // +0x18

    void Apply(Scene& scene) const;
};
static_assert(NN_OFFSETOF(GameSceneSetup, component) == 0x08);
static_assert(NN_OFFSETOF(GameSceneSetup, child_ascend_second) == 0x18);

}  // namespace tera
