// The draws of the foliage's drawers: each draws the meshes of one kind that the GPU placed, when a render job reaches the
// kind's shape
#include "agl/agl_GraphicsSettings.h"
#include "agl/agl_JobWork.h"
#include "agl/agl_BlockBind.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_GpuEvent.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_FoliageDraws.h"
#include "gsys/gsys_GameState.h"
#include "gsys/gsys_MaterialBind.h"
#include "gsys/gsys_RenderJob.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_SunShadow.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace gsys {
namespace {

namespace PassByte {
constexpr u8 Main = 0;
constexpr u8 DepthShadow = 1;
constexpr u8 DepthOnly = 2;
constexpr u8 Shadow = 8;
constexpr u8 Pass10 = 10;
}  // namespace PassByte

/// The shader's names of the blocks
namespace BlockName {
constexpr s32 NodeTree = 3;
constexpr s32 Gather = 4;
constexpr s32 UnitPlacement = 5;
constexpr s32 MeshPlacement = 7;
constexpr s32 Context = 9;
constexpr s32 ShootTexParam = 10;
constexpr s32 Param = 11;            // the kind's own
constexpr s32 ShootBranchParam = 12;
}  // namespace BlockName

constexpr u8 kShadowCascades = 3;
constexpr u32 kLeafNearArguments = 4;
constexpr u64 kArgumentsSize = 0x10;

/// VegetationManager::drawnMeshes
constexpr u32 kDrawnOrnament = 1u << 0;
constexpr u32 kDrawnLowTreeShootLeaf = 1u << 1;
constexpr u32 kDrawnLowTree = 1u << 2;

/// What the tiled cache does
constexpr u32 kTiledCacheEnable = 1;
constexpr u32 kTiledCacheDisable = 2;

constexpr s32 kFrostGrid = 2;   // FoliageScene::grids (the moss is drawn with it, too)
constexpr s32 kTurfGrid = 3;
constexpr s32 kStoneGrid = 4;
constexpr s32 kForestGrid = 5;
constexpr s32 kUnitsLowTree = 0;   // FoliageScene::GetFileUnits
constexpr s32 kUnitsOrnament = 1;

/// FoliageGatherList::triangleCounts
constexpr s32 kMossTriangles = 0;
constexpr s32 kFrostTriangles = 1;
constexpr s32 kStoneTriangles = 2;
constexpr s32 kForestTriangles = 3;

template <u8 FoliageStageParam::*Value>
bool IsStageSwitchSet(const FoliageDrawer& drawer) {
    const FoliageStage* pStage = drawer.pCullContext->pStage;
    if (pStage == nullptr || pStage->pParam == nullptr) return false;
    return (pStage->pParam->Inherited<Value>() & 1u) != 0;
}

bool IsGridLoaded(const FoliageScene& scene, s32 grid) { return scene.grids[grid].loaded == 1; }

/// The same for every kind (the classes' virtual +0x20): whether there is anything of it to draw
bool HasAnythingToDraw(const FoliageDrawer& drawer) {
    const FoliageSystem& system = *s_pFoliageSystem;
    const FoliageScene& scene = *drawer.pCullContext->pScene;
    switch (drawer.kind) {
        case FoliageDrawerKind::Blade:
            return !IsStageSwitchSet<&FoliageStageParam::disableBlade>(drawer);
        case FoliageDrawerKind::Moss:
            return NN_UTIL_HAS_ANY(system.flags30, FoliageSystemFlag30::MossDraw) &&
                !NN_UTIL_HAS_ANY(system.flags, FoliageSystemFlag::MossOff) &&
                   IsGridLoaded(scene, kFrostGrid);
        case FoliageDrawerKind::Frost:
            return NN_UTIL_HAS_ANY(system.flags31, FoliageSystemFlag31::FrostDraw) &&
                !NN_UTIL_HAS_ANY(system.flags, FoliageSystemFlag::MossOff) &&
                   IsGridLoaded(scene, kFrostGrid);
        case FoliageDrawerKind::Turf:
        case FoliageDrawerKind::Turf1:
            return NN_UTIL_HAS_ANY(system.flags31, FoliageSystemFlag31::GatherDraw) &&
                !NN_UTIL_HAS_ANY(system.flags, FoliageSystemFlag::TurfOff) &&
                   IsGridLoaded(scene, kTurfGrid);
        case FoliageDrawerKind::Forest:
            return NN_UTIL_HAS_ANY(system.flags31, FoliageSystemFlag31::ForestDraw) &&
                (system.ctxArg.forestOff & 1u) == 0 &&
                   !NN_UTIL_HAS_ANY(system.flags, FoliageSystemFlag::ForestOff) && IsGridLoaded(scene, kForestGrid);
        case FoliageDrawerKind::Stone:
            if (!NN_UTIL_HAS_ANY(system.flags31, FoliageSystemFlag31::StoneDraw) ||
                NN_UTIL_HAS_ANY(system.flags, FoliageSystemFlag::StoneOff)) return false;
            if (!IsGridLoaded(scene, kStoneGrid)) return false;
            if (NN_UTIL_HAS_ANY(system.flags, FoliageSystemFlag::LodSetting) ||
                s_pConsoleMode->mode != ConsoleKind::Handheld) return true;
            return !IsStageSwitchSet<&FoliageStageParam::handheldAggressive>(drawer);
        default:
            return true;
    }
}

/// The small plants (a dynamic or a loaded unit has them, or one of the first grids)
bool HasUndergrowth(const FoliageScene& scene) {
    return scene.HasUnits(kUnitsLowTree) || scene.HasUnits(kUnitsOrnament) || scene.grids[0].loaded != 0 || scene.grids[1].loaded != 0;
}

/// A drawer's draw of a record, for one culling view
class KindDraw {
public:
    KindDraw(const FoliageDrawer& drawer, const FoliageShapeDraw& record, u32 viewIndex)
        : m_Drawer(drawer), m_Record(record), m_Ctx(*record.pContext), m_Holder(*m_Ctx.job),
          m_Context(*drawer.pCullContext), m_Scene(*m_Context.pScene), m_Meshes(*m_Context.pMeshObjects),
          m_Manager(*s_pFoliageSystem->pManager), m_View(m_Context.pViews[viewIndex < m_Context.viewCount ? viewIndex : 0]) {
        m_IsShadow = m_Ctx.passByte == PassByte::Shadow || m_Ctx.passByte == PassByte::DepthShadow;
        if (m_IsShadow && m_Ctx.cascade < kShadowCascades) m_Shadow = m_Ctx.cascade + 1u;
    }

