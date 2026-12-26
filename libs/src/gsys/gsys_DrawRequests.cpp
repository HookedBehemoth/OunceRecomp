#include "gsys/gsys_DrawRequests.h"

namespace gsys {

void DrawRequestQueue::Draw(agl::DrawHolder& holder) {
    taken.mPtrNum = 0;
    while (readCount != writeCount) {
        DrawRequest& request = pRequests[readCount % capacity];
        if (request.isWritten != 1) break;   // (its place is taken, its values are still written)
        if (taken.mPtrNum < taken.mPtrNumMax) taken.mPtrs[taken.mPtrNum++] = &request;
        ++readCount;
    }
    sead::HeapSort(taken.mPtrs, taken.mPtrNum, [](const DrawRequest* pA, const DrawRequest* pB) {
        return pA->order < pB->order ? -1 : (pA->order > pB->order ? 1 : 0);
    });
    for (DrawRequest* pRequest : taken) {
        if (pRequest->isAsked == 1) {
            pRequest->isAsked = 0;
            pRequest->Draw(holder);
        }
        pRequest->isWritten = 0;
    }
}

}  // namespace gsys
