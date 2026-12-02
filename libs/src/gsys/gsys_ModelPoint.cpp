#include "gsys/gsys_ModelComponent.h"
#include "gsys/gsys_ShapeCull.h"

namespace gsys {

void PrepareModelPoint(ModelList& list) {
    for (s32 i = 0; i < list.pointUnitCount; ++i) {
        ShapePrepareModel& model = *list.pPointUnits[i].pPrepare;
        if (model.NeedsShapeSpheres()) model.UpdateShapeSpheres();
    }
}

}  // namespace gsys
