#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureSampling.h"

// The drawing of agl::utl::DepthBufferEx: the view's depth at whole, half and quarter size, as the depth test has it (raw)
// and as a linear distance, and the grid of the nearest and farthest depths

namespace agl {

/// One size of the depth buffer
struct DepthLevel {
    static constexpr s32 Count = 3;
    static constexpr s32 SamplerCount = 4;
    static constexpr s32 Sampler_A = 1;   // (the two that are read; how they differ is not known)
    static constexpr s32 Sampler_B = 2;

    static constexpr u8 Flag_Linear = 1u << 0;       // the linear depth is drawn
    static constexpr u8 Flag_Raw = 1u << 1;          // the raw depth is drawn
    static constexpr u8 Flag_FromLinear = 1u << 2;   // it is always made from the linear depth of the size above
    static constexpr u8 Flag_GridOption = 1u << 3;   // an option of the grid's programs

    /// The raw or the linear depth
    struct Kind {
        TextureSamplerData samplers[SamplerCount];   // +0x000
        void* pTexture = nullptr;                    // +0x3e0: a dynamic texture
        void* pSavedTexture = nullptr;               // +0x3e8
        TextureFormat format = TextureFormat::Invalid;   // +0x3f0: agl's
        u8 reserved3f1[3] = {};
        u32 reserved3f4 = 0;
    };
    static_assert(NN_OFFSETOF(Kind, pTexture) == 0x3e0);
    static_assert(NN_OFFSETOF(Kind, format) == 0x3f0);
    static_assert(sizeof(Kind) == 0x3f8);

    enum KindIndex : u32 { Raw = 0, Linear = 1 };

    u32 width = 0;               // +0x000
    u32 height = 0;              // +0x004
    Kind kinds[2];               // +0x008: by KindIndex
    RenderTargetColor colorTarget;                 // +0x7f8: shows the linear depth
    u8 reserved8d8[0x28] = {};
    RenderTargetDepth depthTarget;                 // +0x900: shows the raw depth
    void* pRange = nullptr;      // +0xa08: the nearest and farthest linear depth, a dynamic texture
    f32 scale = 0.0f;            // +0xa10: (meaning U)
    u8 flags = 0;                // +0xa14: Flag_*
    u8 reserveda15[3] = {};

    RenderTargetColor& GetColorTarget() { return colorTarget; }
    RenderTargetDepth& GetDepthTarget() { return depthTarget; }
};
static_assert(NN_OFFSETOF(DepthLevel, kinds) == 0x008);
static_assert(NN_OFFSETOF(DepthLevel, colorTarget) == 0x7f8);
static_assert(NN_OFFSETOF(DepthLevel, depthTarget) == 0x900);
static_assert(NN_OFFSETOF(DepthLevel, pRange) == 0xa08);
static_assert(NN_OFFSETOF(DepthLevel, flags) == 0xa14);
static_assert(sizeof(DepthLevel) == 0xa18);

/// A depth's levels, each with the farthest depths of the one above
struct DepthPyramid {
    static constexpr u32 MaxLevels = 10;
    static constexpr u32 State_AfterFull = 1;
    static constexpr u32 State_AfterHalf = 2;

    TextureSamplerData source;         // +0x000: the depth it is made from
    u32 width = 0;                     // +0x0f8
    u32 height = 0;                    // +0x0fc
    u8 flags = 0;                      // +0x100: bit 0: it begins at half the source's size
    u8 reserved101[3] = {};
    u32 state = 0;                     // +0x104: State_*
    void* pTexture = nullptr;          // +0x108: a dynamic texture
    TextureImage images[MaxLevels];    // +0x110
    TextureSamplerData sampler;        // +0x930
    u32 layerCount = 0;                // +0xa28
    u32 levelCount = 0;                // +0xa2c

