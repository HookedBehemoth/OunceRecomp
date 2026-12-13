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

nn::util::Float3 Camera::getLookVectorByMatrix() const {
    return {-m_Matrix.m[2][0], -m_Matrix.m[2][1], -m_Matrix.m[2][2]};
}

nn::util::Float3 Camera::getRightVectorByMatrix() const {
    return {m_Matrix.m[0][0], m_Matrix.m[0][1], m_Matrix.m[0][2]};
}

nn::util::Float3 Camera::getUpVectorByMatrix() const {
    return {m_Matrix.m[1][0], m_Matrix.m[1][1], m_Matrix.m[1][2]};
}

nn::util::Float3 Camera::worldPosToCameraPosByMatrix(const nn::util::Float3& worldPos) const {
    return nn::util::VectorTransform(worldPos, m_Matrix);
}

nn::util::Float3 Camera::cameraPosToWorldPosByMatrix(const nn::util::Float3& cameraPos) const {
    const auto& m = m_Matrix.m;
    const nn::util::Float3 d = {cameraPos.x - m[0][3], cameraPos.y - m[1][3], cameraPos.z - m[2][3]};
    return {
        m[0][0] * d.x + m[1][0] * d.y + m[2][0] * d.z,
        m[0][1] * d.x + m[1][1] * d.y + m[2][1] * d.z,
        m[0][2] * d.x + m[1][2] * d.y + m[2][2] * d.z,
    };
}

void LookAtCamera::doUpdateMatrix(nn::util::MatrixRowMajor4x3f* pDst) const {
    nn::util::MatrixLookAtRightHanded(pDst, m_Pos, m_At, m_Up);
}

}  // namespace sead
