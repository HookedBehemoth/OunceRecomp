#include "gsys/gsys_VfxViewBlock.h"

#include <cmath>
#include <limits>

#include "agl/agl_DrawContext.h"
#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_HeightMap.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Matrix.h"

namespace gsys {

namespace {

/// A camera that moves further than this in one 60 Hz frame has jumped
constexpr f32 kCameraJumpDistance = 0.5f;

void SetLightSet(VfxViewBlock& block, const RmViewShadowWords& lightSet) {
    block.lightDirection = {lightSet.direction.x, lightSet.direction.y, lightSet.direction.z, lightSet.unk0c};
    block.lightColor = {lightSet.color.x, lightSet.color.y, lightSet.color.z, lightSet.unk2c};
    block.unk50 = {lightSet.unk10.x, lightSet.unk10.y, lightSet.unk10.z, lightSet.unk1c};
    block.unk60 = lightSet.unk30;
    block.shadowScale = lightSet.scale;
    block.shadowOffset = lightSet.offset;
    block.unk78 = lightSet.unk48;
    block.unk7c = lightSet.unk4c;
}

/// Takes the points queued so far and keeps the two nearest to the block's centre
void TakeNearestPoints(VfxViewBlock& block, PointerRing<const nn::util::Float4>& points) {
    const s32 count = static_cast<s32>(static_cast<u32>(points.writePosition) - static_cast<u32>(points.readPosition));
    f32 nearest = std::numeric_limits<f32>::max();
    f32 second = std::numeric_limits<f32>::max();
    for (s32 i = 0; i < count; ++i) {
        const nn::util::Float4* pPoint = points.TakeOldest();
        if (pPoint == nullptr) continue;
        const f32 x = pPoint->x - block.centre.x;
        const f32 y = pPoint->y - block.centre.y;
        const f32 z = pPoint->z - block.centre.z;
        const f32 distance = x * x + y * y + z * z;   // (squared)
        if (distance < nearest) {
            second = nearest;
            block.secondNearestPoint = block.nearestPoint;
            nearest = distance;
            block.nearestPoint = *pPoint;
        } else if (distance < second) {
            second = distance;
            block.secondNearestPoint = *pPoint;
        }
    }
}

/// The world to view matrix with the camera moved to a position
nn::util::MatrixRowMajor4x3f CalcViewAt(const EnvCameraRecord& camera, const nn::util::Float3& position) {
    nn::util::MatrixRowMajor4x3f world = camera.worldMatrix;
    world.m[0][3] = position.x;
    world.m[1][3] = position.y;
    world.m[2][3] = position.z;
    nn::util::MatrixRowMajor4x3f view = world;   // (kept when there is no inverse)
    nn::util::MatrixInverse(&view, world);
    return view;
}

nn::util::Float4 Scale(const nn::util::Float3& color, f32 scale) {
    return {color.x * scale, color.y * scale, color.z * scale, 0.0f};
}

void SetStageWords(VfxViewBlock& block, f32 y, const HeightMapGlobals& globals) {
    GameBancParamResource* pResource = AcquireStageResource(*globals.pStageOwner);
    if (pResource == nullptr) return;
    const GameBancParam& stage = *pResource->pParam;
    const auto& heightMap = *static_cast<const HeightMapParam*>(stage.GetHeightMapParam());
    CalcHeightMapLayerWords(y, block.heightMapParam0, block.heightMapParam1, heightMap, globals);
    if (heightMap.GetName()[0] != '\0') {
        block.stageScale = CalcStageScale(stage, static_cast<f32>(heightMap.GetLayers().GetTotalCount()));
    }
    ReleaseStageResource(pResource, globals.pReleaseQueue);
}

}  // namespace

void VfxGsysState::UpdateMatrixHistory(VfxViewBlock& block, const EnvCameraRecord& camera, f32 frameStep) {
    const nn::util::Float3 position = {camera.worldMatrix.m[0][3], camera.worldMatrix.m[1][3],
                                       camera.worldMatrix.m[2][3]};
    const nn::util::Float3 previous = previousCameraPosition;
    const f32 x = position.x - previous.x;
    const f32 y = position.y - previous.y;
    const f32 z = position.z - previous.z;
    previousCameraPosition = position;

    const nn::util::MatrixRowMajor4x4f& projection = camera.camera.projection;
    const bool jumped = std::sqrt(x * x + y * y + z * z) / frameStep > kCameraJumpDistance;
    block.previousViewProjection = previousViewProjection;
    nn::util::MatrixMultiply(&previousViewProjection, projection, camera.viewMatrix);
    if (jumped) {
        block.previousViewProjection = previousViewProjection;
        block.translatedViewProjection = previousViewProjection;
    } else {
        nn::util::MatrixMultiply(&block.translatedViewProjection, projection, CalcViewAt(camera, previous));
    }
    translatedViewProjection = block.translatedViewProjection;
}

void VfxGsysState::UpdateViewBlock(u32 viewIndex, const RmViewShadowWords* pLightSet, const EnvView& view,
                                   const EnvUpdateGlobals& globals) {
    agl::UniformBlock& uniformBlock = pViewBlocks[viewIndex < viewBlockCount ? viewIndex : 0];
    uniformBlock.FlipCopy();

    VfxViewBlock block;
    if (pLightSet != nullptr) SetLightSet(block, *pLightSet);

    block.centre = centre;
    TakeNearestPoints(block, points);
    block.velocity = velocity;
    const f32 horizontal = velocity.x * velocity.x + velocity.z * velocity.z;
    block.horizontalSpeed = std::sqrt(horizontal);
    block.speed = std::sqrt(horizontal + velocity.y * velocity.y);
    block.unk30 = unk3e4;

    UpdateMatrixHistory(block, view.pCameras[0], GetFrameStep(*globals.pFrameTimer));
    block.unk80 = unkEea4;
    block.unk1b0[0] = globals.pVfxManager->unk1a68[0];
    block.unk1b0[1] = globals.pVfxManager->unk1a68[1];
    block.scaledColorA = Scale(unk478, unk46c);
    block.scaledColorB = Scale(unk478, unk470);
    block.unk1a0 = unk4e4;
    SetStageWords(block, centre.y, {globals.pFlagTable, globals.pObject878, globals.pStageOwner, globals.pReleaseQueue});

    nn::util::CopyMemory(uniformBlock.GetMemberAddress(0), &block, sizeof(block));
}

}  // namespace gsys
