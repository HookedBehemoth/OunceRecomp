#pragma once

#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_ModelUnit.h"

// The foliage's drawers, on the game's objects: what their shapes' delegates call
namespace gsys {

enum class FoliageDrawerKind : u32 {
    Leaf,
    LeafNear,
    Blade,
    Stalk,
    Ornament,           // the impostors of the ornaments and of the low trees (their leaves, their branches)
    LowTreeShootLeaf,
    LowTree,
    Moss,
    Frost,
    Turf,
    Turf1,
    Flower,
    Stone,
    Forest,
    SystemWait,         // these two draw nothing: the GPU waits
    SystemWait2,
};

/// A draw of a delegate's shape (gsys_RenderJob.cpp ItemDraw)
struct FoliageShapeDraw {
    JobContext* pContext = nullptr;          // +0x00
    const SetupShapeItem* pItem = nullptr;   // +0x08
    const MeshDrawProgram* pSlot = nullptr;  // +0x10
};
static_assert(NN_OFFSETOF(FoliageShapeDraw, pSlot) == 0x10);

struct FoliageDrawer {
    const void* pVirtuals = nullptr;
    FoliageDrawerKind kind{};                    // +0x08
    u8 flags = 0;                                // +0x0c: FoliageMeshDrawerFlag
    u8 unk0d[0x18 - 0x0d] = {};
    FoliageCullContext* pCullContext = nullptr;  // +0x18
    const FoliageMeshDrawSettings* pSettings = nullptr;   // +0x20

    /// The draw for the context's view, unless the drawer, the foliage system, the scene or the view has drawing off, or
    /// the shape is not the drawer's
    void DrawShape(const FoliageShapeDraw& record) const;
};
static_assert(NN_OFFSETOF(FoliageDrawer, kind) == 0x08);
static_assert(NN_OFFSETOF(FoliageDrawer, flags) == 0x0c);
static_assert(NN_OFFSETOF(FoliageDrawer, pCullContext) == 0x18);
static_assert(NN_OFFSETOF(FoliageDrawer, pSettings) == 0x20);

struct FoliageTurfDrawer : FoliageDrawer {
    u8 unk28[0xa0 - 0x28] = {};
    u32 tiledCache = 0;                          // +0xa0: the main pass draws with the tiled cache
    u32 unka4 = 0;
    u32 tileWidth = 0;                           // +0xa8
    u32 tileHeight = 0;                          // +0xac
};
static_assert(NN_OFFSETOF(FoliageTurfDrawer, tiledCache) == 0xa0);
static_assert(NN_OFFSETOF(FoliageTurfDrawer, tileHeight) == 0xac);

}  // namespace gsys
