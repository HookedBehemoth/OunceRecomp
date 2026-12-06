#include "gsys/gsys_ViewRequests.h"
#include "agl/agl_OcclusionDepth.h"

#include <cmath>

#include "gsys/gsys_SunShadow.h"
#include "nn/util/util_Matrix.h"
#include "sead/sead_Projection.h"

namespace gsys {

void ViewRequestNode::Unlink() {
    if (pPrev != nullptr) pPrev->pNext = pNext;
    if (pNext != nullptr) pNext->pPrev = pPrev;
    pPrev = nullptr;
    pNext = nullptr;
}

void ViewRequestSet::View::TakeNewRequests(u32 ringSize) {
    const u32 end = newEnd;
    for (u32 i = newBegin; i != end; i++) {
        const u32 place = ringSize != 0 ? i % ringSize : i;
        ViewRequest*& pNew = ppNew[place < newCount ? place : 0];
        if (pNew == nullptr || pNew->node.IsLinked()) break;
        ViewRequestNode* pNode = GetNode(pNew);
        pNode->pPrev = requests.pPrev;
        pNode->pNext = &requests;
        if (requests.pPrev != nullptr) requests.pPrev->pNext = pNode;
        requests.pPrev = pNode;
        requestCount++;
        pNew = nullptr;
    }
    newBegin = end;
}

void ViewRequestSet::View::UpdateActiveRequests() {
    activeCount = 0;
    activeFlags = 0;
    for (ViewRequestNode* pNode = requests.pNext; pNode != &requests;) {
        ViewRequestNode* pNext = pNode->pNext;
        ViewRequest* pRequest = GetRequest(pNode);
        if (pRequest->state == 0) {
            pNode->Unlink();
            requestCount--;
        } else {
            if (activeCount < activeCapacity) ppActive[activeCount++] = pRequest;
            activeFlags |= pRequest->flags;
            if (pRequest->framesLeft != 0) pRequest->framesLeft--;
        }
        pNode = pNext;
    }
}

void ViewRequestSet::UpdateView(const nn::util::MatrixRowMajor4x3f& view,
                                const nn::util::MatrixRowMajor4x4f& projection, u32 viewIndex) {
    constexpr s32 kNoFlip = 0;
    nn::os::LockMutex(&mutex);
    View& record = pViews[viewIndex < viewCount ? viewIndex : 0];
    Camera& camera = record.cameras[record.cameraIndex < View::CameraCount ? record.cameraIndex : 0];

    sead::DirectProjection direct;
    direct.SetDirectMatrix(projection, kNoFlip);
    direct.UpdateAttributesForDirectProjection(static_cast<s32>(agl::s_GraphicsDepthMode));
    camera.nearZ = direct.GetNear();
    camera.farZ = direct.GetFar();
    camera.tanHalfFovy = std::tan(direct.GetFovy() * 0.5f);
    camera.aspect = direct.GetAspect();
    nn::util::MatrixInverse(&camera.inverseView, view);

    record.TakeNewRequests(ringSize);
    record.UpdateActiveRequests();
    nn::os::UnlockMutex(&mutex);
}

}  // namespace gsys
