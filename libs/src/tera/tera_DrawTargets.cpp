#include "tera/tera_DrawTargets.h"

#include "agl/agl_CompressedCopy.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_System.h"
#include "nn/gfx/gfx_Enum.h"
#include "tera/tera_GroundDraw.h"

namespace tera {

void DrawGlobals::EndTargets(agl::DrawHolder& holder) {
    const u32 worker = engine::WorkerIndex();
    TargetSet& set = target_sets[worker < target_set_count ? worker : 0];
    agl::record::PopTarget(holder);
    // (one barrier for each slot set)
    for (const TargetSet::ColorSlot& slot : set.colors) {
        if (slot.texture != nullptr) agl::record::Barrier(set.buffer, holder, {nn::gfx::BarrierBit_OrderFragments});
    }
    for (TargetSet::ColorSlot& slot : set.colors) {
        if (slot.stand_in != nullptr) {
            agl::TextureCopyRange range;
            range.toLayer = static_cast<s32>(slot.layer);
            range.toLevel = static_cast<s32>(slot.level);
            agl::record::CompressTexture(holder, *slot.stand_in, *slot.texture, range);
            agl::record::FreeTexture(slot.stand_in);
        }
        slot.texture = nullptr;
        slot.layer = 0;
        slot.level = 0;
    }
    set.used = 0;
    set.depth.texture = nullptr;
    // (its pool serial stays)
    set.depth.zcull_memory.offset = 0;
    set.depth.zcull_memory.pPool = nullptr;
    set.depth.zcull_memory.pBlock = nullptr;
    set.depth.level = 0;
}

}  // namespace tera
