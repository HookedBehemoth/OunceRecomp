#pragma once

#include "game/game_GameModule.h"
#include "ounce/ounce_Picture.h"

namespace gsys {

/// What the scene root (gsys::RmRoot) is made with: game::ModuleKind::SceneRoot
struct RmRootArg : game::ModuleArg {
    u8 reserved008[0xb68 - 0x08];
    ounce::PixelSize picture;   // +0xb68: the game's is 2560 x 1440
    ounce::PixelSize scene;     // +0xb70: what the upscaler takes in; the game's is 1920 x 1080
    u8 reservedb78[0x40];

    /// DEVIATION(docked-picture-size): the sizes that the boot chose (ounce_Picture.h)
    void SetPicture();
};
static_assert(sizeof(RmRootArg) == 0xbb8);
static_assert(NN_OFFSETOF(RmRootArg, scene) == 0xb70);

}  // namespace gsys
