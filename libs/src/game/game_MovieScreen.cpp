#include "game/game_MovieScreen.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_Layer.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_RecordSampler.h"
#include "gsys/gsys_PostStage.h"
#include "ounce/ounce_FrameTime.h"
#include "ounce/ounce_Picture.h"

namespace game {

namespace {

agl::Viewport GetWholeViewport(const agl::RenderBuffer& buffer) {
    return {agl::record::GetViewportVirtuals(), agl::CalcViewportBounds(buffer.GetVirtualWidth(), buffer.GetVirtualHeight(), agl::s_ViewportMode)};
}

}  // namespace

void MovieScreen::DrawFrame(agl::DrawHolder& holder) {
    agl::record::Apply(drawState, holder);
    DrawMovieFrame(pPlayer, &holder);
    if (!IsMovieRunning(pPlayer)) return;
    hasPicture = true;
    frameCount += ounce::TakeMovieFrames(reinterpret_cast<u64>(this));
}

void MovieScreen::DrawPicture(agl::DrawHolder& holder) {
    pictureTarget.Show(picture, pictureTarget.level, pictureTarget.layer);
    pictureBuffer.SetRenderTargetColor(0, &pictureTarget);
    const agl::Viewport viewport = GetWholeViewport(pictureBuffer);
    agl::record::BeginTargets(pictureBuffer, holder, 0);
    agl::record::SetViewport(viewport, holder, pictureBuffer);
    DrawFrame(holder);
    agl::record::PopTarget(pictureBuffer, holder);
}

void MovieScreen::Draw(const agl::lyr::LayerStep& step) {
    if (!isShown) return;
    agl::DrawHolder& holder = *step.pHolder;
    if (!isDirect) DrawPicture(holder);

    agl::RenderBuffer& target = *step.GetTarget();
    agl::Viewport viewport = GetWholeViewport(target);
    if (const f32 margin = ounce::GetFrameShape().margin; margin > 0) {
        const f32 inset = (viewport.bounds.x1 - viewport.bounds.x0) * margin;
        viewport.bounds.x0 += inset;
        viewport.bounds.x1 -= inset;
    }
    agl::record::BeginTargets(target, holder, 0);
    agl::record::SetViewport(viewport, holder, target);
    if (isDirect) {
        DrawFrame(holder);
    } else if (hasPicture) {
        agl::record::Apply(drawState, holder);
        agl::record::Sampler shown(false);
        shown.Set(&picture);
        gsys::DrawFullTexture(holder, shown.Get(), {});
    }
    target.UnbindFrame(holder);
}

}  // namespace game
