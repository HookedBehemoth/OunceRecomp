#pragma once

#include "nn/types.h"

namespace ounce {

/// The picture's size as the boot chose it, the width and the height above it: the largest frame when the frame follows
/// the window, the screen's shape at the output's height with Ultrawide, else the Output resolution
u64 BootPictureSize();

struct PixelSize {
    u32 width, height;

    bool operator==(const PixelSize&) const = default;
};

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

/// The Output resolution (output_res): what the game takes for the display's size. Its frame is that times its graphics scale
/// (nn::oe::GetCurrentGraphicsScale)
PixelSize GetOutputSize();
/// Whether it is another than the game's own, 2048 x 1152: four fifths of 2560 x 1440. In the hand it never is
bool HasOwnOutputSize();

/// The memory of the game's pool of render targets, for one that has `shipped` bytes for 2560 x 1440 (rt_pool_mb, else as below).
/// It grows with the pixels of the output, or of the wide picture (its width and the height above it; 0: none), up to those of 3840 x
/// 2160: a larger picture is only the room that the frame is drawn in. And it has 512 MB at least: the shipped 305 MB ran out in Castle
/// Town's guard house
u64 GetRenderTargetPoolSize(u64 shipped, PixelSize output, u64 widePicture, u64 askedMb);

}  // namespace ounce
