#pragma once

#include "gsys/gsys_Env.h"
#include "nn/os/os_Mutex.h"

namespace gsys {

/// The world's environment state in the manager
struct WorldEnvState {
    u8 reserved00[0x10] = {};
    s32 paletteSet = 0;          // +0x10: -1: none

    void Reload();               // f_80efd180 (not ported)
};
static_assert(NN_OFFSETOF(WorldEnvState, paletteSet) == 0x10);

/// The world manager ([g_84e9eab0])
struct WorldMgr {
    u8 reserved0000[0x4b0] = {};
    nn::os::MutexType mutex;             // +0x04b0
    u8 reserved04d0[0x4d8] = {};
    char* pStageWorldName = nullptr;     // +0x09a8: the stage's own name of a world
    s32 stageWorldNameSize = 0;          // +0x09b0: the name's buffer size
    u8 reserved09b4[0x3898 - 0x9b4] = {};
    WorldEnvState envState;              // +0x3898
    u8 reserved38ac[0x408c - 0x38ac] = {};
    u8 isDefaultWorld = 0;               // +0x408c: set with the default world's name

    /// f_8083b100: takes the world the stage names, the default one when it names none
    void SelectStageWorld(const GameBancParamResource* const& stage);

    /// wm_world_param_select: loads the world parameter of a name when it changes (not ported)
    void SelectWorldParam(const char* const& name);

private:
    void SetStageWorldName(const char* pName);
};
static_assert(NN_OFFSETOF(WorldMgr, mutex) == 0x4b0);
static_assert(NN_OFFSETOF(WorldMgr, pStageWorldName) == 0x9a8);
static_assert(NN_OFFSETOF(WorldMgr, envState) == 0x3898);
static_assert(NN_OFFSETOF(WorldMgr, isDefaultWorld) == 0x408c);

/// The text buffer a resource's name is written into
struct ResourceNameBuffer {
    static constexpr s32 Size = 0x100;

    char* pText = text;
    s32 size = Size;
    char text[Size];

    ResourceNameBuffer() {
        text[0] = '\0';
        text[Size - 1] = '\0';
    }
};
static_assert(NN_OFFSETOF(ResourceNameBuffer, text) == 0xc);

/// Writes the resource's name
GUEST_CALL(param_resource_name_get) void GetResourceName(const GameBancParamResource& resource, ResourceNameBuffer& name);

/// The default world's name ([g_84c9e618])
extern const char* const DefaultWorldName;

}  // namespace gsys
