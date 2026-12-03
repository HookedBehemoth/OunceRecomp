// The draws of the foliage's drawers: each draws the meshes of one kind that the GPU placed, when a render job reaches the
// kind's shape
#include "agl/agl_JobWork.h"
#include "agl/agl_BlockBind.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_GpuEvent.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_FoliageDraws.h"
#include "gsys/gsys_MaterialBind.h"
#include "gsys/gsys_RenderJob.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_SunShadow.h"
#include "nvn/nvn_Procs.h"

namespace gsys {
namespace {

const nvn::Procs& Nvn() { return nvn::GetProcs(); }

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

bool IsStageSwitchSet(const FoliageDrawer& drawer, u8 FoliageStageParam::*pValue, u8 FoliageStageParam::*pOwn) {
    const FoliageStage* pStage = drawer.pCullContext->pStage;
    if (pStage == nullptr || pStage->pParam == nullptr) return false;
    return (agl::utl::GetInheritedValue(pStage->pParam, pValue, pOwn, FoliageStageParamTypeId) & 1u) != 0;
}

bool IsGridLoaded(const FoliageScene& scene, s32 grid) { return scene.grids[grid].loaded == 1; }

/// The same for every kind: whether there is anything of it to draw
bool HasAnythingToDraw(const FoliageDrawer& drawer) {
    const FoliageSystem& system = GetFoliageSystem();
    const FoliageScene& scene = *drawer.pCullContext->pScene;
    switch (drawer.kind) {
        case FoliageDrawerKind::Blade:
            return !IsStageSwitchSet(drawer, &FoliageStageParam::disableBlade, &FoliageStageParam::ownDisableBlade);
        case FoliageDrawerKind::Moss:
            return (system.flags30 & FoliageSystem::Flag30_MossDraw) != 0 && (system.flags & FoliageSystemFlag::MossOff) == 0 &&
                   IsGridLoaded(scene, kFrostGrid);
        case FoliageDrawerKind::Frost:
            return (system.flags31 & FoliageSystemFlag31::FrostDraw) != 0 && (system.flags & FoliageSystemFlag::MossOff) == 0 &&
                   IsGridLoaded(scene, kFrostGrid);
        case FoliageDrawerKind::Turf:
        case FoliageDrawerKind::Turf1:
            return (system.flags31 & FoliageSystemFlag31::GatherDraw) != 0 && (system.flags & FoliageSystemFlag::TurfOff) == 0 &&
                   IsGridLoaded(scene, kTurfGrid);
        case FoliageDrawerKind::Forest:
            return (system.flags31 & FoliageSystemFlag31::ForestDraw) != 0 && (system.ctxArg.forestOff & 1u) == 0 &&
                   (system.flags & FoliageSystemFlag::ForestOff) == 0 && IsGridLoaded(scene, kForestGrid);
        case FoliageDrawerKind::Stone:
            if ((system.flags31 & FoliageSystemFlag31::StoneDraw) == 0 || (system.flags & FoliageSystemFlag::StoneOff) != 0) return false;
            if (!IsGridLoaded(scene, kStoneGrid)) return false;
            if ((system.flags & FoliageSystemFlag_LodSetting) != 0 || GetFoliageLodSwitch().useLodSetting != 0) return true;
            return !IsStageSwitchSet(drawer, &FoliageStageParam::disableStone, &FoliageStageParam::ownDisableStone);
        default:
            return true;
    }
}

/// The small plants (a dynamic or a loaded unit has them, or one of the first grids)
bool HasUndergrowth(const FoliageScene& scene) {
    return scene.HasUnits(kUnitsLowTree) || scene.HasUnits(kUnitsOrnament) || scene.grids[0].loaded != 0 || scene.grids[1].loaded != 0;
}

/// A drawer's draw of a record, for one culling view
class Draw {
public:
    Draw(const FoliageDrawer& drawer, const FoliageShapeDraw& record, u32 viewIndex)
        : m_Drawer(drawer), m_Record(record), m_Ctx(*record.pContext), m_Holder(*reinterpret_cast<agl::DrawHolder*>(m_Ctx.job)),
          m_Context(*drawer.pCullContext), m_Scene(*m_Context.pScene), m_Meshes(*m_Context.pMeshObjects),
          m_Manager(*GetFoliageSystem().pManager), m_View(m_Context.pViews[viewIndex < m_Context.viewCount ? viewIndex : 0]) {
        m_IsShadow = m_Ctx.passByte == PassByte::Shadow || m_Ctx.passByte == PassByte::DepthShadow;
        if (m_IsShadow && m_Ctx.cascade < kShadowCascades) m_Shadow = m_Ctx.cascade + 1u;
    }

