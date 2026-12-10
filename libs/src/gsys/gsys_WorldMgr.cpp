#include "gsys/gsys_WorldMgr.h"
#include "nn/util/util_MinMax.h"

#include "nn/util/util_Arithmetic.h"

namespace gsys {

namespace {

/// The longest name; a longer one counts as empty
constexpr s32 kNameLengthMax = 0x400000;

s32 GetNameLength(const char* pName) {
    s32 length = 0;
    while (pName[length] != '\0') {
        if (length == kNameLengthMax) return 0;
        ++length;
    }
    return length;
}

}  // namespace

void WorldMgr::SetStageWorldName(const char* pName) {
    if (pStageWorldName == pName) return;
    const s32 length = nn::util::Min(GetNameLength(pName), stageWorldNameSize - 1);
    nn::util::CopyMemory(pStageWorldName, pName, static_cast<usize>(length));
    pStageWorldName[length] = '\0';
}

void WorldMgr::SelectStageWorld(const GameBancParamResource* const& stage) {
    nn::os::LockMutex(&mutex);
    pStageWorldName[0] = '\0';
    const char* pName = agl::utl::GetInheritedValue(stage->pParam, &GameBancParam::pWorldMgrName,
                                                    &GameBancParam::ownWorldMgrName, GameBancParamTypeId);
    if (pName[0] != '\0') {
        SetStageWorldName(pName);
        SelectWorldParam(pName);
    } else {
        ResourceNameBuffer resourceName;   // (read and not used)
        GetResourceName(*stage, resourceName);
        nn::os::LockMutex(&mutex);
        envState.paletteSet = -1;
        envState.Reload();
        isDefaultWorld = 1;
        pStageWorldName[0] = '\0';
        SelectWorldParam(DefaultWorldName);
        nn::os::UnlockMutex(&mutex);
    }
    nn::os::UnlockMutex(&mutex);
}

}  // namespace gsys
