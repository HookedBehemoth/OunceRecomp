// The gate of a view's depth of field.
#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_PostStage.h"
#include "host/host_Settings.h"
#include "ounce/ounce_SettingKeys.h"

namespace gsys {

bool BloomStage::IsWanted() { return host::GetSettings().Get(ounce::setting::BLOOM); }
bool DofStage::IsWanted() { return host::GetSettings().Get(ounce::setting::DEPTH_OF_FIELD); }

void DofStage::Draw(agl::DrawHolder& holder, u32 view, agl::RenderBuffer& buffer, const agl::TextureData& depth, bool flagA,
                    bool flagB, bool flagC, f32 nearZ, f32 farZ) {
    if (!IsWanted()) return;
    if (enabled != 1 || (viewMask >> (view & 31) & 1) == 0) return;
    constexpr u32 kTargetWrites = 2;
    const agl::TextureData& color = agl::record::GetShown(*buffer.GetRenderTargetColor(0));
    agl::record::Barrier(color.memory, holder, {kTargetWrites});
    if (type == Type_Final) {
        const u32 contextIndex = contextMask & view;
        DofDraw draw;
        InitDraw(&draw, view, pViewParams[view < viewParamCount ? view : 0u],
                 ppContexts[contextIndex < contextCount ? contextIndex : 0u], buffer, depth, flagA, flagB, flagC, nearZ, farZ);
        DrawFinal(holder, draw);
    } else if (type == Type_Other) {
        other.Draw(holder, view, buffer, flagC, nearZ, farZ);
    }
}

}  // namespace gsys