    void Run() {
        switch (m_Drawer.kind) {
            case FoliageDrawerKind::Leaf:
                return DrawLeaf();
            case FoliageDrawerKind::LeafNear:
                return DrawLeafNear();
            case FoliageDrawerKind::Blade:
                return DrawBladeOrStalk(m_Meshes.blade, m_Meshes.bladeCount * 4);
            case FoliageDrawerKind::Stalk:
                return DrawBladeOrStalk(m_Meshes.stalk, m_Meshes.stalkCount * 2);
            case FoliageDrawerKind::Ornament:
                return DrawImpostor(GetPlacements().shootLeafOrnament, kUnitsOrnament, kDrawnOrnament);
            case FoliageDrawerKind::LowTreeShootLeaf:
                return DrawImpostor(GetPlacements().shootLeafLowTree, kUnitsLowTree, kDrawnLowTreeShootLeaf);
            case FoliageDrawerKind::LowTree:
                return DrawImpostor(GetPlacements().shootBranchLowTree, kUnitsLowTree, kDrawnLowTree);
            case FoliageDrawerKind::Moss:
                return DrawGrid(kFrostGrid, m_Manager.mossParam, kMossTriangles, false);
            case FoliageDrawerKind::Frost:
                return DrawGrid(kFrostGrid, m_Manager.mossParam, kFrostTriangles, false);
            case FoliageDrawerKind::Stone:
                return DrawGrid(kStoneGrid, m_Manager.stoneParam, kStoneTriangles, true);
            case FoliageDrawerKind::Forest:
                return DrawGrid(kForestGrid, m_Manager.texSetParam, kForestTriangles, false);
            case FoliageDrawerKind::Turf:
                return DrawTurf(m_Meshes.meshPlacement4, m_IsShadow ? m_Meshes.placement4Count : m_Meshes.placement4Count * 4, false);
            case FoliageDrawerKind::Turf1:
                return DrawTurf(m_Meshes.meshPlacement1, m_Meshes.gatherTriangleCount, true);
            case FoliageDrawerKind::Flower:
                return DrawFlower();
            case FoliageDrawerKind::SystemWait:
                return WaitForLists(GetScene().foliageCullingEvent);
            case FoliageDrawerKind::SystemWait2:
                return WaitForLists(GetScene().foliagePlacementEvent);
        }
    }

private:
    static ColorCopyPass& GetScene() {
        return *reinterpret_cast<ColorCopyPass*>(scene::GetObject<const EnvPlayer>(engine::GetAddresses().pWorld).pScene);
    }

    const FoliageMeshPlacementSet& GetPlacements() const { return m_Meshes.placements[m_IsShadow ? 1 : 0]; }
    /// A shadow's last cascade has no draws of these kinds
    bool IsLastCascade() const { return m_Shadow == kShadowCascades; }

    // ---- The binds

    void BindUniform(s32 name, const agl::UniformBlock& block) {
        agl::BindBlock(m_Holder.pCommands, block, m_Record.pSlot->pLocations->GetUniformLocation(name), 0);
    }
    void BindStorage(s32 name, const agl::ShaderStorageBlock& block) {
        agl::BindBlock(m_Holder.pCommands, block, m_Record.pSlot->pLocations->GetStorageLocation(name), 0);
    }
    void BindStorage(s32 name, const StorageBlockList& list) { BindStorage(name, list.GetCurrentBlock()); }

