#include "sead/sead_Camera.h"

#include "nn/util/util_Matrix.h"
#include "nn/util/util_Vector.h"

namespace sead {

nn::util::Float3 Camera::getWorldPosByMatrix() const {
    // The view matrix is [R | -R p]: p = -R^T t.
    const auto& m = m_Matrix.m;
    return {
        -(m[0][0] * m[0][3] + m[1][0] * m[1][3] + m[2][0] * m[2][3]),
        -(m[0][1] * m[0][3] + m[1][1] * m[1][3] + m[2][1] * m[2][3]),
        -(m[0][2] * m[0][3] + m[1][2] * m[1][3] + m[2][2] * m[2][3]),
    };
}

void LookAtCamera::doUpdateMatrix(nn::util::MatrixRowMajor4x3f* pDst) const {
    nn::util::MatrixLookAtRightHanded(pDst, m_Pos, m_At, m_Up);
}

}  // namespace sead
