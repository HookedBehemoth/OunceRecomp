#include "nn/util/util_Trigonometric.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {
namespace {

constexpr f32 DegreeToRadian = 0.017453292f;

}  // namespace

// The rotation about x, y and z (degrees), then the translation. The engine adds a zero to the two products: a -0 becomes 0.
nn::util::MatrixColumnMajor4x3f Emitter::CalcLocalUnitMatrix() const {
    const nn::util::Float3 rotate = CalcRotate();
    const nn::util::Float3 translate = CalcTranslate();

    f32 sinX, cosX, sinY, cosY, sinZ, cosZ;
    nn::util::VectorSinCosEst(&sinX, &cosX, rotate.x * DegreeToRadian);
    nn::util::VectorSinCosEst(&sinY, &cosY, rotate.y * DegreeToRadian);
    nn::util::VectorSinCosEst(&sinZ, &cosZ, rotate.z * DegreeToRadian);

    nn::util::MatrixColumnMajor4x3f unit;
    unit.c[0] = {cosY * cosZ, cosY * sinZ, -sinY, 0.0f};
    unit.c[1] = {sinY * cosZ * sinX - sinZ * cosX, sinY * sinZ * sinX + cosZ * cosX, cosY * sinX + 0.0f, 0.0f};
    unit.c[2] = {sinY * cosZ * cosX + sinZ * sinX, sinY * sinZ * cosX - cosZ * sinX, cosY * cosX + 0.0f, 0.0f};
    unit.c[3] = {translate.x, translate.y, translate.z, 0.0f};
    return unit;
}

// The scale, then CalcLocalUnitMatrix
nn::util::MatrixColumnMajor4x3f Emitter::CalcLocalMatrix() const {
    const nn::util::Float3& scale = GetScale();
    nn::util::MatrixColumnMajor4x3f local = CalcLocalUnitMatrix();
    const f32 scales[] = {scale.x, scale.y, scale.z};
    for (s32 i = 0; i < 3; ++i) {
        local.c[i] = {local.c[i].x * scales[i], local.c[i].y * scales[i], local.c[i].z * scales[i], 0.0f};
    }
    return local;
}

}  // namespace nn::vfx
