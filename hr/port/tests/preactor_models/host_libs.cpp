// The libs side of the pre-actors' models: game::PreActorRenderer::FinishList (game_PreActorModels.cpp) and
// gsys::ModelGroup::AddNode, Clear and SetScene (gsys_ModelGroupNodes.cpp) on emu.py's cases (arena.h). The calls in order and
// every word are compared exactly.
#include "port/tests/arena.h"

#include "game/game_PreActorRenderer.h"
#include "gsys/gsys_ModelGroup.h"

using namespace arena;

namespace {
const gsys::ResourceSlot* g_types;
}
namespace nn::os {
void LockMutex(MutexType* p) { next(1, {u(p)}); }
void UnlockMutex(MutexType* p) { next(2, {u(p)}); }
}  // namespace nn::os
namespace gsys {
const ModelUnit* ResourceSlot::GetReadyUnit(const LodGlobals&) const {
    return reinterpret_cast<const ModelUnit*>(next(3, {static_cast<uint64_t>(this - g_types)})[1]);
}
void OnUnitAdded(ModelGroup&, ModelUnit& unit) { next(6, {u(&unit)}); }
void OnUnitRemoved(ModelUnit& unit) { next(7, {u(&unit)}); }
void OnGroupNodeAdded(ModelGroup& group, ModelUnit& unit) { next(8, {u(&group), u(&unit)}); }
void RemoveSceneGroup(const RenderPipeline& scene, ModelGroup& group) { next(9, {u(&scene), u(&group)}); }
void OnGroupSceneSet(ModelGroup& group) { next(10, {u(&group)}); }
}  // namespace gsys
namespace game {
bool PreActorListCallback::IsSet() { return next(4, {})[0] != 0; }
void PreActorListCallback::Invoke(const PreActorRecord* pRecords, s32 count) { next(5, {u(pRecords), static_cast<uint64_t>(count)}); }
}  // namespace game

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        if (k.kind == 1) {
            at<gsys::ModelGroup>(k.a[0]).AddNode(at<gsys::ModelUnit>(k.a[1]), k.a[2] != 0, at<u32>(k.a[4]));
            return;
        }
        gsys::ResourceSlot slots[8];
        g_types = slots;
        sead::Buffer<gsys::ResourceSlot> types{8, 0, slots};
        const gsys::LodGlobals loaders;
        const gsys::BakeOptionTable options;
        const nn::g3d::ShapeMemberTable members;
        const game::PreActorBakeGlobals globals{at<game::BakeSystem>(0), options, members, false};
        const game::PreActorListContext context{types, loaders, nullptr, at<game::PreActorBakes>(0), globals};
        at<game::PreActorRenderer>(k.a[0]).FinishList(static_cast<u32>(k.a[1]), static_cast<s32>(k.a[2]), context,
                                                      at<sead::Buffer<game::ActorInfo>>(k.a[3]),
                                                      reinterpret_cast<const gsys::RenderPipeline*>(k.a[4]), at<u32>(k.a[5]));
    });
}
