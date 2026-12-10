
#include "nn/util/util_Hash.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Matrix.h"
#include "nn/vfx/vfx_Renderer.h"

namespace nn::vfx {

// f_8027d040
void ViewParam::Build(s32 width, s32 height, const nn::util::MatrixColumnMajor4x3f& viewMatrix,
                      const nn::util::MatrixColumnMajor4x4f& projectionMatrix, f32 nearValue, f32 farValue) {
    nn::util::MatrixConvert(&view, viewMatrix);

    nn::util::MatrixColumnMajor4x3f inverse;
    nn::util::MatrixInverse(&inverse, viewMatrix);
    nn::util::MatrixConvert(&inverseView, inverse);

    projection = projectionMatrix;
    nn::util::MatrixMultiply(&viewProjection, projectionMatrix, viewMatrix);
    nn::util::MatrixInverse(&inverseProjection, projection);
    nn::util::MatrixInverse(&inverseViewProjection, viewProjection);

    nn::util::MatrixColumnMajor4x3f rotation = viewMatrix;
    rotation.c[3] = {0.0f, 0.0f, 0.0f, 0.0f};
    nn::util::MatrixInverse(&inverse, rotation);
    nn::util::MatrixConvert(&inverseViewRotation, inverse);

    eyePosition.x = inverseView.c[3].x;
    eyePosition.y = inverseView.c[3].y;
    eyePosition.z = inverseView.c[3].z;

    // the view's -z axis in world space: minus the view's row 2
    const f32 dirX = -view.c[0].z;
    const f32 dirY = -view.c[1].z;
    const f32 dirZ = -view.c[2].z;
    const f32 lengthSquared = (dirZ * dirZ + dirX * dirX) + dirY * dirY;
    if (lengthSquared == 0.0f) {
        viewDirection = {0.0f, 0.0f, 0.0f};
    } else {
        const f32 inverseLength = 1.0f / nn::util::math::sqrt(lengthSquared);
        viewDirection = {dirX * inverseLength, dirY * inverseLength, dirZ * inverseLength};
    }

    viewportWidth = width;
    viewportHeight = height;
    aspect = static_cast<f32>(width) / static_cast<f32>(height);
    nearPlane = nearValue;
    farPlane = farValue;

    blockHash = nn::util::CalculateFarmHash64(this, NN_OFFSETOF(ViewParam, blockHash));
}

// f_8027cde0
void ViewParam::Finish(f32 scaleValue, f32 fovYValue) {
    scale = scaleValue;
    fovY = fovYValue;
    blockHash = nn::util::CalculateFarmHash64(this, NN_OFFSETOF(ViewParam, blockHash));
}

}  // namespace nn::vfx
