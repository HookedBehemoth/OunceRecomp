// The libs side of the pre-actors' list: game::PreActorRenderer::FillList (game_PreActorList.cpp) on emu.py's cases (arena.h).
// Compared exactly: the calls in order and every word but the computed floats below. The engine fuses their multiply-adds,
// libs does not. Each of them gets its own absolute tolerance and no relative one: n u S. u = 2^-24 is the largest rounding
// error of one operation, S the sum of the absolute values of the element's terms, n the roundings on both sides together:
//   a row times a matrix (up to three products and three sums): four roundings a term and side, 8
//   the instance's matrix: without a parent a copy, exact; with one two such products, 16
//   the world matrix and its translation, the sphere's center: the matrix, the scale (2) and one more product (8): 10 or 26
//   (one more each for the errors' own errors)
// Exact although floats: the scale and the sphere's radius (the same single products on both sides), the offset without a
// parent, the seed, the bake words, an identity instance's members.
#include "port/tests/arena.h"

#include <array>
#include <cmath>
#include <map>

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
std::map<uint64_t, const gsys::ModelUnit*> g_models;   // by type, the case's
using Rows = std::array<std::array<double, 4>, 3>;

constexpr u32 kWorld = 0x10, kOffset = 0x44, kTranslation = 0x50;   // the members in the element
constexpr double kUnit = 0x1p-24;
Rows abs_rows(const float* p) {
    Rows r;
    for (int i = 0; i < 12; i++) r[i / 4][i % 4] = std::fabs(p[i]);
    return r;
}
/// |a| |b|, the sums of the terms' absolute values
Rows multiply(const Rows& a, const Rows& b) {
    Rows r;
    for (int i = 0; i < 3; i++)
        for (int c = 0; c < 4; c++) r[i][c] = a[i][0] * b[0][c] + a[i][1] * b[1][c] + a[i][2] * b[2][c] + (c == 3 ? a[i][3] : 0);
    return r;
}

/// The tolerances by address: a later write to a uniform block's element replaces an earlier one's
std::map<uint64_t, float> g_tolerances;
void tolerate(const void* p, int index, double sum, int roundings) {
    g_tolerances[u(p) + 4 * index] = static_cast<float>(roundings * kUnit * sum);
}

/// The computed floats of one placement. later: the placements after it that use the same instance (its ring has gone on).
void name_floats(const gsys::ModelInstance& I, const game::ActorSlot& slot, const gsys::ModelUnit& model, game::PreActorParentList* pParents, u32 later) {
    Rows m;
    const float position[3] = {slot.position.x, slot.position.y, slot.position.z};
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) m[r][c] = std::fabs(slot.rotation[r][c]);
        m[r][3] = std::fabs(position[r]);
    }
    const bool parent = pParents != nullptr && slot.parentIndex != -1;
    if (parent) {
        static const float identity[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
        const u32 index = static_cast<u16>(slot.parentIndex);
        const game::PreActorParent* p = index < pParents->count ? pParents->pEntries[index].pParent : nullptr;
        m = multiply(abs_rows(p ? &p->outer.m[0][0] : identity), multiply(abs_rows(p ? &p->inner.m[0][0] : identity), m));
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 4; c++) tolerate(&I.matrix, 4 * r + c, m[r][c], 17);
    }
    if (model.pInstanceSet == nullptr) return;

    const int n = parent ? 27 : 11;
    const float scale[3] = {I.scale.x, I.scale.y, I.scale.z};
    Rows world = m;
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++) world[r][c] *= std::fabs(scale[c]);
    const float* center = model.pSphere;
    if (!(I.flags & gsys::ModelInstanceFlag::kKeepSphere))
        for (int r = 0; r < 3; r++)
            tolerate(I.GetComputedSphere(), r, world[r][0] * std::fabs(center[0]) + world[r][1] * std::fabs(center[1]) +
                     world[r][2] * std::fabs(center[2]) + world[r][3], n);
    const bool split = (model.placementFlags & 0x80) != 0;
    if (split)
        for (auto& row : world) row[3] = 0;
    world = multiply(world, abs_rows(model.pInstanceSet->rows));

    const u32 copies = I.GetCopyCount();
    const u8* element = I.MapElement((I.GetCopy() + copies - later % copies) % copies);
    const bool computed = !(I.flags & gsys::ModelInstanceFlag::kIdentity);
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 4; c++) tolerate(element + kWorld, 4 * r + c, computed ? world[r][c] : 0, n);
        tolerate(element + kOffset, r, computed && split && parent ? m[r][3] : 0, 17);
        tolerate(element + kTranslation, r, computed ? world[r][3] : 0, n);
    }
}
}
namespace gsys {
const ModelUnit* ResourceSlot::GetReadyUnit(const LodGlobals&) const {
    const uint64_t type = static_cast<uint64_t>(this - g_types);
    return g_models[type] = reinterpret_cast<const ModelUnit*>(next(3, {type})[1]);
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

        g_tolerances.clear();
        std::map<const gsys::ModelInstance*, u32> uses;
        const auto each = [&](auto&& f) {
            for (s32 i = 0; i < renderer.groupCount; i++) {
                const auto& range = renderer.ppGroups[i]->range;
                const gsys::ModelUnit* pModel = g_models[range.typeIndex];
                for (s32 n = 0; pModel && n < (range.countAndFlags & game::PreActorGroup::CountMask); n++) {
                    const game::ActorSlot& slot = *renderer.ppSlots[range.first + n];
                    f(*slot.pRecords[k.a[1]]->pInstance, slot, *pModel);
                }
            }
        };
        each([&](const gsys::ModelInstance& I, const game::ActorSlot&, const gsys::ModelUnit& model) { uses[&I] += model.pInstanceSet != nullptr; });
        each([&](const gsys::ModelInstance& I, const game::ActorSlot& slot, const gsys::ModelUnit& model) {
            if (model.pInstanceSet != nullptr) --uses[&I];
            name_floats(I, slot, model, context.pParents, uses[&I]);
        });
        for (const auto& [address, tolerance] : g_tolerances) floats(reinterpret_cast<const void*>(address), 1, 0.0f, tolerance);
    });
}