    void DrawLeaf() {
        BindShape();
        if (!HasUndergrowth(m_Scene)) return;
        BindUniform(BlockName::ShootTexParam, m_Manager.shootTexParam);
        BindUniform(BlockName::Param, m_Manager.shootLeafDrawParam);
        BindPlacement(m_Meshes.leaf);
        DrawMeshTasks(m_Holder, *m_Drawer.pSettings, m_Meshes.leaf, m_Shadow);
        AddTriangles(m_Meshes.leafCount * 2);
    }

    void DrawLeafNear() {
        if (m_Shadow != 0) return;
        BindShape();
        if (!HasUndergrowth(m_Scene)) return;
        BindUniform(BlockName::ShootTexParam, m_Manager.shootTexParam);
        BindUniform(BlockName::Param, m_Manager.shootLeafDrawParam);
        BindUniform(BlockName::ShootBranchParam, m_Manager.shootBranchParam);
        BindPlacement(m_Meshes.leaf);
        DrawMeshTasks(m_Holder, *m_Drawer.pSettings, m_Meshes.leaf, kLeafNearArguments);
    }

    void DrawBladeOrStalk(const StorageBlockList& list, u32 triangles) {
        if (IsLastCascade()) return;
        BindShape();
        if (!HasUndergrowth(m_Scene)) return;
        BindUniform(BlockName::ShootTexParam, m_Manager.shootTexParam);
        BindUniform(BlockName::Param, m_Manager.shootLeafDrawParam);
        BindUniform(BlockName::ShootBranchParam, m_Manager.shootBranchParam);
        BindPlacement(list);
        DrawMeshTasks(m_Holder, *m_Drawer.pSettings, list, m_Shadow);
        AddTriangles(triangles);
    }

