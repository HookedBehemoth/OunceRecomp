// nn::g3d's SkeletalAnimObj (its binds), MaterialAnimObj and BoneVisibilityAnimObj (binds, clear, calculate, apply) of
// g3d_AnimObj.cpp, with ModelObj::FindMaterialIndex / SetBoneVisible / SetMaterialVisible and MaterialObj::EditParam /
// SetTexture, on the cases of emu.py, in place. Every word, the binds' results and the calls in order with their arguments
// are compared exactly (nothing is computed in floats). A curve evaluated without a kept place must get an empty one.
// Apart: nothing in memory; the curves' own evaluation is a stub (integer: test anim_curve_int; float: not ported).
// Build and run: LIBS=1 hr/port/tests/run.sh model_anim_objs [seed]
#include "nn/g3d/g3d_AnimObj.h"
#include "port/tests/arena.h"

using namespace arena;
using namespace nn::g3d;

namespace {
uint64_t own(const void* p) { return in(u(p)) ? u(p) : 0; }
uint64_t curve(uint32_t tag, const agl::ResAnimCurve* pCurve, agl::CurveCache& cache, f32 frame) {
    const uint64_t* w = next(tag, {fb(frame), u(pCurve), own(&cache), fb(cache.start), cache.valid});
    if (own(&cache)) cache.start = 8.0f, cache.valid = 1;
    return w[5];
}
void on_bone(ModelObj* m, s32 i) { next(4, {u(m), u32(i)}); }
void on_material(ModelObj* m, s32 i) { next(5, {u(m), u32(i)}); }
void on_texture(MaterialObj* m, s32 i) { next(6, {u(m), u32(i)}); }
template <class F> void put_callback(uint64_t a, F* f) {
    if (!at<uint64_t>(a)) return;
    g_saved.push_back({a, at<uint64_t>(a)});
    at<uint64_t>(a) = reinterpret_cast<uint64_t>(f);
}
}  // namespace
namespace agl {
s32 ResAnimCurve::EvalInt(CurveCache& c, f32 f) const { return s32(curve(2, this, c, f)); }
f32 ResAnimCurve::EvalFloat(CurveCache& c, f32 f) const { return bf(curve(3, this, c, f)); }
}  // namespace agl
namespace nn::g3d::detail {
void InitSkeletalResult(SkeletalAnimObj& a, const ResSkeleton* s) { next(1, {u(&a), u(s)}); }
void CalculateSkeletalResult(SkeletalAnimObj&) { std::abort(); }
void ApplySkeletalResult(const SkeletalAnimObj&, ModelObj&) { std::abort(); }
}  // namespace nn::g3d::detail

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        const uint64_t a = k.a[0], b = k.a.size() > 1 ? k.a[1] : 0;
        const auto result = [&](u32 r) { if (r != u32(k.result)) fail("result"); };
        if (k.kind == 4 || k.kind == 7) {
            put_callback(b + 0x70, on_material);
            const uint64_t objs = at<uint64_t>(b + 0x30), ptrs = at<uint64_t>(b + 0x38);
            for (int m = 0; m < at<uint16_t>(b + 0x1e); m++) {
                put_callback(objs + 0x80 * m + 0x78, on_texture);
                const uint64_t o = ptrs ? at<uint64_t>(ptrs + 8 * m) : 0;
                if (o && (o < objs || o >= objs + 0x80 * at<uint16_t>(b + 0x1e))) put_callback(o + 0x78, on_texture);
            }
        }
        if (k.kind == 12) put_callback(b + 0x68, on_bone);
        auto& skeletal = at<SkeletalAnimObj>(a);
        auto& material = at<MaterialAnimObj>(a);
        auto& visibility = at<BoneVisibilityAnimObj>(a);
        static const struct HostVisibility final : BoneVisibilityAnimObj {} host_visibility;
        static const struct HostMaterial final : MaterialAnimObj {} host_material;
        if (k.kind >= 8) put_vtable(a, &host_visibility);
        else if (k.kind >= 3) put_vtable(a, &host_material);
        auto& res = at<const ResModel>(b);
        auto& model = at<ModelObj>(b);
        switch (k.kind) {
        case 0: result(skeletal.SkeletalAnimObj::Bind(res)); break;
        case 1: result(skeletal.SkeletalAnimObj::BindModel(model)); break;
        case 2: skeletal.SkeletalAnimObj::BindFast(res); break;
        case 3: result(material.Bind(res)); break;
        case 4: result(material.BindModel(model)); break;
        case 5: material.BindFast(res); break;
        case 6: material.Calculate(); break;
        case 7: material.ApplyTo(model); break;
        case 8: result(visibility.Bind(res)); break;
        case 9: result(visibility.BindModel(model)); break;
        case 10: visibility.BindFast(res); break;
        case 11: visibility.Calculate(); break;
        case 12: visibility.ApplyTo(model); break;
        case 13: visibility.ClearResult(); break;
        }
    });
}
