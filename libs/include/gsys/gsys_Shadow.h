#pragma once

#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {

// ---- Shadow matrix helper ---------------------------------------------------

/// Row-major 4x4 projection multiplied by row-major 3x4 view (implicit [0, 0, 0, 1] bottom row).
nn::util::MatrixRowMajor4x4f MultiplyProjView(const nn::util::MatrixRowMajor4x4f& proj,
                                              const nn::util::MatrixRowMajor4x3f& view);

// ---- Sun-shadow cascade UBO words (shadow/shadow_cascade_words) -------------

struct ShadowCascadeWords {
    nn::util::MatrixRowMajor4x4f matrices[4] = {};  // +0x000
    nn::util::Float4 texel = {};                    // +0x100: (w, h, 1/w, 1/h)
    nn::util::Float4 splits = {};                   // +0x110
    nn::util::Float2 bias = {};                     // +0x120
};
static_assert(sizeof(ShadowCascadeWords) == 0x128);
static_assert(NN_OFFSETOF(ShadowCascadeWords, texel) == 0x100);
static_assert(NN_OFFSETOF(ShadowCascadeWords, splits) == 0x110);
static_assert(NN_OFFSETOF(ShadowCascadeWords, bias) == 0x120);

struct ShadowCascadeWordsInput {
    bool enabled = false;
    bool multiplyInverseView = false;
    s32 cascadeCount = 0;
    u32 recordCount = 0;
    const nn::util::MatrixRowMajor4x4f* pTexMatrices = nullptr;
    const f32* pCascadeNear = nullptr;  // at least cascadeCount + 1 floats
    f32 splitOffset = 0.0f;
    s32 mapWidth = 0;
    s32 mapHeight = 0;
    f32 shadowBias = 0.0f;
    nn::util::MatrixRowMajor4x3f view0Inverse{};
    nn::util::MatrixRowMajor4x4f defaultIdentity{};
    nn::util::Float4 defaultTexel{};
};

void CalcShadowCascadeWords(const ShadowCascadeWordsInput& in, ShadowCascadeWords& out);

// ---- Shadow body polygon clipping & box extents (shadow/shadow_body_clip) ---

struct ShadowBox {
    nn::util::Float3 min = {};
    nn::util::Float3 max = {};

    /// The eight corners: the min y face (min z: min x, max x; max z: max x, min x), then the max y face the same
    void GetCorners(nn::util::Float3 (&corners)[8]) const {
        corners[0] = {min.x, min.y, min.z};
        corners[1] = {max.x, min.y, min.z};
        corners[2] = {max.x, min.y, max.z};
        corners[3] = {min.x, min.y, max.z};
        corners[4] = {min.x, max.y, min.z};
        corners[5] = {max.x, max.y, min.z};
        corners[6] = {max.x, max.y, max.z};
        corners[7] = {min.x, max.y, max.z};
    }
};
static_assert(sizeof(ShadowBox) == 0x18);

/// A convex polygon of a shadow body (0x18 bytes, engine layout): a counted vertex array.
struct ShadowBodyPolygon {
    u32 capacity = 0;                      // +0x00: vertex slots (an index at or past it writes / reads slot 0)
    u32 reserved04 = 0;                    // +0x04
    nn::util::Float3* pVertices = nullptr; // +0x08
    s32 count = 0;                         // +0x10: vertices in use
    u32 reserved14 = 0;                    // +0x14

    /// Vertex i; like sead::Buffer::operator(), an index outside the buffer is slot 0.
    nn::util::Float3& At(s32 i) { return pVertices[static_cast<u32>(i) < capacity ? i : 0]; }
    const nn::util::Float3& At(s32 i) const { return pVertices[static_cast<u32>(i) < capacity ? i : 0]; }
    void PushBack(const nn::util::Float3& v) { At(count++) = v; }
};
static_assert(sizeof(ShadowBodyPolygon) == 0x18);
static_assert(NN_OFFSETOF(ShadowBodyPolygon, pVertices) == 0x8);
static_assert(NN_OFFSETOF(ShadowBodyPolygon, count) == 0x10);