    void DrawFlower() {
        if (IsLastCascade()) return;
        BindShape();
        BindUniform(BlockName::Param, m_Manager.flowerParam);
        BindPlacement(m_Meshes.flower.list);
        DrawMeshTasks(m_Holder, *m_Drawer.pSettings, m_Meshes.flower.list, 0);
        AddTriangles(m_Meshes.flower.count * 4);
    }

    void DrawImpostor(bool isOrnament, u32 kindBit) {
        if ((m_Manager.drawnMeshes & kindBit) == 0) return;
        BindShape();
        BindStorage(BlockName::NodeTree, m_Manager.nodeTree);
        if (!m_IsShadow && m_Ctx.passByte != PassByte::DepthOnly) {
            BindUniform(BlockName::ShootTexParam, m_Manager.shootTexParam);
            BindUniform(BlockName::Param, m_Manager.shootLeafDrawParam);
        }
        if (!m_Scene.GetFileUnits(isOrnament ? kUnitsOrnament : kUnitsLowTree).HasUnits()) return;
        const FoliageMeshPlacementSet& placements = m_Meshes.placements[m_IsShadow ? 1 : 0];
        const FoliageMeshPlacement& placement = isOrnament                         ? placements.shootLeafOrnament
                                                : kindBit == kDrawnLowTreeShootLeaf ? placements.shootLeafLowTree
                                                                                    : placements.shootBranchLowTree;
        Flush(placement.block);
        BindStorage(BlockName::MeshPlacement, placement.block);
        DrawMeshes(placement.block, m_Shadow);
        AddTriangles(placement.unk98 * 4);
    }

    /// The plants of a grid file (only the stones have shadows)
    void DrawGrid(s32 grid, const agl::UniformBlock& param, s32 triangles, bool drawsShadows) {
        const FoliageGridRecord& record = m_Scene.grids[grid];
        if (!IsGridLoaded(m_Scene, grid) || (m_IsShadow && !drawsShadows)) return;
        BindShape();
        BindUniform(BlockName::Param, param);
        BindStorage(BlockName::Gather, m_Scene.gridGather.blocks);
        BindStorage(BlockName::UnitPlacement, record.unitPlacement);
        BindPlacement(record.drawList.blocks);
        DrawMeshTasks(m_Holder, *m_Drawer.pSettings, record.drawList.blocks, 0);
        if (m_Ctx.passByte == PassByte::Main) AddTriangles(m_Scene.gridGather.triangleCounts[triangles]);
    }

    void DrawTurf(const StorageBlockList& list, u32 triangles, bool bindsUnits) {
        if (!IsGridLoaded(m_Scene, kTurfGrid)) return;
        if (m_Shadow != 0 && (m_Drawer.flags & FoliageMeshDrawerFlag::ShadowPasses) == 0) return;
        const auto& turf = static_cast<const FoliageTurfDrawer&>(m_Drawer);
        const agl::GraphicsSettings& cache = agl::GetGraphicsSettings();
        const bool isTiled = m_Ctx.passByte == PassByte::Main && (turf.tiledCache & 1u) != 0;
        if (isTiled && (cache.flags & agl::GraphicsSettings::Flags_TiledCacheOff) == 0) {
            const bool hasOwnSize = (cache.flags & agl::GraphicsSettings::Flag_TileSize) == 0;
            nn::gfx::CommandBuffer(m_Holder.pCommands).SetTiledCacheAction(kTiledCacheEnable);
            nn::gfx::CommandBuffer(m_Holder.pCommands).SetTiledCacheTileSize(hasOwnSize ? turf.tileWidth : cache.tileWidth,
                                                                              hasOwnSize ? turf.tileHeight : cache.tileHeight);
        }
        BindShape();
        if (m_Ctx.passByte == PassByte::Main || m_Ctx.passByte == PassByte::Pass10) {
            BindStorage(BlockName::Gather, m_Scene.drawGather.blocks);
            if (bindsUnits) BindStorage(BlockName::UnitPlacement, m_Scene.grids[kTurfGrid].unitPlacement);
            BindUniform(BlockName::Param, m_Manager.turfParam);
        }
        BindPlacement(list);
        DrawMeshTasks(m_Holder, *m_Drawer.pSettings, list, 0);
        AddTriangles(triangles);
        if (isTiled && (cache.flags & agl::GraphicsSettings::Flags_TiledCacheOff) == 0) {
            nn::gfx::CommandBuffer(m_Holder.pCommands).SetTiledCacheAction(kTiledCacheDisable);
        }
    }

