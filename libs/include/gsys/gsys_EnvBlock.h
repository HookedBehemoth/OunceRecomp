#pragma once

#include "gsys/gsys_Env.h"
#include "gsys/gsys_EnvObject.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Buffer.h"

// The Env uniform block (ubo_env_block_write f_808a3050, RmViewRecord::WriteEnvBlock): its members and the environment
// objects whose values they hold. Names are from the engine's classes where the block's use shows them, else guessed
// from the use.

namespace gsys {

// ---- The objects ----

/// The whole of a directional light, as far as it is read here
struct EnvDirectionalLight : EnvLight {
    u32 viewPositionCount;                     // +0x1d8
    const nn::util::Float3* pViewPositions;    // +0x1e0: by view

    const nn::util::Float3& GetViewPosition(u32 viewIndex) const {
        return pViewPositions[viewIndex < viewPositionCount ? viewIndex : 0];
    }
};
static_assert(NN_OFFSETOF(EnvDirectionalLight, viewPositionCount) == 0x1d8);
static_assert(NN_OFFSETOF(EnvDirectionalLight, pViewPositions) == 0x1e0);

struct EnvAmbientLight {
    u8 reserved000[0x60];
    u8 enabled;                    // +0x060: 1: on
    u8 reserved061[0xc7];
    nn::util::Float4 color;        // +0x128
    u8 reserved138[0x18];
    f32 intensity;                 // +0x150
};
static_assert(NN_OFFSETOF(EnvAmbientLight, color) == 0x128);
static_assert(NN_OFFSETOF(EnvAmbientLight, intensity) == 0x150);

struct EnvHemisphereLight {
    u8 reserved000[0x60];
    u8 enabled;                                // +0x060: 1: on
    u8 reserved061[0xc7];
    nn::util::Float4 skyColor;                 // +0x128
    u8 reserved138[0x18];
    nn::util::Float4 groundColor;              // +0x150
    u8 reserved160[0x18];
    f32 intensity;                             // +0x178
    u8 reserved17c[0x1c];
    nn::util::Float3 direction;                // +0x198
    u8 reserved1a4[4];
    u32 viewCount;                             // +0x1a8
    const nn::util::Float3* pViewDirections;   // +0x1b0: by view

    const nn::util::Float3& GetDirection(u32 viewIndex) const {
        return pViewDirections[viewIndex < viewCount ? viewIndex : 0];
    }
};
static_assert(NN_OFFSETOF(EnvHemisphereLight, skyColor) == 0x128);
static_assert(NN_OFFSETOF(EnvHemisphereLight, groundColor) == 0x150);
static_assert(NN_OFFSETOF(EnvHemisphereLight, direction) == 0x198);
static_assert(NN_OFFSETOF(EnvHemisphereLight, pViewDirections) == 0x1b0);

struct EnvFog {
    u8 reserved000[0x60];
    u8 enabled;                    // +0x060: 1: on (bit 0: it takes part in a mix)
    u8 reserved061[0xb7];
    f32 start;                     // +0x118
    u8 reserved11c[0x1c];
    f32 end;                       // +0x138
    u8 reserved13c[0x1c];
    f32 unk158;                    // +0x158
    u8 reserved15c[0x1c];
    nn::util::Float4 color;        // +0x178
    u8 reserved188[0x18];
    nn::util::Float3 direction;    // +0x1a0
};
static_assert(NN_OFFSETOF(EnvFog, start) == 0x118);
static_assert(NN_OFFSETOF(EnvFog, end) == 0x138);
static_assert(NN_OFFSETOF(EnvFog, unk158) == 0x158);
static_assert(NN_OFFSETOF(EnvFog, color) == 0x178);
static_assert(NN_OFFSETOF(EnvFog, direction) == 0x1a0);

/// The view's sets of environment objects (RmViewRecord::pObject518)
struct EnvObjectSets {
    u8 reserved000[0x210];
    sead::Buffer<const EnvObjectSet* const> sets;   // +0x210

    /// Null past the count
    const EnvObjectSet* Get(u32 index) const;
};
static_assert(NN_OFFSETOF(EnvObjectSets, sets) == 0x210);

/// What a block's user data callback is given
struct EnvUserDataArg {
    u32 viewIndex;
    u32 blockIndex;                  // +0x04
    void* pUserData;                 // +0x08
    const EnvObjectSets* pObjects;   // +0x10
    RmViewRecord* pView;             // +0x18
};
static_assert(sizeof(EnvUserDataArg) == 0x20);

// ---- The block's members ----

struct EnvBlockHemisphere {
    nn::util::Float4 skyColor{0.0f, 0.0f, 0.0f, 1.0f};
    nn::util::Float4 groundColor{0.0f, 0.0f, 0.0f, 1.0f};
    nn::util::Float3 direction{0.0f, 1.0f, 0.0f};   // in the view
};
static_assert(sizeof(EnvBlockHemisphere) == 0x2c);

struct EnvBlockDirectional {
    nn::util::Float3 direction{0.0f, 1.0f, 0.0f};   // in the view
    f32 intensity = 0.0f;                           // +0x0c
    nn::util::Float4 diffuseColor{0.0f, 0.0f, 0.0f, 1.0f};
    nn::util::Float4 specularColor{0.0f, 0.0f, 0.0f, 1.0f};   // the same
};
static_assert(sizeof(EnvBlockDirectional) == 0x30);

struct EnvBlockFog {
    nn::util::Float4 color{0.0f, 0.0f, 0.0f, 0.0f};
    nn::util::Float3 direction{0.0f, 0.0f, 0.0f};   // +0x10: of length 1, or 0
    f32 offset = 1.0f;                              // +0x1c: amount = distance * scale + offset
    f32 scale = 0.0f;                               // +0x20
    f32 unk24 = 1.0f;                               // +0x24: EnvFog::unk158
};
static_assert(sizeof(EnvBlockFog) == 0x28);

}  // namespace gsys
