#pragma once

#include "host/host_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace ui2d {
class Layout;
struct LayoutNames;
struct Pane;
struct View;
}  // namespace ui2d

namespace ounce {

/// The game's HUD and menus in a frame that is not 16:9. They are drawn on a grid of 16:9, which keeps that shape in the frame's
/// middle. The HUD's corners go out to the frame's own: the layouts have no anchors, but their corner groups hang on a node each,
/// which is moved by the extra half width or height, so its panes keep their size.
///
/// A canvas is set up when its screen is made, and a pane when its layout is; each is remembered and moved when the frame's shape
/// changes. Any thread
class Hud {
public:
    /// The scale of a canvas that is being set up with the projection, across and down. The screens that show the whole picture (what
    /// lies behind the item wheel and the pause menu, and the fades) and other projections stay
    nn::util::Float2 GetCanvasScale(ui2d::View& canvas, const f32 (&projection)[4][4]);
    /// The place of a pane that is being made as the layout's index-th, at `translate`
    nn::util::Float2 GetPanePlace(ui2d::Pane& pane, s32 index, nn::util::Float2 translate);

    /// The frame has another shape
    void Reshape();
    /// Each frame: the panes that move only while another is shown
    void Follow();

private:
    struct Canvas {
        ui2d::View* pView;
        const void* pScreenVirtuals;   ///< (its screen's: another there, and the canvas is gone)
        nn::util::Float2 scale;
    };
    struct AnchoredPane {
        ui2d::Pane* pPane;
        ui2d::Layout* pLayout;
        const ui2d::LayoutNames* pNames;   ///< (the layout's: others there, and it is gone)
        s32 index;
        int anchor;
        nn::util::Float2 offset;   ///< what it is moved by
        const ui2d::Pane *pShown, *pHidden;
    };
    static constexpr int kCanvases = 256, kPanes = 256;

    static bool IsAlive(const AnchoredPane& pane);
    static void Place(AnchoredPane& pane);

    host::Mutex m_Mutex;
    Canvas m_Canvases[kCanvases]{};
    AnchoredPane m_Panes[kPanes]{};
};
Hud& GetHud();

}  // namespace ounce
