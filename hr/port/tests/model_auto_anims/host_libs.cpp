// gsys::BindModelAutoAnims (gsys_ModelAnims.cpp) and the three animation objects of nn::g3d (g3d_AnimObj.cpp) on the cases
// of emu.py. The files, the objects and their memory are used in place and every word is compared exactly, the calls in
// order with their arguments. Apart: the objects' class and play function pointers (the function must be the same one of
// the two), and the bytes of a new object that the engine does not write and libs makes zero.
// PlayLoop by itself: the engine takes the whole turns off, and adds the rest, with fused steps, libs with separate ones.
// The turns' product is at most |frame| + |end|, the rest at most |start| + |end|, the result at most twice that; with a
// rounding (2^-24 of the value) for the product, two for the rest and two for the result the sum of the differences is
// below 2^-21 (|frame| + |start| + |end|). PlayOnce is exact, and so are the random starts (never past the end).
// Not run here: the objects' calculation and apply (test model_anim_objs), the first step (test cull_shapes).
// Build and run: LIBS=1 hr/port/tests/run.sh model_auto_anims [seed]
#include <cmath>
#include <vector>

#include "gsys/gsys_ModelAnims.h"
#include "gsys/gsys_ModelItems.h"
#include "port/tests/arena.h"

using namespace arena;
using namespace gsys;

namespace {
constexpr uint64_t kOnce = 0x814fb980, kLoop = 0x814fb9a0;   // the engine's
uint64_t g_unit, g_controller, g_random;
std::vector<uint64_t> g_anims;
struct HostUnit final : CullModelUnit {} g_model;
}  // namespace

namespace nn::g3d::detail {
void InitSkeletalResult(SkeletalAnimObj& a, const ResSkeleton* s) { next(3, {u(&a), u(s)}); }
void CalculateSkeletalResult(SkeletalAnimObj&) { std::abort(); }
void ApplySkeletalResult(const SkeletalAnimObj&, ModelObj&) { std::abort(); }
}  // namespace nn::g3d::detail
namespace agl {
f32 ResAnimCurve::EvalFloat(CurveCache&, f32) const { std::abort(); }   // (not called)
}  // namespace agl
namespace gsys {
sead::Random& GetAnimRandom() { return at<sead::Random>(g_random); }
void* AllocSetupMemory(void* a, u64 size, s32 align) { return reinterpret_cast<void*>(next(1, {u(a), size, u32(align)})[3]); }
void StepModelAnim(CullModelUnit& m, ShapeCullContext& ctx) {
    if (&m != &g_model) fail("model");
    next(2, {g_controller, g_unit, fb(ctx.timeStep)});
}
// (the cull's functions: not called)
void UpdateModelShapeSpheres(CullModelUnit&) { std::abort(); }
void UpdateModelUnits(CullModelUnit&, const BlocksGlobals&) { std::abort(); }
void UpdateModelBlocks(CullModelUnit&, const ModelView*, s32, const BlocksGlobals&, ModelEvent&) { std::abort(); }
u32 CullModelCubeFaces(ModelUnit&, ModelCubeFaceSet&, bool) { std::abort(); }
u32 CallModelInstancesView(u32, const ModelInstanceCullArgs&, const LodGlobals&, const ModelInstanceCullGlobals&, const QueryGlobals&) { std::abort(); }
u32 CallModelViews(u32, CullModelUnit&, ModelView*, s32, ModelViewRecord*, CullCalc*, u32, u64, s32, const ViewsGlobals&) { std::abort(); }
}  // namespace gsys

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        g_anims.clear();
        if (k.kind != 0) {
            const float f = bf(k.a[1]), start = bf(k.a[2]), end = bf(k.a[3]), want = bf(k.result);
            const float got = k.kind == 1 ? nn::g3d::PlayOnce(f, start, end, 0) : nn::g3d::PlayLoop(f, start, end, 0);
            const double bound = k.kind == 1 ? 0 : 0x1p-21 * (std::fabs(double(f)) + std::fabs(double(start)) + std::fabs(double(end)));
            if (!(std::fabs(double(got) - double(want)) <= bound)) fail("frame");
            return;
        }
        g_controller = k.a[0], g_unit = k.a[2], g_random = at<uint64_t>(kData + 0x40);
        AnimController c;
        BindModelAutoAnims(c, at<ModelAutoAnims>(k.a[1]), g_model, at<nn::g3d::ModelObj>(g_unit + 0xd8),
                           *at<const nn::g3d::ResModel*>(kData + 0x48), reinterpret_cast<void*>(k.a[3]));
        if (c.pOwner == &g_model) at<uint64_t>(g_controller + 8) = g_unit;
        const auto list = [](uint64_t a, s32 count, s32 capacity, AnimItem** pp) {
            at<s32>(a) = count, at<s32>(a + 4) = capacity, at<AnimItem**>(a + 8) = pp;
        };
        list(g_controller + 0x10, c.list0Count, c.list0Capacity, c.ppList0);
        list(g_controller + 0x20, c.list1Count, c.list1Capacity, c.ppList1);
        list(g_controller + 0x30, c.list2Count, c.list2Capacity, c.ppList2);
        // (the objects: every allocation of one of the three sizes whose first word is an object's class)
        for (const Entry& e : g_log) {
            if (e.tag != 1 || (e.w[1] != 0x90 && e.w[1] != 0xa0 && e.w[1] != 0x80) || e.w[2] != 8) continue;
            if (at<uint64_t>(e.w[3] + 8) == e.w[3] + 0x10) g_anims.push_back(e.w[3]);
        }
        for (uint64_t a : g_anims) {
            uint64_t& f = at<uint64_t>(a + 0x20);
            f = f == u(reinterpret_cast<void*>(nn::g3d::PlayLoop)) ? kLoop : f == u(reinterpret_cast<void*>(nn::g3d::PlayOnce)) ? kOnce : 0;
        }
    }, [](const Case&, uint32_t off) {
        for (uint64_t a : g_anims) {
            const uint64_t place = kData + off - a;
            if (place < 8) return true;   // the class
            if (place == 0x44) return at<uint32_t>(a + place) == 0;
            if (place == 0x60) return at<uint32_t>(a + place) == (g_want_word & 0xffff00ff);
        }
        return false;
    });
}
