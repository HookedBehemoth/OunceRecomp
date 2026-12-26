#pragma once

#include "agl/agl_Draw.h"
#include "agl/agl_RenderTarget.h"
#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace agl::lyr {
struct LayerStep;
}  // namespace agl::lyr

namespace game {

struct MoviePlayer;

/// What shows a movie on its layer (docs/direct/movie-player.md)
struct MovieScreen {
    u8 reserved000[0x10];
    MoviePlayer* pPlayer;             // +0x010
    u8 reserved018[0x10];
    bool isShown;                     // +0x028
    bool hasPicture;                  // +0x029: a frame was drawn
    u8 reserved02a;
    bool isDirect;                    // +0x02b: the movie is drawn into the layer's target, not into the picture first
    u8 reserved02c[4];
    agl::TextureData picture;         // +0x030
    agl::RenderBuffer pictureBuffer;  // +0x0f0
    agl::RenderTarget pictureTarget;  // +0x158
    u8 reserved238[0x260 - 0x238];
    agl::DrawState drawState;         // +0x260
    u8 reserved2d4[0x2f8 - 0x2d4];
    u32 frameCount;                   // +0x2f8: the frames shown: the voices' and the subtitles' clock

    /// The movie on its layer: in the middle 16:9 of a wider frame (ounce_Picture.h). The count follows the game's time, where the
    /// game adds one an update (ounce_FrameTime.h)
    GUEST_REPLACE() void Draw(const agl::lyr::LayerStep& step);

private:
    void DrawPicture(agl::DrawHolder& holder);
    void DrawFrame(agl::DrawHolder& holder);
};
static_assert(NN_OFFSETOF(MovieScreen, picture) == 0x30);
static_assert(NN_OFFSETOF(MovieScreen, pictureBuffer) == 0xf0);
static_assert(NN_OFFSETOF(MovieScreen, pictureTarget) == 0x158);
static_assert(NN_OFFSETOF(MovieScreen, drawState) == 0x260);
static_assert(NN_OFFSETOF(MovieScreen, frameCount) == 0x2f8);

/// The decoder's frame drawn into the holder's target
GUEST_CALL() void DrawMovieFrame(MoviePlayer* pPlayer, agl::DrawHolder* pHolder);
/// Whether the frame is of the movie as it plays: the decoder runs, and the player's wait is over
GUEST_CALL() bool IsMovieRunning(const MoviePlayer* pPlayer);

}  // namespace game
