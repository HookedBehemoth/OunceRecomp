#include "nn/util/util_Trigonometric.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {
namespace {

constexpr f32 DegreeToRadian = 0.017453292f;

}  // namespace

// The scale, then the rotation about x, y and z (degrees), then the translation
nn::util::MatrixColumnMajor4x3f Emitter::CalcLocalMatrix() const {
    const nn::util::Float3& scale = GetScale();
    const nn::util::Float3 rotate = CalcRotate();
    const nn::util::Float3 translate = CalcTranslate();

    f32 sinX, cosX, sinY, cosY, sinZ, cosZ;
    nn::util::VectorSinCosEst(&sinX, &cosX, rotate.x * DegreeToRadian);
    nn::util::VectorSinCosEst(&sinY, &cosY, rotate.y * DegreeToRadian);
    nn::util::VectorSinCosEst(&sinZ, &cosZ, rotate.z * DegreeToRadian);

    nn::util::MatrixColumnMajor4x3f local;
    local.c[0] = {cosY * cosZ * scale.x, cosY * sinZ * scale.x, -sinY * scale.x, 0.0f};
    local.c[1] = {(sinY * cosZ * sinX - sinZ * cosX) * scale.y, (sinY * sinZ * sinX + cosZ * cosX) * scale.y,
                  cosY * sinX * scale.y, 0.0f};
    local.c[2] = {(sinY * cosZ * cosX + sinZ * sinX) * scale.z, (sinY * sinZ * cosX - cosZ * sinX) * scale.z,
                  cosY * cosX * scale.z, 0.0f};
    local.c[3] = {translate.x, translate.y, translate.z, 0.0f};
    return local;
}

}  // namespace nn::vfx