    /// Before the depth's draws: the GPU waits for the compute lists that cull and place the plants
    void WaitForLists(agl::ListEvent& event) {
        if (m_Ctx.passByte != PassByte::DepthOnly) return;
        event.Wait(m_Holder);
        if (NN_UTIL_HAS_ANY(s_pFoliageSystem->flags, FoliageSystemFlag::SystemWaitFlushOff)) return;
        const agl::ShaderStorageBlock& block = m_Meshes.leaf.GetCurrentBlock();
        if (block.IsGpuWritten()) {
            const s32 bits = agl::ShaderStorageBlock::GetBarrierBits({0, agl::ShaderStorageBlock::BarrierFlag_Indirect});
            if (agl::JobWork::KeepBarrier(m_Holder.pCommands, static_cast<u32>(bits))) return;   // DEVIATION(job-work-kept)
        }
        agl::record::FlushForRead(m_Holder, block);
    }

    static ColorCopyPass& GetScene() {
        return *reinterpret_cast<ColorCopyPass*>(s_pEnvPlayer->pScene);
    }

    const FoliageMeshObjects& GetMeshes() const { return m_Meshes; }
    const VegetationManager& GetManager() const { return m_Manager; }

private:
    /// A shadow's last cascade has no draws of these kinds
    bool IsLastCascade() const { return m_Shadow == kShadowCascades; }

    // ---- The binds

    void BindUniform(s32 name, const agl::UniformBlock& block) { BindMeshUniformBlock(m_Holder, m_Record, name, block, 0); }
    void BindStorage(s32 name, const agl::ShaderStorageBlock& block) { BindMeshStorageBlock(m_Holder, m_Record, name, block, 0); }
    void BindStorage(s32 name, const StorageBlockList& list) { BindMeshStorageBlockList(m_Holder, m_Record, name, list, 0); }

    /// The shape's own blocks and textures, and the view's
    void BindShape() {
        BindMeshItem(m_Holder, m_Record);
        BindMeshTextures(m_Holder, m_Record);
        BindUniform(BlockName::Context, m_View.pCtxBlocks[m_Shadow < static_cast<u32>(m_View.ctxBlockCount) ? m_Shadow : 0]);
    }

    /// Whether the kind waits for its counts in this pass
    bool FlushesInPass() const {
        constexpr u32 kKindCount = 16;
        if (static_cast<u32>(m_Drawer.kind) >= kKindCount) return true;
        switch (m_Drawer.kind) {
            case FoliageDrawerKind::SystemWait:
            case FoliageDrawerKind::SystemWait2:
                return false;
            case FoliageDrawerKind::Ornament:
            case FoliageDrawerKind::LowTreeShootLeaf:
            case FoliageDrawerKind::LowTree:
                if (m_Ctx.passByte == PassByte::Shadow) return m_Ctx.cascade == 0;
                return m_Ctx.passByte == PassByte::DepthShadow || m_Ctx.passByte == PassByte::DepthOnly;
            default:
                return m_Ctx.passByte == PassByte::DepthOnly;
        }
    }

