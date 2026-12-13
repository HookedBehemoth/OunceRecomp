#include <cstring>

#include "gsys/gsys_BakeStream.h"

namespace gsys {

namespace {

constexpr const char* LargeProbeFolder = "Bake/Probe/Scene/HyruleField_Adult";

/// A path's file name without its folders and its extension
void CopyBaseName(sead::BufferedSafeString& out, const char* pPath) {
    const char* pStart = pPath;
    for (const char* p = pPath; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') pStart = p + 1;
    }
    const char* pDot = std::strrchr(pPath, '.');
    // (a dot of a folder cuts nothing)
    const s64 length = pDot != nullptr && pDot >= pStart ? pDot - pStart : static_cast<s64>(std::strlen(pStart));
    out.copy(pStart);
    if (length < out.getBufferSize()) out.getBuffer()[length] = '\0';
}

}  // namespace

void BakeSwitchList::SetSceneFile(bool isOn) {
    for (s32 i = 0; i < items.size(); ++i) {
        if ((items[i]->isFixed & 1) != 0) return;
    }
    if ((pDefault->isFixed & 1) != 0) return;
    isSceneFile = isOn ? 1 : 0;
}

void ProbeStreamState::Finalize() {
    if (pCellLevels == nullptr) return;
    operator delete(pCellLevels);
    pCellLevels = nullptr;
    cellCount = 0;
}

// The end of a stage

bool BakeStream::ReleaseFiles() {
    s32 left = 0;
    for (s32 i = 0; i < slotUsed.size(); ++i) {
        if (slotUsed[i] != 1) continue;
        BakeFileSlot& file = slots.get(i);
        if (file.state == BakeFileSlot::State_Free) {
            slotUsed[i] = 0;
        } else {
            ++left;
        }
        file.isWanted = 0;
    }
    if (pProbeState != nullptr) {
        pProbeState->Finalize();
        delete pProbeState;
        pProbeState = nullptr;
    }
    ProbeManager& probes = *s_pProbeManager;
    if (probes.pStorage != nullptr) {
        --probes.pStorage->referenceCount;
        probes.pStorage = nullptr;
    }
    bool isDone = probes.pScene->Finalize();
    if (left > 0) isDone = false;
    if (const RmScene* pScene = s_pEnvPlayer->pScene) {
        BakeLightResourceManager& lights = *pScene->pBakeLights;
        nn::os::LockMutex(&lights.mutex);
        if (lights.state != 0) {
            lights.state = BakeLightResourceManager::State_Release;
            isDone = false;
        }
        nn::os::UnlockMutex(&lights.mutex);
    }
    return isDone;
}

// A new stage

/// The mode and the files' name
void BakeStream::SetUpMode(sead::BufferedSafeString& name) {
    const GameBancParam& stage = *pStage->pParam;
    const s32 modeOverride = agl::utl::GetInheritedValue(&stage, &GameBancParam::bakeModeOverride,
                                                         &GameBancParam::ownBakeModeOverride, GameBancParamTypeId);
    if (modeOverride == Mode_SceneFile || modeOverride == Mode_Grid) {
        mode = modeOverride;
        name.copy(agl::utl::GetInheritedValue(&stage, &GameBancParam::pBakeName, &GameBancParam::ownBakeName,
                                              GameBancParamTypeId));
        return;
    }
    mode = agl::utl::GetInheritedValue(&stage, &GameBancParam::bakeMode, &GameBancParam::ownBakeMode,
                                       GameBancParamTypeId);
    if (mode == Mode_SceneFile || mode == Mode_Grid) {
        pStage->pName[pStage->nameBufferSize - 1] = '\0';
        CopyBaseName(name, pStage->pName);
    }
}

void BakeStream::SetUpConfig(const char* pName) {
    isConfigTaken = 0;
    if (configHandle.state != 0) {
        configHandle.Cancel();
        GameBancParamResource* pOld = configHandle.pResource;
        configHandle.pResource = nullptr;
        if (pOld != nullptr) ReleaseStageResource(pOld, s_pReleaseQueue);
    }
    if (pConfig != nullptr) {
        ReleaseStageResource(pConfig, s_pReleaseQueue);
        pConfig = nullptr;
    }
    if (mode != Mode_Grid) return;
    configPath.format("Game/BakeSceneLayerConfig/%s", pName);
    configPath.terminate();
    BakeConfigRequest request;
    request.pPath = configPath.cstr();
    request.pType = "game__bake__SceneLayerConfig";
    configHandle.Load(request);
}

void BakeStream::SetUpProbes(sead::BufferedSafeString& folder) {
    folder.terminate();
    if (folder.cstr()[0] == '\0') return;
    ProbeSceneRequest request;
    request.pFolder = folder.cstr();
    const bool isLarge = std::strcmp(folder.cstr(), LargeProbeFolder) == 0;
    if (isLarge) {
        request.levelSizes[0] = 31;
        request.levelSizes[1] = 129;
        request.levelSizes[2] = 347;
    }
    unk3f8 = isLarge ? 1 : 0;
    s_pProbeManager->LoadScene(request);
}

void BakeStream::SetUpBakeLights(const char* pName) {
    if (pStage == nullptr || pStage->pParam == nullptr) return;
    const GameBancParam& stage = *pStage->pParam;
    if (agl::utl::GetInheritedValue(&stage, &GameBancParam::hasBakeLight, &GameBancParam::ownHasBakeLight,
                                    GameBancParamTypeId) != 1) {
        return;
    }
    sead::FixedSafeString<256> file;
    file.format("Bake/Light/%s.bklight", pName);
    const RmScene* pScene = s_pEnvPlayer->pScene;
    if (pScene == nullptr) return;
    file.terminate();
    pScene->pBakeLights->Request(file);
}

void BakeStream::SetUpStage() {
    mode = 0;
    path.clear();
    hasWindows = 0;
    sead::FixedSafeString<128> probeFolder;
    sead::FixedSafeString<256> name;
    if (pStage != nullptr && pStage->pParam != nullptr) SetUpMode(name);
    name.terminate();
    if (mode == Mode_SceneFile || mode == Mode_Grid) {
        path.format(mode == Mode_Grid ? "Bake/Scene/%s_%%s_%%u_%%u.bkres" : "Bake/Scene/%s.bkres", name.cstr());
        probeFolder.format("Bake/Probe/Scene/%s", name.cstr());
    }
    const BakeManager& manager = *s_pBakeManager;
    if ((manager.flags & BakeManager::Flag_Unk3) == 0 && manager.pSwitchList != nullptr) {
        manager.pSwitchList->SetSceneFile(mode == Mode_SceneFile);
    }
    SetUpConfig(name.cstr());
    SetUpProbes(probeFolder);
    SetUpBakeLights(name.cstr());
}

}  // namespace gsys
