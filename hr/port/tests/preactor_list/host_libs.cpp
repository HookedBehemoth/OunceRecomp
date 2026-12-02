// The libs side of the pre-actors' list: game::PreActorRenderer::FillList (game_PreActorList.cpp) on emu.py's cases (arena.h).
// Compared exactly: the calls in order and every word that is no float; the matrices, spheres and scales by tolerance (the
// engine fuses its multiply-adds).
#include "port/tests/arena.h"

#include "game/game_PreActorRenderer.h"

using namespace arena;

namespace nn::os {
void LockMutex(MutexType* p) { next(1, {u(p)}); }
void UnlockMutex(MutexType* p) { next(2, {u(p)}); }
void AcquireReadLock(ReaderWriterLockType*) {}
void ReleaseReadLock(ReaderWriterLockType*) {}
}  // namespace nn::os
namespace {
const gsys::ResourceSlot* g_types;
}
namespace gsys {
const ModelUnit* ResourceSlot::GetReadyUnit(const LodGlobals&) const {
    return reinterpret_cast<const ModelUnit*>(next(3, {static_cast<uint64_t>(this - g_types)})[1]);
}
u32 GetMemoryPoolFlags(const agl::detail::MemoryPool& p) { return at<uint32_t>(u(&p) + 0x108); }
void FlushMappedRange(const agl::detail::MemoryPool& p, u64 offset, u64 size) { next(kTagFlush, {u(&p), offset, size}); }
}  // namespace gsys
namespace game {
f32 CalcPlacementRandom(u64 id) { return bf(next(4, {id})[1]); }
void UpdateInstanceFade(gsys::ModelInstance& instance, ActorSlot* pSlot, const nn::g3d::ShapeMemberTable&) { next(5, {u(&instance), u(pSlot)}); }
void PreActorBakes::Update(u32 list, ActorSlot* pSlot, gsys::ModelInstance* pInstance, const gsys::BakeModelObject* pModel, const PreActorBakeGlobals&) {
    next(6, {u(this), list, u(pSlot), u(pInstance), u(pModel)});
}
void PreActorBakes::EndFrame(const PreActorBakeGlobals&) { next(7, {u(this)}); }
u32 GetWorldMode() { return 0; }
bool IsEventRunning() { return false; }
bool IsActorAreaExcluded(const nn::util::Float3&, u64) { return false; }
bool IsEveryLoadByReference() { return false; }
const GameData& GetGameData() { return at<GameData>(0); }
const ActorLinkTable& GetActorLinkTable() { return at<ActorLinkTable>(0); }
PrecomputedCulling* GetPrecomputedCulling() { return nullptr; }
bool GameData::GetBool(bool*, u32) const { return false; }
bool GameData::EvaluateExpression(bool*, u32) const { return false; }
bool PreActorRenderInfo::IsLoadFinished() const { return false; }
void PreActorSlotObserver::Add(ActorSlot&) {}
void PreActorSlotObserver::Update() {}
}  // namespace game

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        auto& renderer = at<game::PreActorRenderer>(k.a[0]);
        for (game::PreActorList& list : renderer.lists) block(list.instances.get(0).pUniformBlock);
        nn::g3d::ShapeMemberTable members;
        members.offset[nn::g3d::ShapeMemberTable::Member_World] = 0x10;
        members.offset[nn::g3d::ShapeMemberTable::Member_Seed] = 0x40;
        members.offset[nn::g3d::ShapeMemberTable::Member_Offset] = 0x44;
        members.offset[nn::g3d::ShapeMemberTable::Member_Translation] = 0x50;
        members.offset[nn::g3d::ShapeMemberTable::Member_Rows] = 0x80;
        const gsys::BakeOptionTable options;
        const game::PreActorBakeGlobals globals{at<game::BakeSystem>(k.a[4]), options, members, false};
        gsys::ResourceSlot slots[8];
        g_types = slots;
        sead::Buffer<gsys::ResourceSlot> types{8, 0, slots};
        const gsys::LodGlobals loaders;
        const game::PreActorListContext context{types, loaders, k.a[2] ? &at<game::PreActorParentList>(k.a[2]) : nullptr,
                                                at<game::PreActorBakes>(k.a[3]), globals};
        renderer.FillList(static_cast<u32>(k.a[1]), context);
        // (the default bake word reads as a float that is nearly 0)
        for (uint32_t off = 0; off < g_want.size(); off += 4) {
            const bool want = fb(wanted(off)) == gsys::BakeWords::None;
            if (want != (at<u32>(kData + off) == gsys::BakeWords::None)) fail("a bake word");
        }
    });
}
