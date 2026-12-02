// The libs side of the pre-actor instance's fade (game::UpdateInstanceFade) and the placement's random number (game::
// CalcPlacementRandom) on emu.py's cases (arena.h).
#include "port/tests/arena.h"

#include "game/game_PreActorRenderer.h"
#include "nn/g3d/g3d_ShapeObj.h"

using namespace arena;

namespace {
bool g_custom;
float g_opacity;
}  // namespace

namespace game {
f32 GetSlotOpacity(const ActorSlot& slot) { return g_custom ? g_opacity : CalcSlotOpacity(slot); }
}  // namespace game
namespace gsys {
u32 GetMemoryPoolFlags(const agl::detail::MemoryPool& p) { return at<uint32_t>(u(&p) + 0x108); }
void FlushMappedRange(const agl::detail::MemoryPool& p, u64 offset, u64 size) { next(kTagFlush, {u(&p), offset, size}); }
}  // namespace gsys

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        if (k.kind == 1) {
            next(50, {fb(game::CalcPlacementRandom(k.a[0]))});
            return;
        }
        auto& instance = at<gsys::ModelInstance>(k.a[1]);
        block(instance.pUniformBlock);
        g_custom = k.a[3] != 0, g_opacity = bf(k.a[4]);
        nn::g3d::ShapeMemberTable table;
        table.offset[nn::g3d::ShapeMemberTable::Member_Opacity] = static_cast<uint32_t>(k.a[2]);
        game::UpdateInstanceFade(instance, reinterpret_cast<game::ActorSlot*>(const_cast<gsys::LodInstanceResource*>(instance.pResource)), table);
    });
}
