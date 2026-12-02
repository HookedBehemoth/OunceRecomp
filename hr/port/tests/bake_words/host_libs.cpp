// The libs side of the bake words: gsys::ModelInstance::SetBakeWords (kinds 2 and 3: the reset writes the default words)
// and gsys::BakeEntry::BuildWords, on emu.py's cases (arena.h). The words are compared exactly.
#include "port/tests/arena.h"

#include "gsys/gsys_BakeEntry.h"
#include "gsys/gsys_ModelViews.h"
#include "nn/g3d/g3d_ShapeObj.h"

using namespace arena;

namespace gsys {
bool CheckBakeMaterials(const BakeData& data, const BakeModelObject* pObject, const BakeModelId& id, const BakeOptionTable&) {
    return next(1, {u(&data), u(pObject), u(&id)})[3] != 0;
}
u32 GetMemoryPoolFlags(const agl::detail::MemoryPool& p) { return at<uint32_t>(u(&p) + 0x108); }
void FlushMappedRange(const agl::detail::MemoryPool& p, u64 offset, u64 size) { next(kTagFlush, {u(&p), offset, size}); }
}  // namespace gsys

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        if (k.kind == 1) {
            const gsys::BakeOptionTable options;
            at<gsys::BakeEntry>(k.a[0]).BuildWords(at<gsys::BakeWords>(k.a[1]), reinterpret_cast<const gsys::BakeModelObject*>(k.a[2]),
                                                   k.a[3] != 0, options, k.a[4] != 0);
            return;
        }
        auto& instance = at<gsys::ModelInstance>(k.a[0]);
        block(instance.pUniformBlock);
        nn::g3d::ShapeMemberTable table;
        table.offset[nn::g3d::ShapeMemberTable::Member_Rows] = static_cast<uint32_t>(k.a[3]);
        instance.SetBakeWords(k.kind == 2 ? at<gsys::BakeWords>(k.a[1]) : gsys::BakeWords{}, static_cast<s32>(k.a[2]), table);
    });
}
