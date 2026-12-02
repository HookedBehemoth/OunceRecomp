#pragma once

#include "agl/agl_DrawContext.h"
#include "sead/sead_Delegate1.h"

namespace gsys {

struct EnvObjectSet;
struct EnvUserDataArg;

/// An environment block: the first bind in a frame claims it and writes it
struct EnvUniformBlock {
    static constexpr s16 NoFogSet = -1;

    agl::UniformBlock block;                     // +0x00: Env
    s16 fogSetA;                                 // +0x88: the sets of objects whose fogs are mixed, NoFogSet: the
    s16 fogSetB;                                 // +0x8a: block's own set alone
    f32 fogBlend;                                // +0x8c: the second set's share
    void* pUserData = nullptr;                   // +0x90: copied into the block's last member, null: none
    u32 userDataSize = 0;                        // +0x98
    u32 unk9c;
    sead::AnyDelegate1<EnvUserDataArg&> onWrite; // +0xa0: called before the user data is copied
    u32 writeClaimed = 0;                        // +0xc0: set by the first bind of the frame
    u32 unkc4;
};
static_assert(NN_OFFSETOF(EnvUniformBlock, fogSetA) == 0x88);
static_assert(NN_OFFSETOF(EnvUniformBlock, fogBlend) == 0x8c);
static_assert(NN_OFFSETOF(EnvUniformBlock, pUserData) == 0x90);
static_assert(NN_OFFSETOF(EnvUniformBlock, onWrite) == 0xa0);
static_assert(NN_OFFSETOF(EnvUniformBlock, writeClaimed) == 0xc0);
static_assert(sizeof(EnvUniformBlock) == 0xc8);

}  // namespace gsys