    /// The meshes' block as the shader reads it, after the compute work that fills it
    void Flush(const agl::ShaderStorageBlock& block) {
        const FoliageSystemFlag flags = s_pFoliageSystem->flags;
        const bool flushes = NN_UTIL_HAS_ANY(flags, FoliageSystemFlag::GatherDrawFlush) ||
                             (NN_UTIL_HAS_ANY(flags, FoliageSystemFlag::GatherDrawFlushByKind) && FlushesInPass());
        if (flushes && !NN_UTIL_HAS_ANY(flags, FoliageSystemFlag::GatherDrawAnyPass))
            agl::record::FlushForRead(m_Holder, block);
    }
    void BindPlacement(const StorageBlockList& list) {
        Flush(list.GetCurrentBlock());
        BindStorage(BlockName::MeshPlacement, list);
    }

    /// The meshes, as many as the block's indirect arguments say
    void DrawMeshes(const agl::ShaderStorageBlock& block, u32 arguments) {
        if (!NN_UTIL_HAS_ANY(m_Drawer.pSettings->flags, FoliageMeshDrawSettingsFlag::Indirect)) return;
        nn::gfx::CommandBuffer(m_Holder.pCommands).DrawMeshTasksIndirect(block.GetCurrentGpuAddress() + arguments * kArgumentsSize);
    }

    void AddTriangles(u32 count) { m_Ctx.triangleCount = static_cast<s32>(static_cast<u32>(m_Ctx.triangleCount) + count); }

    const FoliageDrawer& m_Drawer;
    const FoliageShapeDraw& m_Record;
    JobContext& m_Ctx;
    agl::DrawHolder& m_Holder;
    const FoliageCullContext& m_Context;
    const FoliageScene& m_Scene;
    const FoliageMeshObjects& m_Meshes;
    VegetationManager& m_Manager;
    const FoliageCullView& m_View;
    bool m_IsShadow = false;
    u32 m_Shadow = 0;   // the context block and the arguments: 0, or a cascade's 1 to 3
};

}  // namespace

void FoliageDrawer::DrawShape(const FoliageShapeDraw& record) const {
    if ((flags & FoliageMeshDrawerFlag::Ready) != FoliageMeshDrawerFlag::Ready) return;
    if (!HasAnythingToDraw(*this)) return;

    const FoliageSystem& system = *s_pFoliageSystem;
    if ((system.ctxArg.dispatchOff & 1u) != 0 || NN_UTIL_HAS_ANY(system.flags, FoliageSystemFlag::MeshDrawsOff)) return;
    const FoliageScene& scene = *system.pCullContext->pScene;
    if ((__atomic_load_n(&scene.state, __ATOMIC_ACQUIRE) & FoliageSceneState::Ready) == 0) return;

    const u8 slot = record.pContext->viewSlot;
    if (slot >= pCullContext->drawViewCount) return;
    const FoliageDrawView& view = pCullContext->pDrawViews[slot];
    if (view.enabled != 1 || view.viewIndex < 0) return;
    if (reinterpret_cast<const void*>(record.pItem->pShape) != static_cast<const void*>(pSettings->pShape)) return;
    Draw(record, static_cast<u32>(view.viewIndex));
}

void FoliageDrawer::Draw(const FoliageShapeDraw& record, u32 viewIndex) const {
    const auto& turf = static_cast<const FoliageTurfDrawer&>(*this);
    switch (kind) {
        case FoliageDrawerKind::Leaf: return DrawLeaf(record, viewIndex);
        case FoliageDrawerKind::LeafNear: return DrawLeafNear(record, viewIndex);
        case FoliageDrawerKind::Blade: return DrawBlade(record, viewIndex);
        case FoliageDrawerKind::Stalk: return DrawStalk(record, viewIndex);
        case FoliageDrawerKind::Ornament: return DrawOrnament(record, viewIndex);
        case FoliageDrawerKind::LowTreeShootLeaf: return DrawLowTreeShootLeaf(record, viewIndex);
        case FoliageDrawerKind::LowTree: return DrawLowTree(record, viewIndex);
        case FoliageDrawerKind::Moss: return DrawMoss(record, viewIndex);
        case FoliageDrawerKind::Frost: return DrawFrost(record, viewIndex);
        case FoliageDrawerKind::Turf: return turf.DrawTurf(record, viewIndex);
        case FoliageDrawerKind::Turf1: return turf.DrawTurf1(record, viewIndex);
        case FoliageDrawerKind::Flower: return DrawFlower(record, viewIndex);
        case FoliageDrawerKind::Stone: return DrawStone(record, viewIndex);
        case FoliageDrawerKind::Forest: return DrawForest(record, viewIndex);
        case FoliageDrawerKind::SystemWait: return WaitForCulling(record, viewIndex);
        case FoliageDrawerKind::SystemWait2: return WaitForPlacement(record, viewIndex);
    }
}

