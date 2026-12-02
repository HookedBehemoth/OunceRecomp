// nn::g3d::ModelObj, SkeletonObj, ShapeObj and MaterialObj: CalculateMemorySize and Initialize (g3d_ModelObj.cpp and the
// classes' own files) on the cases of emu.py, in place. Every byte is compared exactly but the Euler rotations: the argument with its parts'
// places, the objects, the whole of their memory (the bytes the engine leaves alone among it; apart only
// the nine bytes of a new skeleton that the engine does not write and libs makes zero), the result, and the
// calls in order (the visibility callbacks).
// The Euler rotations (the columns in a bone's state when the file's flags have bits 0x3000): the engine computes sine
// and cosine with fused steps, libs with separate ones. The turn k taken off an angle loses at most 2 pi k 2^-24, each of
// the polynomial's steps less than 2^-24, 10 in all with the ones outside: e = (2 pi |k| + 10) 2^-24 for a sine or a
// cosine. A word is a sum of two products of three: at most 6 e apart (e of the bone's largest angle). The fourth of a
// column is 0, either sign.
// Build and run: LIBS=1 hr/port/tests/run.sh g3d_model_obj [seed]
#include <algorithm>

#include "nn/g3d/g3d_ModelObj.h"
#include "port/tests/arena.h"

using namespace arena;
namespace g3d = nn::g3d;

namespace {
void on_bone(g3d::ModelObj* m, s32 i) { next(2, {u(m), static_cast<uint32_t>(i)}); }
void on_material(g3d::ModelObj* m, s32 i) { next(3, {u(m), static_cast<uint32_t>(i)}); }
void put_callback(uint64_t a, void (*f)(g3d::ModelObj*, s32)) {
    if (!at<uint64_t>(a)) return;
    g_saved.push_back({a, at<uint64_t>(a)});
    at<uint64_t>(a) = reinterpret_cast<uint64_t>(f);
}
/// A word of a bone's Euler rotation, within its bound
bool euler(const g3d::ResSkeleton& res, uint64_t states, uint32_t off) {
    if (!(res.flags & g3d::SkeletonObj::Flag_RotationMask) || kData + off < states) return false;
    const uint64_t bone = (kData + off - states) / sizeof(g3d::BoneBillboardState), place = (kData + off - states) % sizeof(g3d::BoneBillboardState);
    if (bone >= res.boneCount || place < 0x20 || place >= 0x50) return false;
    const auto& r = res.pBones[bone].rotation;
    const double angle = std::max({std::fabs(r.x), std::fabs(r.y), std::fabs(r.z)});
    const double e = (angle + 3.15 + 10) * 0x1p-24;   // (2 pi |k| <= angle + pi)
    return std::fabs(double(bf(g_want_word)) - double(at<float>(kData + off))) <= 6 * e;
}
/// The bytes of a new skeleton that the engine does not write (+0x0b..+0x0f, +0x4c..+0x4f); libs makes them zero
bool unwritten(const Case& k, uint32_t off) {
    if (k.kind == 2 && k.a.size() == 4) {
        const auto& arg = at<const g3d::SkeletonObj::InitializeArgument>(k.a[1]);
        return euler(*arg.pRes, k.a[2] + arg.localStates.offset, off);
    }
    if (k.kind != 1 || at<uint64_t>(k.a[1] + 8) != 0) return false;
    const auto& model = at<const g3d::ModelObj::InitializeArgument>(k.a[1]);
    g3d::SkeletonObj::InitializeArgument skeleton;
    skeleton.pRes = model.pRes->pSkeleton;
    skeleton.CalculateMemorySize();
    if (skeleton.pRes->boneCount && euler(*skeleton.pRes, k.a[2] + model.skeletonMemory.offset + skeleton.localStates.offset, off)) return true;
    const uint64_t place = kData + off - (k.a[2] + at<const g3d::ModelObj::InitializeArgument>(k.a[1]).skeletonObj.offset);
    if (place == 0x0c || place == 0x4c) return at<uint32_t>(kData + off) == 0;
    return place == 0x08 && at<uint32_t>(kData + off) == (g_want_word & 0xffffff);
}
/// The part's size, or its making
template <class T>
void part(const Case& k) {
    using Arg = typename T::InitializeArgument;
    if (at<uint64_t>(kData + 0x40) == 0) return at<Arg>(k.a[0]).CalculateMemorySize();
    const bool made = at<T>(k.a[0]).Initialize(at<const Arg>(k.a[1]), reinterpret_cast<void*>(k.a[2]), k.a[3]);
    if (made != (k.result & 1)) fail("result");
}
}  // namespace

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        switch (k.kind) {
        case 0: at<g3d::ModelObj::InitializeArgument>(k.a[0]).CalculateMemorySize(); break;
        case 1: {
            put_callback(k.a[0] + 0x68, on_bone);
            put_callback(k.a[0] + 0x70, on_material);
            const bool made = at<g3d::ModelObj>(k.a[0]).Initialize(at<const g3d::ModelObj::InitializeArgument>(k.a[1]), reinterpret_cast<void*>(k.a[2]), k.a[3]);
            if (made != (k.result & 1)) fail("result");
            break;
        }
        case 2: part<g3d::SkeletonObj>(k); break;
        case 3: part<g3d::ShapeObj>(k); break;
        case 4: part<g3d::MaterialObj>(k); break;
        }
    }, unwritten);
}
