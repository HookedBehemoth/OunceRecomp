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
};
static_assert(sizeof(ShadowBox) == 0x18);

struct ShadowBodyPolygon {
    u32 capacity = 0;
    s32 count = 0;
    nn::util::Float3* pVertices = nullptr;
};

struct ShadowBodyPolygonList {
    u32 capacity = 0;
    s32 count = 0;
    ShadowBodyPolygon** ppItems = nullptr;
};

struct ShadowBody {
    ShadowBodyPolygonList segments{};
    ShadowBodyPolygonList lists[2] = {};
    u32 current = 0;
};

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