void FoliageDrawer::DrawLeaf(const FoliageShapeDraw& record, u32 viewIndex) const { KindDraw(*this, record, viewIndex).DrawLeaf(); }

void FoliageDrawer::DrawLeafNear(const FoliageShapeDraw& record, u32 viewIndex) const {
    KindDraw(*this, record, viewIndex).DrawLeafNear();
}

void FoliageDrawer::DrawBlade(const FoliageShapeDraw& record, u32 viewIndex) const {
    KindDraw draw(*this, record, viewIndex);
    draw.DrawBladeOrStalk(draw.GetMeshes().blade, draw.GetMeshes().bladeCount * 4);
}

void FoliageDrawer::DrawStalk(const FoliageShapeDraw& record, u32 viewIndex) const {
    KindDraw draw(*this, record, viewIndex);
    draw.DrawBladeOrStalk(draw.GetMeshes().stalk, draw.GetMeshes().stalkCount * 2);
}

void FoliageDrawer::DrawOrnament(const FoliageShapeDraw& record, u32 viewIndex) const {
    KindDraw(*this, record, viewIndex).DrawImpostor(true, kDrawnOrnament);
}

void FoliageDrawer::DrawLowTreeShootLeaf(const FoliageShapeDraw& record, u32 viewIndex) const {
    KindDraw(*this, record, viewIndex).DrawImpostor(false, kDrawnLowTreeShootLeaf);
}

void FoliageDrawer::DrawLowTree(const FoliageShapeDraw& record, u32 viewIndex) const {
    KindDraw(*this, record, viewIndex).DrawImpostor(false, kDrawnLowTree);
}

void FoliageDrawer::DrawMoss(const FoliageShapeDraw& record, u32 viewIndex) const {
    const FoliageSystem& system = *s_pFoliageSystem;
    if (!NN_UTIL_HAS_ANY(system.flags30, FoliageSystemFlag30::MossDraw) ||
        NN_UTIL_HAS_ANY(system.flags, FoliageSystemFlag::MossOff)) return;
    KindDraw draw(*this, record, viewIndex);
    draw.DrawGrid(kFrostGrid, draw.GetManager().mossParam, kMossTriangles, false);
}

void FoliageDrawer::DrawFrost(const FoliageShapeDraw& record, u32 viewIndex) const {
    KindDraw draw(*this, record, viewIndex);
    draw.DrawGrid(kFrostGrid, draw.GetManager().mossParam, kFrostTriangles, false);
}

void FoliageDrawer::DrawFlower(const FoliageShapeDraw& record, u32 viewIndex) const {
    KindDraw(*this, record, viewIndex).DrawFlower();
}

void FoliageDrawer::DrawStone(const FoliageShapeDraw& record, u32 viewIndex) const {
    const FoliageSystem& system = *s_pFoliageSystem;
    if (!NN_UTIL_HAS_ANY(system.flags31, FoliageSystemFlag31::StoneDraw) ||
        NN_UTIL_HAS_ANY(system.flags, FoliageSystemFlag::StoneOff)) return;
    KindDraw draw(*this, record, viewIndex);
    draw.DrawGrid(kStoneGrid, draw.GetManager().stoneParam, kStoneTriangles, true);
}

