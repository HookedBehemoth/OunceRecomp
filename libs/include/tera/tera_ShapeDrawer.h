#pragma once

#include "gsys/gsys_JobRecord.h"
#include "tera/tera_GridMesh.h"

namespace tera {

/// The terrain's global draw state (the engine's singleton)
const DrawGlobals& GetDrawGlobals();

/// Draws the terrain's shapes when a render job reaches them
class ShapeDrawer {
public:
    static constexpr u32 kDrawFlags = 0xc;   // the flag bits (both the globals' and the scene's) a draw needs

    virtual ~ShapeDrawer() = default;
    /// The draw for a terrain view (the drawer's virtual +0x30)
    virtual void Draw(s32 view, const gsys::ShapeDrawRecord& record) {}

    /// The shape's draw delegate: the draw for the context's view, unless the view has no terrain or it is off
    void DrawShape(const gsys::ShapeDrawRecord& record);

    u8 unk_08[0x10] = {};
    Drawer* scene = nullptr;
};
static_assert(NN_OFFSETOF(ShapeDrawer, scene) == 0x18);

}  // namespace tera