    /// Its texture given back; white in its place (shadow_reduced_release)
    GUEST_REPLACE(shadow_reduced_release) void Release();
};
static_assert(NN_OFFSETOF(DepthPyramid, state) == 0x104);
static_assert(NN_OFFSETOF(DepthPyramid, images) == 0x110);
static_assert(NN_OFFSETOF(DepthPyramid, sampler) == 0x930);
static_assert(NN_OFFSETOF(DepthPyramid, levelCount) == 0xa2c);
static_assert(sizeof(DepthPyramid) == 0xa30);

/// The depth buffer as its drawing sees it (the same object as DepthBufferEx)
struct DepthBufferDraw {
    static constexpr u32 Flag_Orthographic = 1u << 0;
    static constexpr u32 Flag_EdgeAdjust = 1u << 1;
    static constexpr u32 Flag_BlurAdjust = 1u << 2;
    static constexpr u32 Flag_Grid = 1u << 3;
    static constexpr u32 Flag_GridTwoSteps = 1u << 4;      // the grid's nearest depths are made by a step of their own
    static constexpr u32 Flag_BarrierLate = 1u << 9;       // what comes after the half depth waits at a later stage
    static constexpr u32 Flag_Pyramid = 1u << 10;
    static constexpr u32 Flag_Half = 1u << 11;
    static constexpr u32 Flag_PyramidAtDraw = 1u << 12;    // the pyramid's first levels are written with the linear depth
    static constexpr u32 Flag_PyramidHalf = 1u << 13;
    static constexpr u32 Flag_PyramidAtHalf = 1u << 14;
    static constexpr u32 Flag_RangeFormat = 1u << 15;
    static constexpr u32 Options_FirstSampler = 1u << 0;   // the raw depth is read with its first sampler
    static constexpr u32 Flag_EndGrid = 1u << 7;           // DispatchEnd
    static constexpr u32 Flag_EndOnCompute = 1u << 16;     // in a compute list
    static constexpr u32 Options_SmallPlain = 1u << 1;     // a small picture's pixels are not chosen by the depths
    static constexpr u32 Options_SmallOpaque = 1u << 18;   // it does not blend
    static constexpr u32 Options_EndFromRaw = 1u << 12;    // from the raw depth, never from the linear one
    static constexpr u32 Options_NoGridAtHalf = 1u << 11;
    static constexpr u32 Options_MovesCells = 1u << 16;    // (the other program that draws a texture by the cells, meaning U)
    static constexpr u32 Options_NoHalf = 1u << 17;
    static constexpr u16 GridFlag_Nearest = 1u << 3;       // the nearest depths are still to be made
    static constexpr u16 GridFlag_NearestZ = 1u << 4;
    static constexpr u16 GridFlag_Done = 1u << 5;
    static constexpr u16 GridFlag_EndOnCompute = 1u << 6;
    static constexpr u16 GridFlag_OnCompute = 1u << 7;     // the list is open for the grid's steps
    static constexpr u8 RangeLevel_Full = 2;
    static constexpr u8 RangeLevel_Half = 3;               // of rangeLevel
    static constexpr u8 RangeLevel_Quarter = 4;

    enum DrawFlag : u32 {
        Draw_Clear = 1u << 0,
        Draw_Linear = 1u << 1,
        Draw_Raw = 1u << 2,
        Draw_SamplerB = 1u << 3,
        Draw_FromLinear = 1u << 4,
    };
    static constexpr u32 NoSlot = 0xffffffffu;

    void* pVirtuals = nullptr;
    u32 flags = 0;                        // +0x0008: Flag_*
    u32 options = 0;                      // +0x000c: Options_*
    u16 gridFlags = 0;                    // +0x0010: GridFlag_*
    u8 reserved0012 = 0;
    u8 currentSlot = 0;                   // +0x0013
    u8 previousSlot = 0;                  // +0x0014
    u8 reserved0015[0xb] = {};
    DepthLevel levels[DepthLevel::Count];   // +0x0020
    TextureSamplerData edgeAdjust;        // +0x1e68
    void* pEdgeAdjust = nullptr;          // +0x1f60
    TextureSamplerData blurAdjust;        // +0x1f68
    void* pBlurAdjust = nullptr;          // +0x2060
    DepthPyramid pyramid;                 // +0x2068
    u8 rest[0x34a0 - 0x2a98] = {};        // +0x2a98: the blocks (DepthBufferEx)
    nn::gfx::DescriptorHandle* pHandleTables[2] = {};   // +0x34a0: by the view block's current copy
    u32 handleCount = 0;                  // +0x34b0
    u32 reserved34b4 = 0;
    const u32* pHandleLocations = nullptr;   // +0x34b8
    u8 reserved34c0[0x3568 - 0x34c0] = {};
    u8 endList[0x37b0 - 0x3568] = {};     // +0x3568: a DrawHolder: the compute list of DispatchEnd
    u8 gridKind = 0;                      // +0x37b0: not 0: the grid's second programs
    u8 gridOnCompute = 0;                 // +0x37b1: 1: the grid is made by the compute queue
    u8 gridLevel = 0;                     // +0x37b2: the size of depth the grid is made with (0: none)
    u8 rangeLevel = 0;                    // +0x37b3: RangeLevel_*
    u8 reserved37b4[8] = {};
    u32 gridX = 0;                        // +0x37bc
    u32 gridY = 0;                        // +0x37c0
    u32 endGroups[2] = {};                // +0x37c4: of DispatchEnd

    static DepthBufferDraw& Get(DepthBufferEx& buffer) { return reinterpret_cast<DepthBufferDraw&>(buffer); }
    const DepthBufferEx& GetBuffer() const { return reinterpret_cast<const DepthBufferEx&>(*this); }

