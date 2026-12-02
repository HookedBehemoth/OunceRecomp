// The terrain shapes' draw gate
#include "tera/tera_ShapeDrawer.h"

namespace tera {

void ShapeDrawer::DrawShape(const gsys::ShapeDrawRecord& record) {
    const DrawGlobals& globals = *DrawGlobals::GetInstance();
    const GraphicsConfig& config = *globals.config;
    const u32 slot = record.pContext->viewSlot;
    const s32 view = config.view_slots[slot < config.view_slot_count ? slot : 0u].view;
    if (view == -1) return;
    if ((globals.flags & kDrawFlags) != kDrawFlags || globals.draw_off != 0) return;
    if ((scene->flags & kDrawFlags) != kDrawFlags) return;
    const u32 index = static_cast<u32>(view);
    const DrawViewEntry& entry = scene->views[index < static_cast<u32>(scene->views.size()) ? view : 0];
    if (entry.visible == 1) Draw(view, record);
}

}  // namespace tera
