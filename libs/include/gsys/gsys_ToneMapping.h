#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawRecord.h"
#include "gsys/gsys_Env.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

namespace gsys {

/// ToneMapping::flags
enum class ToneMappingFlag : u8 {
    None = 0,
    On = 1u << 0,
    Option8 = 1u << 1,
};
NN_UTIL_ENUM_FLAGS(ToneMappingFlag)

/// The tone mapping's draw, the one before the anti-aliasing (its first part)
struct ToneMapping {
    u8 reserved00[8] = {};
    f32 curve[12] = {};                                   // +0x08: the program's values, as they are
    u8 hasViewBlock = 0;                                  // +0x38
    u8 reserved39[3] = {};
    f32 colorA[3] = {};                                   // +0x3c
    u8 option7 = 0;                                       // +0x48
    u8 reserved49[3] = {};
    f32 colorB[8] = {};                                   // +0x4c
    u8 reserved6c = 0;
    ToneMappingFlag flags = ToneMappingFlag::None;        // +0x6d
    u8 reserved6e[2] = {};
    u32 pipeline = 0;                                     // +0x70: the pipeline drawn for
    u8 reserved74[4] = {};
    const agl::ShaderProgram* pProgram = nullptr;         // +0x78

    struct Input {
        const RmViewRecord* pView = nullptr;              // +0x00
        void* pColor = nullptr;                           // +0x08: a texture data
        agl::TextureSampler* pViewTexture = nullptr;      // +0x10
        u8 reserved18[0x10] = {};
        agl::RenderBuffer* pBuffer = nullptr;             // +0x28
        const agl::Viewport* pViewport = nullptr;         // +0x30
        agl::TextureSampler* pBloom = nullptr;            // +0x38: null: none
    };
    static_assert(NN_OFFSETOF(Input, pBuffer) == 0x28);
    static_assert(NN_OFFSETOF(Input, pBloom) == 0x38);

    /// (pass_copy_aa)
    GUEST_REPLACE(pass_copy_aa) void Draw(agl::DrawHolder& holder, const Input& input) const;
};
static_assert(NN_OFFSETOF(ToneMapping, curve) == 0x08);
static_assert(NN_OFFSETOF(ToneMapping, hasViewBlock) == 0x38);
static_assert(NN_OFFSETOF(ToneMapping, colorA) == 0x3c);
static_assert(NN_OFFSETOF(ToneMapping, option7) == 0x48);
static_assert(NN_OFFSETOF(ToneMapping, colorB) == 0x4c);
static_assert(NN_OFFSETOF(ToneMapping, flags) == 0x6d);
static_assert(NN_OFFSETOF(ToneMapping, pipeline) == 0x70);
static_assert(NN_OFFSETOF(ToneMapping, pProgram) == 0x78);

}  // namespace gsys
