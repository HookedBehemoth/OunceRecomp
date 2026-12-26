#pragma once

#include "nn/types.h"

// Where the game has its picture's size and shape as constants comes from NX2navi's recomp/patches-v111.txt, which credits the sites to
// Ivan0xFF (MIT, "The matrix-update, UI and movie sites: Copyright (c) 2026 Ivan0xFF")

namespace ounce {

struct PixelSize {
    u32 width, height;

    /// The width, and the height above it, as the game keeps a size
    u64 GetWord() const { return u64{height} << 32 | width; }
    bool operator==(const PixelSize&) const = default;
};

/// The picture's size as the boot chose it: the largest frame when the frame follows the window, the screen's shape at the
/// output's height with Ultrawide, else the Output resolution
PixelSize GetBootPictureSize();

/// What the boot chooses. Wider than 16:9 the HUD, the menus and the movies keep the middle 16:9; narrower they fill the width
struct PictureShape {
    PixelSize picture{}, scene{};   ///< (three quarters of the picture, as shipped); 0 x 0: the game's own picture
    float ratio = 0;                ///< the camera's
    float squeeze = 0, margin = 0;  ///< the HUD's share of the width, and what is left on each side

    /// The frame follows the window: a picture that holds the largest, the screen's (the window fullscreen) or the window's where
    /// that is larger, and at least 1920 x 1080. A larger window later on is held to it
    static PictureShape ForWindow(PixelSize window, PixelSize screen);
    /// An aspect or an Output resolution was chosen: that height, and the screen's shape from 5:4 to 32:9. 16:9 and a screen that is
    /// no wider than high are the game's own picture
    static PictureShape ForScreen(double ratio, u32 height);
};
/// By the settings, the window and the screen, before the game runs
void ChoosePicture();
/// The shape that the picture was chosen with, its width over its height; 0: the game's own
float GetPictureAspect();
/// The window's size that it was chosen for
PixelSize GetBootWindowSize();
/// What takes the place of the game's own picture and of its scene, and 0 x 0 where they stay
PixelSize GetWidePicture();
PixelSize GetWideScene();

/// The game's frame now: the camera's ratio, the HUD's share of the width and what is left on each side of it, all 0 for the game's
/// own 16:9
struct FrameShape {
    float ratio, squeeze, margin;

    /// For a frame of that ratio; 0: the game's own
    static FrameShape For(float ratio);
};
FrameShape GetFrameShape();
/// The ratio of a camera's view: the frame's where the game has its own 16:9 (a camera of another shape draws a picture of its own)
f32 GetCameraRatio(f32 ratio);
/// The angle of a camera's view as wide as the player chose (field_of_view): the tangent of its half is scaled
f32 GetCameraFovy(f32 fovy);
/// The frame's size: the window's when it follows the window, else the picture's
PixelSize GetFrameSize();
/// The size of a frame that follows the window; 0 x 0: it does not
PixelSize GetWindowFrameSize();
/// The window has another size, and a frame that follows it takes that: at most the picture, and in eights
void ResizeFrame(PixelSize window);
/// Whether it did since the last call: the game makes its targets again
bool TakeFrameResize();

/// The pause menu draws the whole picture into a save's 543 x 306 texture. A picture of another shape was squeezed into it: that one
/// viewport grows over the texture's edges, so that the middle fills the texture at its own shape
void FitSavePicture(float ratio, s32* pX, s32* pY, u32* pWidth, u32* pHeight);

/// The Output resolution (output_res): what the game takes for the display's size. Its frame is that times its graphics scale
/// (nn::oe::GetCurrentGraphicsScale)
PixelSize GetOutputSize();
/// Whether it is another than the game's own, 2048 x 1152: four fifths of 2560 x 1440. In the hand it never is
bool HasOwnOutputSize();

/// The memory of the game's pool of render targets, for one that has `shipped` bytes for 2560 x 1440.
/// It grows with the pixels of the output, or of the wide picture (0 x 0: none), up to those of 3840 x 2160: a larger picture is only the room that the frame is drawn in. And it has 512 MB at least: the shipped 305 MB ran out in Castle
/// Town's guard house
u64 GetRenderTargetPoolSize(u64 shipped, PixelSize output, PixelSize widePicture);

}  // namespace ounce
