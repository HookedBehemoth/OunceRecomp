#pragma once

#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_RenderTarget.h"
#include "agl/agl_TextureSampling.h"
#include "gsys/gsys_Env.h"

namespace gsys {

/// A picture of models that is asked for (its first part)
struct SnapshotRequest {
    u8 reserved000[8] = {};
    u8 isDrawn = 0;                              // +0x008
    u8 reserved009[7] = {};
    agl::DynamicTexture* pTarget = nullptr;      // +0x010: drawn into
    agl::DynamicTexture* pShown = nullptr;       // +0x018: shows the target's memory afterwards
    u8 reserved020[0x34] = {};
    f32 clearColor[4] = {};                      // +0x054
    u8 reserved064[0x170 - 0x64] = {};
    u8 listNode[0x90] = {};                      // +0x170
    u8 isRepeated = 0;                           // +0x200: 1
    u8 reserved201 = 0;
    u8 isCopied = 0;                             // +0x202: 1: drawn into a texture of its own, then copied
    u8 isPending = 0;                            // +0x203
};
static_assert(NN_OFFSETOF(SnapshotRequest, pTarget) == 0x10);
static_assert(NN_OFFSETOF(SnapshotRequest, clearColor) == 0x54);
static_assert(NN_OFFSETOF(SnapshotRequest, listNode) == 0x170);
static_assert(NN_OFFSETOF(SnapshotRequest, isPending) == 0x203);

/// The drawing of those pictures (the pipeline's object +0x3b68, whose first part PipelineObject3b68 is)
struct SnapshotModels {
    /// The picture with its colors spread to the pixels around the models
    struct Spread {
        u8 reserved000[8] = {};
        u8 target[0x108] = {};                   // +0x008: a color target
        agl::RenderBuffer buffer;                // +0x110
        agl::TextureSamplerData sampler;         // +0x178: shows the result

        void Draw(agl::DrawHolder& holder, const agl::DynamicTexture& to, const agl::DynamicTexture& from);
    };
    static_assert(NN_OFFSETOF(Spread, buffer) == 0x110);
    static_assert(NN_OFFSETOF(Spread, sampler) == 0x178);

    /// pass_snapshot_models
    void Draw(agl::DrawHolder& holder, RmViewRecord& view);

    u8 reserved000[0x18] = {};
    u8 doneList[0x30] = {};                      // +0x0018
    RenderQueue* pOpaque = nullptr;              // +0x0048
    RenderQueue* pTranslucent = nullptr;         // +0x0050
    SnapshotRequest* pRequest = nullptr;         // +0x0058: null: none
    u8 reserved060[0x160] = {};
    u8 colorTarget[0x108] = {};                  // +0x01c0
    u8 depthTarget[0x108] = {};                  // +0x02c8
    agl::RenderBuffer buffer;                    // +0x03d0
    u8 reducedTarget[0x108] = {};                // +0x0438
    agl::RenderBuffer reducedBuffer;             // +0x0540
    u8 reserved5a8 = 0;
    u8 drawsProbeObjects = 0;                    // +0x05a9: 1
    u8 reserved5aa[0xb80 - 0x5aa] = {};
    u8 probeObjects[0x35f8 - 0xb80] = {};        // +0x0b80
    Spread spread;                               // +0x35f8

private:
    void DrawModels(agl::DrawHolder& holder, RmViewRecord& view, const agl::DynamicTexture& color, const agl::DynamicTexture& depth);
    void Reduce(agl::DrawHolder& holder, const agl::DynamicTexture& color, const agl::DynamicTexture& target);
};
static_assert(NN_OFFSETOF(SnapshotModels, pRequest) == 0x58);
static_assert(NN_OFFSETOF(SnapshotModels, colorTarget) == 0x1c0);
static_assert(NN_OFFSETOF(SnapshotModels, buffer) == 0x3d0);
static_assert(NN_OFFSETOF(SnapshotModels, reducedBuffer) == 0x540);
static_assert(NN_OFFSETOF(SnapshotModels, drawsProbeObjects) == 0x5a9);
static_assert(NN_OFFSETOF(SnapshotModels, probeObjects) == 0xb80);
static_assert(NN_OFFSETOF(SnapshotModels, spread) == 0x35f8);

}  // namespace gsys
