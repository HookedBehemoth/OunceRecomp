// The libs side of the pre-actors' baked lighting: game::PreActorBakes::BeginFrame, Update and EndFrame (game_PreActorBakes.cpp) on
// emu.py's cases (arena.h). Compared exactly: the calls in order and every word, but the probe point's position by tolerance
// (the engine fuses its multiply-adds). A pool entry's padding (+0x14) is passed over: the engine leaves it.
#include "port/tests/arena.h"

#include "game/game_PreActorBakes.h"

using namespace arena;

namespace {
struct Data final : gsys::BakeData {
    bool IsLoaded() const override { return true; }
    void unkSlot08() const override {}
    void unkSlot10() const override {}
    void unkSlot18() const override {}
    s32 GetElementCount() const override { return 0; }
    const gsys::BakeDataElement* GetElement(s32) const override { return nullptr; }
    s32 GetLevel() const override { return 0; }
    void unkSlot38() const override {}
    void unkSlot40() const override {}
    void unkSlot48() const override {}
    void unkSlot50() const override {}
    void AddReference() const override {}
    void RemoveReference() const override { next(6, {u(this)}); }
};
struct Points final : game::BakeProbePoints {
    void unkSlot00() override {}
    void unkSlot08() override {}
    u32 Allocate() override { return static_cast<u32>(next(7, {u(this)})[1]); }
    void SetPosition(u32 point, const nn::util::Float3& p) override { next(8, {u(this), point, fb(p.x), fb(p.y), fb(p.z)}, 0x1c); }
    void Free(u32 point) override { next(9, {u(this), point}); }
};
const Data g_data_object;
const Points g_points_object;
}  // namespace

namespace nn::os {
void LockMutex(MutexType* p) { next(1, {u(p)}); }
void UnlockMutex(MutexType* p) { next(2, {u(p)}); }
}  // namespace nn::os
namespace gsys {
bool CheckBakeMaterials(const BakeData&, const BakeModelObject*, const BakeModelId&, const BakeOptionTable&) { return false; }
const BakeOption* FindEnabledBakeOption(const BakeDataElement&, const BakeOptionTable&) { return nullptr; }
u32 GetMemoryPoolFlags(const agl::detail::MemoryPool& p) { return at<uint32_t>(u(&p) + 0x108); }
void FlushMappedRange(const agl::detail::MemoryPool& p, u64 offset, u64 size) { next(kTagFlush, {u(&p), offset, size}); }
bool BakeFileList::Bind(BakeEntry& entry, const BakeModelObject*, const BakeOptionTable&, bool) {
    const bool bound = next(3, {u(this), u(&entry)})[2] != 0;
    // (the file it finds: the case's only one, at a fixed place)
    if (bound) entry.pData = &at<BakeData>(at<uint64_t>(kData + 0x20));
    return bound;
}
bool BakeFileList::IsBindOutdated(const BakeEntry& entry, const BakeModelObject*, const BakeOptionTable&) {
    return next(4, {u(this)})[2] != 0;
}
}  // namespace gsys
namespace game {
gsys::BakeKey MakeBakeKey(u64 id, u32 number) {
    const uint64_t* w = next(5, {id, number});
    return {w[2], static_cast<u32>(w[3])};
}
bool PreActorProbeFilter::IsAccepted(const gsys::BakeModelObject* pModel) { return next(10, {u(this), u(pModel)})[2] != 0; }
}  // namespace game

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        auto& bakes = at<game::PreActorBakes>(k.a[0]);
        if (k.kind == 2) {
            bakes.BeginFrame(static_cast<u32>(k.a[1]));
            return;
        }
        auto& system = at<game::BakeSystem>(k.kind == 1 ? k.a[1] : at<uint64_t>(kData + 0x10));
        const bool flag = k.kind == 1 ? k.a[4] != 0 : at<u32>(kData + 0x18) != 0;
        const gsys::BakeOptionTable options;
        nn::g3d::ShapeMemberTable table;
        table.offset[nn::g3d::ShapeMemberTable::Member_Rows] = k.kind == 1 ? 0 : at<u32>(kData + 0x1c);
        const game::PreActorBakeGlobals globals{system, options, table, flag};
        put_vtable(at<uint64_t>(kData + 0x20), &g_data_object);
        for (game::BakeProbePoints* p : {system.pPoints, system.pDefaultPoints})
            if (p) put_vtable(u(p), &g_points_object);
        static const game::PreActorProbeFilter filter;
        put_vtable(u(&bakes.probeFilter), &filter);
        if (k.kind == 1) {
            bakes.EndFrame(globals);
            return;
        }
        auto* pInstance = reinterpret_cast<gsys::ModelInstance*>(k.a[3]);
        if (pInstance) block(pInstance->pUniformBlock);
        bakes.Update(static_cast<u32>(k.a[1]), reinterpret_cast<game::ActorSlot*>(k.a[2]), pInstance,
                     reinterpret_cast<const gsys::BakeModelObject*>(k.a[4]), globals);
    }, [](const Case& k, uint32_t off) {
        const uint64_t first = u(at<game::PreActorBakes>(k.a[0]).pool.pEntries) - kData;
        return off >= first && off < first + 3 * sizeof(gsys::BakeEntry) && (off - first) % sizeof(gsys::BakeEntry) == 0x14;
    });
}
