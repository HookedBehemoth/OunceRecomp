#include "sead/sead_Camera.h"

#include "nn/util/util_Matrix.h"
#include "nn/util/util_Vector.h"

namespace sead {

void Camera::getWorldPosByMatrix(nn::util::Float3* pDst) const {
    // The view matrix is [R | -R p]: p = -R^T t.
    const auto& m = m_Matrix.m;
    pDst->x = -(m[0][0] * m[0][3] + m[1][0] * m[1][3] + m[2][0] * m[2][3]);
    pDst->y = -(m[0][1] * m[0][3] + m[1][1] * m[1][3] + m[2][1] * m[2][3]);
    pDst->z = -(m[0][2] * m[0][3] + m[1][2] * m[1][3] + m[2][2] * m[2][3]);
}

void Camera::getLookVectorByMatrix(nn::util::Float3* pDst) const {
    pDst->x = -m_Matrix.m[2][0];
    pDst->y = -m_Matrix.m[2][1];
    pDst->z = -m_Matrix.m[2][2];
}

void Camera::getRightVectorByMatrix(nn::util::Float3* pDst) const {
    pDst->x = m_Matrix.m[0][0];
    pDst->y = m_Matrix.m[0][1];
    pDst->z = m_Matrix.m[0][2];
}

void Camera::getUpVectorByMatrix(nn::util::Float3* pDst) const {
    pDst->x = m_Matrix.m[1][0];
    pDst->y = m_Matrix.m[1][1];
    pDst->z = m_Matrix.m[1][2];
}

void Camera::worldPosToCameraPosByMatrix(nn::util::Float3* pDst, const nn::util::Float3& worldPos) const {
    nn::util::VectorTransform(pDst, worldPos, m_Matrix);
}

void Camera::cameraPosToWorldPosByMatrix(nn::util::Float3* pDst, const nn::util::Float3& cameraPos) const {
    const auto& m = m_Matrix.m;
    const nn::util::Float3 d = {cameraPos.x - m[0][3], cameraPos.y - m[1][3], cameraPos.z - m[2][3]};
    pDst->x = m[0][0] * d.x + m[1][0] * d.y + m[2][0] * d.z;
    pDst->y = m[0][1] * d.x + m[1][1] * d.y + m[2][1] * d.z;
    pDst->z = m[0][2] * d.x + m[1][2] * d.y + m[2][2] * d.z;
}

void LookAtCamera::doUpdateMatrix(nn::util::MatrixRowMajor4x3f* pDst) const {
    nn::util::MatrixLookAtRightHanded(pDst, m_Pos, m_At, m_Up);
}

}  // namespace sead
