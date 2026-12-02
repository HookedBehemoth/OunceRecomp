#include "gsys/gsys_ModelItems.h"

namespace gsys {

void RegisterModelInstanceSet(SetupUnit& unit, ModelInstanceSet& set, SetupAllocContext* pCtx) {
    if (ModelInstanceListener* pListener = GetSceneList().pInstanceListener) pListener->OnInstanceSetCreated(unit, set, pCtx);
}

}  // namespace gsys