    /// The shape's own blocks and textures, and the view's
    void BindShape() {
        BindItemBlocks(*m_Record.pItem, m_Holder, m_Record.pSlot->pLocations, m_Ctx.viewSlot);
        BindItemTextures(*m_Record.pItem, m_Holder, m_Ctx.passByte);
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
    void BindPlacement(const agl::ShaderStorageBlock& block) {
        const u64 flags = GetFoliageSystem().flags;
        const bool flushes = (flags & FoliageSystemFlag::GatherDrawFlush) != 0 ||
                             ((flags & FoliageSystemFlag::GatherDrawFlushByKind) != 0 && FlushesInPass());
        if (flushes && (flags & FoliageSystemFlag::GatherDrawAnyPass) == 0) agl::record::FlushForRead(m_Holder, block);
        BindStorage(BlockName::MeshPlacement, block);
    }

    /// The meshes, as many as the block's indirect arguments say
    void DrawMeshes(const agl::ShaderStorageBlock& block, u32 arguments) {
        if ((m_Drawer.pSettings->flags & FoliageMeshDrawSettings::Flag_Indirect) == 0) return;
        Nvn().CommandBufferDrawMeshTasksIndirect(m_Holder.nvnCommands, block.GetCurrentGpuAddress() + arguments * kArgumentsSize);
    }

    void AddTriangles(u32 count) { m_Ctx.triangleCount = static_cast<s32>(static_cast<u32>(m_Ctx.triangleCount) + count); }

    // ---- The kinds

    void DrawLeaf() {
        BindShape();
        if (!HasUndergrowth(m_Scene)) return;
        BindUniform(BlockName::ShootTexParam, m_Manager.shootTexParam);
        BindUniform(BlockName::Param, m_Manager.shootLeafDrawParam);
        const agl::ShaderStorageBlock& block = m_Meshes.leaf.GetCurrentBlock();
        BindPlacement(block);
        DrawMeshes(block, m_Shadow);
        AddTriangles(m_Meshes.leafCount * 2);
    }

    void DrawLeafNear() {
        if (m_Shadow != 0) return;
        BindShape();
        if (!HasUndergrowth(m_Scene)) return;
        BindUniform(BlockName::ShootTexParam, m_Manager.shootTexParam);
        BindUniform(BlockName::Param, m_Manager.shootLeafDrawParam);
        BindUniform(BlockName::ShootBranchParam, m_Manager.shootBranchParam);
        const agl::ShaderStorageBlock& block = m_Meshes.leaf.GetCurrentBlock();
        BindPlacement(block);
        DrawMeshes(block, kLeafNearArguments);
    }

    void DrawBladeOrStalk(const StorageBlockList& list, u32 triangles) {
        if (IsLastCascade()) return;
        BindShape();
        if (!HasUndergrowth(m_Scene)) return;
        BindUniform(BlockName::ShootTexParam, m_Manager.shootTexParam);
        BindUniform(BlockName::Param, m_Manager.shootLeafDrawParam);
        BindUniform(BlockName::ShootBranchParam, m_Manager.shootBranchParam);
        const agl::ShaderStorageBlock& block = list.GetCurrentBlock();
        BindPlacement(block);
        DrawMeshes(block, m_Shadow);
        AddTriangles(triangles);
    }

    void DrawFlower() {
        if (IsLastCascade()) return;
        BindShape();
        BindUniform(BlockName::Param, m_Manager.flowerParam);
        const agl::ShaderStorageBlock& block = m_Meshes.flower.GetCurrentBlock();
        BindPlacement(block);
        DrawMeshes(block, 0);
        AddTriangles(m_Meshes.flowerCount * 4);
    }

    void DrawImpostor(const FoliageMeshPlacement& placement, s32 units, u32 kindBit) {
        if ((m_Manager.drawnMeshes & kindBit) == 0) return;
        BindShape();
        BindStorage(BlockName::NodeTree, m_Manager.nodeTree);
        if (!m_IsShadow && m_Ctx.passByte != PassByte::DepthOnly) {
            BindUniform(BlockName::ShootTexParam, m_Manager.shootTexParam);
            BindUniform(BlockName::Param, m_Manager.shootLeafDrawParam);
        }
        if (!m_Scene.GetFileUnits(static_cast<u32>(units)).HasUnits()) return;
        BindPlacement(placement.block);
        DrawMeshes(placement.block, m_Shadow);
        AddTriangles(placement.unk98 * 4);
    }

    /// The plants of a grid file (only the stones have shadows)
    void DrawGrid(s32 grid, const agl::UniformBlock& param, s32 triangles, bool drawsShadows) {
        if (m_IsShadow && !drawsShadows) return;
        const FoliageGridRecord& record = m_Scene.grids[grid];
        BindShape();
        BindUniform(BlockName::Param, param);
        BindStorage(BlockName::Gather, m_Scene.gridGather.blocks);
        BindStorage(BlockName::UnitPlacement, record.unitPlacement);
        const agl::ShaderStorageBlock& block = record.drawList.blocks.GetCurrentBlock();
        BindPlacement(block);
        DrawMeshes(block, 0);
        if (m_Ctx.passByte == PassByte::Main) AddTriangles(m_Scene.gridGather.triangleCounts[triangles]);
    }

    void DrawTurf(const StorageBlockList& list, u32 triangles, bool bindsUnits) {
        if (m_Shadow != 0 && (m_Drawer.flags & FoliageMeshDrawerFlag::ShadowPasses) == 0) return;
        const auto& turf = static_cast<const FoliageTurfDrawer&>(m_Drawer);
        const auto& cache = **static_cast<const TiledCacheSettings* const*>(engine::GetAddresses().pRecordOptions);
        const bool isTiled = m_Ctx.passByte == PassByte::Main && (turf.tiledCache & 1u) != 0;
        if (isTiled && (cache.flags & TiledCacheSettings::Flags_Off) == 0) {
            const bool hasOwnSize = (cache.flags & TiledCacheSettings::Flag_TileSize) == 0;
            Nvn().CommandBufferSetTiledCacheAction(m_Holder.nvnCommands, kTiledCacheEnable);
            Nvn().CommandBufferSetTiledCacheTileSize(m_Holder.nvnCommands, hasOwnSize ? turf.tileWidth : cache.tileWidth,
                                                     hasOwnSize ? turf.tileHeight : cache.tileHeight);
        }
        BindShape();
        if (m_Ctx.passByte == PassByte::Main || m_Ctx.passByte == PassByte::Pass10) {
            BindStorage(BlockName::Gather, m_Scene.drawGather.blocks);
            if (bindsUnits) BindStorage(BlockName::UnitPlacement, m_Scene.grids[kTurfGrid].unitPlacement);
            BindUniform(BlockName::Param, m_Manager.turfParam);
        }
        const agl::ShaderStorageBlock& block = list.GetCurrentBlock();
        BindPlacement(block);
        DrawMeshes(block, 0);
        AddTriangles(triangles);
        if (isTiled && (cache.flags & TiledCacheSettings::Flags_Off) == 0) {
            Nvn().CommandBufferSetTiledCacheAction(m_Holder.nvnCommands, kTiledCacheDisable);
        }
    }

    /// Before the depth's draws: the GPU waits for the compute lists that cull and place the plants
    void WaitForLists(agl::ListEvent& event) {
        if (m_Ctx.passByte != PassByte::DepthOnly) return;
        event.Wait(m_Holder);
        if ((GetFoliageSystem().flags & FoliageSystemFlag::SystemWaitFlushOff) != 0) return;
        const agl::ShaderStorageBlock& block = m_Meshes.leaf.GetCurrentBlock();
        if (block.IsGpuWritten()) {
            const s32 bits = agl::ShaderStorageBlock::GetBarrierBits({0, agl::ShaderStorageBlock::BarrierFlag_Indirect});
            if (agl::JobWork::KeepBarrier(m_Holder.pCommands, static_cast<u32>(bits))) return;
        }
        agl::record::FlushForRead(m_Holder, block);
    }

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

    const FoliageSystem& system = GetFoliageSystem();
    if ((system.ctxArg.dispatchOff & 1u) != 0 || (system.flags & FoliageSystemFlag::MeshDrawsOff) != 0) return;
    const FoliageScene& scene = *system.pCullContext->pScene;
    if ((__atomic_load_n(&scene.state, __ATOMIC_ACQUIRE) & FoliageSceneState::Ready) == 0) return;

    const u8 slot = record.pContext->viewSlot;
    if (slot >= pCullContext->drawViewCount) return;
    const FoliageDrawView& view = pCullContext->pDrawViews[slot];
    if (view.enabled != 1 || view.viewIndex < 0) return;
    if (reinterpret_cast<const void*>(record.pItem->pShape) != static_cast<const void*>(pSettings->pShape)) return;
    Draw(*this, record, static_cast<u32>(view.viewIndex)).Run();
}

bool FoliageCtxObject::IsReady() const { return HasAnythingToDraw(reinterpret_cast<const FoliageDrawer&>(*this)); }

}  // namespace gsys