void FoliageDrawer::DrawForest(const FoliageShapeDraw& record, u32 viewIndex) const {
    const FoliageSystem& system = *s_pFoliageSystem;
    if (!NN_UTIL_HAS_ANY(system.flags31, FoliageSystemFlag31::ForestDraw) || (system.ctxArg.forestOff & 1u) != 0 ||
        NN_UTIL_HAS_ANY(system.flags, FoliageSystemFlag::ForestOff)) {
        return;
    }
    KindDraw draw(*this, record, viewIndex);
    draw.DrawGrid(kForestGrid, draw.GetManager().texSetParam, kForestTriangles, false);
}

void FoliageDrawer::WaitForCulling(const FoliageShapeDraw& record, u32 viewIndex) const {
    KindDraw(*this, record, viewIndex).WaitForLists(KindDraw::GetScene().foliageCullingEvent);
}

void FoliageDrawer::WaitForPlacement(const FoliageShapeDraw& record, u32 viewIndex) const {
    KindDraw(*this, record, viewIndex).WaitForLists(KindDraw::GetScene().foliagePlacementEvent);
}

void FoliageTurfDrawer::DrawTurf(const FoliageShapeDraw& record, u32 viewIndex) const {
    if (!NN_UTIL_HAS_ANY(s_pFoliageSystem->flags31, FoliageSystemFlag31::GatherDraw)) return;
    KindDraw draw(*this, record, viewIndex);
    const FoliageMeshObjects& meshes = draw.GetMeshes();
    const bool isShadow = record.pContext->passByte == PassByte::Shadow || record.pContext->passByte == PassByte::DepthShadow;
    draw.DrawTurf(meshes.meshPlacement4.list, isShadow ? meshes.meshPlacement4.count : meshes.meshPlacement4.count * 4, false);
}

void FoliageTurfDrawer::DrawTurf1(const FoliageShapeDraw& record, u32 viewIndex) const {
    if (!NN_UTIL_HAS_ANY(s_pFoliageSystem->flags31, FoliageSystemFlag31::GatherDraw)) return;
    KindDraw draw(*this, record, viewIndex);
    draw.DrawTurf(draw.GetMeshes().meshPlacement1.list, draw.GetMeshes().meshPlacement1.count, true);
}

// ---- The binds and the draw that the drawers share

void BindMeshUniformBlock(agl::DrawHolder& holder, const FoliageShapeDraw& record, s32 name, const agl::UniformBlock& block,
                          s32 element) {
    agl::BindBlock(holder.pCommands, block, record.pSlot->pLocations->GetUniformLocation(name), element);
}

void BindMeshStorageBlockList(agl::DrawHolder& holder, const FoliageShapeDraw& record, s32 name, const StorageBlockList& list,
                              s32 element) {
    BindMeshStorageBlock(holder, record, name, list.GetCurrentBlock(), element);
}

void BindMeshStorageBlock(agl::DrawHolder& holder, const FoliageShapeDraw& record, s32 name,
                          const agl::ShaderStorageBlock& block, s32 element) {
    agl::BindBlock(holder.pCommands, block, record.pSlot->pLocations->GetStorageLocation(name), element);
}

void BindMeshItem(agl::DrawHolder& holder, const FoliageShapeDraw& record) {
    BindItemBlocks(*record.pItem, holder, record.pSlot->pLocations, record.pContext->viewSlot);
}

void BindMeshTextures(agl::DrawHolder& holder, const FoliageShapeDraw& record) {
    BindItemTextures(*record.pItem, holder, record.pContext->passByte);
}

void DrawMeshTasks(agl::DrawHolder& holder, const FoliageMeshDrawSettings& settings, const StorageBlockList& list,
                   u32 arguments) {
    const agl::ShaderStorageBlock& block = list.GetCurrentBlock();
    if (!NN_UTIL_HAS_ANY(settings.flags, FoliageMeshDrawSettingsFlag::Indirect)) return;
    nn::gfx::CommandBuffer(holder.pCommands).DrawMeshTasksIndirect(block.GetCurrentGpuAddress() + arguments * kArgumentsSize);
}

}  // namespace gsys
