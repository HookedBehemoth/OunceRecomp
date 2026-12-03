#include "gsys/gsys_Foliage.h"

namespace gsys {

FoliageGatherQuery* FoliageGatherQueryQueue::Pop() {
    return TakeOldest();
}

bool FoliageGatherQueryQueue::PushBack(FoliageGatherQuery* pQuery) {
    return Push(pQuery);
}

}  // namespace gsys