    void SetTexture(u32 level, u32 kind, const DynamicTexture& texture);   // depth_buffer_set_depth
    void AllocateRaw(DrawHolder& holder, u32 level, bool gridOption);      // pass_raw_depth_chain
    GUEST_REPLACE(pass_nld_chain) void AllocateLinear(DrawHolder& holder, u32 level);                    // pass_nld_chain
    void AllocateAdjust(DrawHolder& holder);                               // f_8351d260
    /// Both given back; gray and black in their place (f_80272670)
    void FreeAdjust();
    void ReleaseRaw(u32 level);                                            // f_8351d190
    void DrawLinear(DrawHolder& holder, u32 drawFlags);                    // pass_linear_depth
    void DrawReduced(DrawHolder& holder, u32 drawFlags, bool isHalf);      // pass_half_nld_max
    GUEST_REPLACE(depth_level_draw) void Draw(DrawHolder& holder, u32 level, u32 drawFlags);               // f_80038030
    /// The full size's linear depth (its color target) and raw depth (its depth target) drawn from the half size's raw
    /// depth, as asked
    GUEST_REPLACE(reduced_depth_draw) void DrawFullFromHalf(DrawHolder& holder, bool drawsLinear, bool drawsRaw);

    void BindGrid(DrawHolder& holder, const ShaderProgram& program, u32 slot) const;   // depth_grid_pass_bind
    void WriteConstants();                                                 // depth_grid_constants_write
    void ClearGrid(DrawHolder& holder);                                    // (the first program of the grid, for every cell)
    /// The grid's cells (with their nearest depths first when they are made by a step of their own) and its end; on the
    /// compute queue (gridOnCompute) in endList, which FinishGrid ends
    GUEST_REPLACE(pass_occlusion_grid_gather) void GatherGrid(DrawHolder& holder);
    void DrawByCells(DrawHolder& holder, TextureSampler& texture);         // f_8351d020: the last frame's grid places the cells
    /// readsTable: the depth's texture is the one of the handle table, not the raw depth's sampler
    void DispatchNearest(DrawHolder& holder, bool isZPrePass, bool readsTable = false);
    /// The game's entry of DispatchNearest (from the occlusion grid's item callback, inside a render job): the dispatch kept
    /// for the list that calls the job (agl::JobWork), dropped in a job the game records, or made at once
    GUEST_REPLACE(job_occlusion_grid_dispatch) void DispatchNearestFromItem(DrawHolder& holder, bool readsTable, bool isZPrePass);
    /// The last step of the view (what it makes is not known)
    void DispatchEnd(DrawHolder& holder, bool hasXlu);                     // depth_buffer_effects_end
    /// A picture of half the size (fromQuarter: a quarter) is drawn over one of the size above, by the depths of both
    void DrawSmallColor(DrawHolder& holder, bool fromQuarter, TextureSamplerData& small, const TextureData& target,
                        bool byDepth);                                     // f_8351d6f0
    /// The ranges are given up, and the grid's compute list ends
    void FinishGrid(DrawHolder& holder);                                   // depth_buffer_frame_end
    /// The compute list of DispatchEnd ends
    void FinishEnd(DrawHolder& holder);                                    // depth_buffer_last_end

private:
    u32 GetGridOption(const ShaderProgramVariations& variations) const;
    void WriteTextureHandle(DrawHolder& holder, bool gridOption);
    /// The list ends; the holder's next commands wait for it
    void FinishList(DrawHolder& holder, u16 gridFlag);
    u32 GetReducedVariation(const ShaderProgramVariations& variations, bool isHalf, bool fromLinear, bool writesImages) const;
};
static_assert(NN_OFFSETOF(DepthBufferDraw, gridFlags) == 0x10);
static_assert(NN_OFFSETOF(DepthBufferDraw, levels) == 0x20);
static_assert(NN_OFFSETOF(DepthBufferDraw, edgeAdjust) == 0x1e68);
static_assert(NN_OFFSETOF(DepthBufferDraw, pBlurAdjust) == 0x2060);
static_assert(NN_OFFSETOF(DepthBufferDraw, pyramid) == 0x2068);
static_assert(NN_OFFSETOF(DepthBufferDraw, pHandleTables) == 0x34a0);
static_assert(NN_OFFSETOF(DepthBufferDraw, pHandleLocations) == 0x34b8);
static_assert(NN_OFFSETOF(DepthBufferDraw, endList) == 0x3568);
static_assert(NN_OFFSETOF(DepthBufferDraw, endGroups) == 0x37c4);
static_assert(NN_OFFSETOF(DepthBufferDraw, gridKind) == 0x37b0);
static_assert(NN_OFFSETOF(DepthBufferDraw, gridX) == 0x37bc);

}  // namespace agl
