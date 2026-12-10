#include "gsys/gsys_ViewRequests.h"
#include "agl/agl_OcclusionDepth.h"

#include "gsys/gsys_SunShadow.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Matrix.h"
#include "sead/sead_Projection.h"

namespace gsys {

void ViewRequestSet::View::TakeNewRequests(u32 ringSize) {
    const u32 end = newEnd;
    for (u32 i = newBegin; i != end; i++) {
        const u32 place = ringSize != 0 ? i % ringSize : i;
        ViewRequest*& pNew = ppNew[place < newCount ? place : 0];
        if (pNew == nullptr || pNew->node.isLinked()) break;
        requests.pushBack(pNew);
        pNew = nullptr;
    }
    newBegin = end;
}

void ViewRequestSet::View::UpdateActiveRequests() {
    activeCount = 0;
    activeFlags = 0;
    for (sead::ListNode* pNode = requests.head.next; pNode != &requests.head;) {
        sead::ListNode* pNext = pNode->next;
        ViewRequest* pRequest = requests.itemOf(pNode);
        if (pRequest->state == 0) {
            requests.erase(pRequest);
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
    nn::os::LockMutex(&mutex);
    View& record = pViews[viewIndex < viewCount ? viewIndex : 0];
    Camera& camera = record.cameras[record.cameraIndex < View::CameraCount ? record.cameraIndex : 0];

    sead::DirectProjection direct;
    direct.SetDirectMatrix(projection, sead::DeviceRotation::kNone);
    direct.UpdateAttributesForDirectProjection(agl::GetGraphicsDepthMode());
    camera.nearZ = direct.GetNear();
    camera.farZ = direct.GetFar();
    camera.tanHalfFovy = nn::util::math::tan(direct.GetFovy() * 0.5f);
    camera.aspect = direct.GetAspect();
    nn::util::MatrixInverse(&camera.inverseView, view);

    record.TakeNewRequests(ringSize);
    record.UpdateActiveRequests();
    nn::os::UnlockMutex(&mutex);
}

}  // namespace gsys
