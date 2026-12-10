// An object added to a view's light clusters.

#include "agl/agl_ViewFrustumCluster.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"

namespace agl {

namespace {

constexpr f32 kEpsilon = 1.1920929e-7f;
constexpr f32 kMmPerMetre = 1000.0f;

// A point in view space (view44 is the view matrix transposed)
nn::util::Float3 ToView(const nn::util::MatrixRowMajor4x4f& view44, const nn::util::Float4& p) {
    const auto& m = view44.m;
    const auto column = [&](s32 c) {
        return m[3][c] + nn::util::math::fma(m[2][c], p.z, nn::util::math::fma(m[1][c], p.y, m[0][c] * p.x));
    };
    return {column(0), column(1), column(2)};
}

bool IsInside(const sead::Frustum& frustum, const nn::util::Float3& center, f32 radius) {
    const f32 depth = -center.z;
    if (frustum.nearZ - radius > depth) return false;
    if (frustum.farZ < depth - radius) return false;
    for (const nn::util::Float4& plane : frustum.sidePlanes) {
        const f32 distance = nn::util::math::fma(plane.z, center.z, nn::util::math::fma(plane.y, center.y, plane.x * center.x)) - plane.w;
        if (distance >= radius) return false;
    }
    return true;
}

u32 ToMm(f32 depth) {
    return static_cast<u32>(nn::util::Max(depth, 0.0f) * kMmPerMetre);
}

}  // namespace

void ViewFrustumCluster::AddObject(u32 type, u32 index, const nn::util::Float4& sphere, bool hasPosition) {
    const u32 required = ViewFrustumClusterFlag::kAddObjects;
    if ((flags & required) != required) return;
    const f32 radius = sphere.w;
    if (radius < kEpsilon) return;

    f32 viewZ = kEpsilon;
    if (hasPosition) {
        const nn::util::Float3 center = ToView(frustum.view44, sphere);
        if (!IsInside(frustum, center, radius)) return;
        viewZ = center.z;
    }

    // (several threads add at once)
    const u32 slot = nn::os::AtomicRef<u32>(pCounters[type < counterCount ? type : 0]).fetch_add(1);
    auto* pIndices = reinterpret_cast<u32*>(indexBlock.GetMemberData(0));
    pIndices[type * kMaxObjects + slot] = index;

    nn::os::AtomicRef<u32> nearest(depthMinMm), farthest(depthMaxMm);
    const u32 begin = ToMm(-viewZ - radius), end = ToMm(radius - viewZ) + 1;
    for (u32 seen = nearest.load(); begin < seen && !nearest.compare_exchange_weak(seen, begin);) {}
    for (u32 seen = farthest.load(); end > seen && !farthest.compare_exchange_weak(seen, end);) {}
}

}  // namespace agl