/// A counted list of polygon pointers (0x18 bytes, engine layout).
struct ShadowBodyPolygonList {
    u32 capacity = 0;                      // +0x00: polygon slots (an index at or past it takes slot 0)
    u32 reserved04 = 0;                    // +0x04
    ShadowBodyPolygon** ppItems = nullptr; // +0x08
    s32 count = 0;                         // +0x10: polygons in use
    u32 reserved14 = 0;                    // +0x14

    /// Takes the next polygon (slot count), emptied: its vertices zeroed and its count 0.
    ShadowBodyPolygon* PushNew();

    /// Polygon slot i; an index outside the buffer is slot 0.
    ShadowBodyPolygon*& At(s32 i) { return ppItems[static_cast<u32>(i) < capacity ? i : 0]; }
    const ShadowBodyPolygon* At(s32 i) const { return ppItems[static_cast<u32>(i) < capacity ? i : 0]; }
};
static_assert(sizeof(ShadowBodyPolygonList) == 0x18);
static_assert(NN_OFFSETOF(ShadowBodyPolygonList, ppItems) == 0x8);
static_assert(NN_OFFSETOF(ShadowBodyPolygonList, count) == 0x10);

/// The convex body of a cascade record (0xb0 bytes, engine layout): the frustum slice's corners and faces, clipped by
/// planes into the other list of `lists` each time.
struct ShadowBody {
    ShadowBodyPolygonList segments{};      // +0x00: cut segments of a plane clip (2-vertex polygons), chained into the cap
    ShadowBodyPolygonList lists[2] = {};   // +0x18, +0x30: the current one is lists[current] (current >= 2: lists[0])
    u32 current = 0;                       // +0x48: index of the current list; a clip fills the other one, then flips
    nn::util::Float3 corners[8] = {};      // +0x4c: (-1,-1) (1,-1) (1,1) (-1,1) at the near z, then the far z
    f32 diameter = 0.0f;                   // +0xac: sqrt of the largest squared corner distance

    /// The current list (like sead::SafeArray, an index past the array is lists[0]) and the one a clip fills.
    ShadowBodyPolygonList& CurrentList() { return lists[current < 2 ? current : 0]; }
    const ShadowBodyPolygonList& CurrentList() const { return lists[current < 2 ? current : 0]; }
    ShadowBodyPolygonList& OtherList() { return lists[(current + 1) % 2]; }
};
static_assert(sizeof(ShadowBody) == 0xb0);
static_assert(NN_OFFSETOF(ShadowBody, lists) == 0x18);
static_assert(NN_OFFSETOF(ShadowBody, current) == 0x48);
static_assert(NN_OFFSETOF(ShadowBody, corners) == 0x4c);
static_assert(NN_OFFSETOF(ShadowBody, diameter) == 0xac);

nn::util::Float3 ProjectShadowPoint(const nn::util::MatrixRowMajor4x4f& m, const nn::util::Float3& p);

ShadowBox CalcShadowBoxLightExtent(const nn::util::MatrixRowMajor4x3f& lightView,
                                   const s32 cornerMin[3],
                                   const s32 cornerMax[3],
                                   const ShadowBox& box);

ShadowBox CalcShadowBoxProjectedExtent(const nn::util::MatrixRowMajor4x3f& lightView,
                                       const nn::util::MatrixRowMajor4x4f& lightProj,
                                       const ShadowBox& box);

s32 IntersectSegmentPlane(const nn::util::Float3& a,
                          const nn::util::Float3& b,
                          const nn::util::Float4& plane,
                          f32* pOutT);

void ClipShadowPolygon(ShadowBodyPolygon& out,
                       ShadowBodyPolygon& cut,
                       const ShadowBodyPolygon& in,
                       const nn::util::Float4& plane);

void ClipShadowBodyPlane(ShadowBody& body, f32 epsilon, const nn::util::Float4& plane);

}  // namespace gsys
