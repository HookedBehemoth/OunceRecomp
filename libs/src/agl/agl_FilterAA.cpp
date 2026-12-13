#include "agl/agl_FilterAA.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureDraw.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_PostStage.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/util/util_Matrix.h"

namespace agl {

namespace {

constexpr u32 kBarrierBits = 0x12;
constexpr u32 kBarrierBitsL2 = 0x112;   // with RenderManager::BarrierFlag_L2Cache
constexpr f32 kRcpFrameOptScale = 0.15f;
constexpr f32 kEdgeScales[2][3] = {{0.2f, 0.125f, 0.1f}, {0.1f, 0.0625f, 0.05f}};   // by preset
constexpr f32 kHighQualityScale = 1.5f;
constexpr s32 kHighQuality = 5;
constexpr f32 kEdgeScaleFactor = 0.1f;
constexpr f32 kInverseGamma = 0.45454544f;   // 1 / 2.2
constexpr f32 kSqrt2 = 1.4142135f;

enum Constant : u32 {
    Constant_Size = 0,          // the reprojection's
    Constant_RcpFrame = 1,
    Constant_RcpFrameOpt = 2,
    Constant_Values990 = 3,
    Constant_Edge = 4,
    Constant_Settings = 5,
    Constant_Blend = 6,
    Constant_Gamma = 7,
    Constant_Reprojection = 8,
    Constant_InverseRow = 9,
    Constant_ProjectionRow = 10,
    Constant_Depth = 11,
};

constexpr s32 kSlot_Color = 0;
constexpr s32 kSlot_Luma = 1;
constexpr s32 kSlot_TextureA = 3;
constexpr s32 kSlot_TextureB = 4;

/// The picture's barrier before and after the filter: only a target on memory has one
void TargetBarrier(DrawHolder& holder, const RenderBuffer& target) {
    if (target.GetRenderTargetColor(0)->texture.memory.pPool == nullptr) return;
    const bool takesL2 = (GetRenderManager().barrierFlags & RenderManager::BarrierFlag_L2Cache) != 0;
    nn::gfx::CommandBuffer(holder.pCommands).Barrier(takesL2 ? kBarrierBitsL2 : kBarrierBits);
}

void DrawScreenQuad(DrawHolder& holder) {
    const VertexArray& quad = record::GetShapeVertexArrays().screenQuad;
    record::BindVertexStates(quad, holder);
    record::BindVertexBuffers(quad, holder);
    const auto& mesh = record::GetShapeMeshes().screenQuad;
    record::DrawIndices(mesh, holder, mesh.primitive, 1);
}

bool IsTurned(sead::DeviceRotation mode) {
    return static_cast<u32>(mode) - static_cast<u32>(sead::DeviceRotation::kRot90) < 2;
}

u32 GetShownWidth(const TextureData& texture) { return texture.shape.width > 1 ? texture.shape.width : 1u; }
u32 GetShownHeight(const TextureData& texture) {
    if (texture.shape.type == DynamicTextureShape::Type_1dArray) return texture.shape.height;
    return texture.shape.height > 1 ? texture.shape.height : 1u;
}

/// A 4x4 matrix times a 3x4 one (its fourth row 0, 0, 0, 1), as the game's rows
void MultiplyAffine(f32 (&out)[4][4], const f32 (&a)[4][4], const f32 (&b)[3][4]) {
    for (s32 i = 0; i < 4; ++i) {
        for (s32 j = 0; j < 3; ++j) out[i][j] = b[0][j] * a[i][0] + b[1][j] * a[i][1] + b[2][j] * a[i][2] + 0.0f;
        out[i][3] = a[i][3] + b[0][3] * a[i][0] + b[1][3] * a[i][1] + b[2][3] * a[i][2];
    }
}

/// The view's picture copied as it is (the filter off)
void CopyPicture(DrawHolder& holder, const FilterAADrawArg& arg) {
    record::BeginTargets(*arg.pTarget, holder, arg.pViewport, 0);
    record::SetViewport(*arg.pViewport, holder, *arg.pTarget);
    record::TextureDraw draw;
    draw.pSampler = arg.pColor;
    draw.pViewport = arg.pViewport;
    draw.pScale = engine::pBlitUnkA;      // 1, 1
    draw.pPosition = engine::pBlitUnkB;   // 0, 0
    record::CopyTexture(holder, draw);
}

/// The viewport's size in the target's pixels (f_834a7d50)
void CalcPixelSize(f32 (&size)[2], const Viewport& viewport, const RenderBuffer& buffer) {
    f32 width = viewport.bounds.x1 - viewport.bounds.x0;
    f32 height = viewport.bounds.y1 - viewport.bounds.y0;
    if (IsTurned(viewport.bounds.mode)) {
        const f32 turned = width;
        width = height;
        height = turned;
    }
    const f32(&area)[4] = buffer.GetPhysicalArea();
    size[0] = (area[2] - area[0]) * (width / buffer.GetVirtualWidth());
    size[1] = (area[3] - area[1]) * (height / buffer.GetVirtualHeight());
}

}  // namespace

void FilterAA::DrawReduce(DrawHolder& holder, u32 viewSlot, const FilterAADrawArg& arg) {
    constexpr auto kReduceFormat = static_cast<TextureFormat>(0x1e);
    constexpr s32 kSlot_Reduced = 1;
    constexpr u32 kConstant_RcpColor = 0;
    RenderBuffer& target = *arg.pTarget;
    const Viewport& viewport = *arg.pViewport;
    TextureSamplerData& color = *arg.pColor;
    FilterAAView& view = GetView(viewSlot);

    f32 size[2];
    CalcPixelSize(size, viewport, target);
    const f32 width = size[0] * 0.5f;
    const f32 height = size[1] * 0.5f;
    DynamicTextureDesc desc;
    desc.pName = "reduce";
    desc.format = kReduceFormat;
    desc.width = static_cast<u32>(width);
    desc.height = static_cast<u32>(height);
    DynamicTexture& reduced = record::AllocateTexture(holder, desc, engine::TexturePlace::FilterAAReduce);
    view.colorSampler.Show(reduced);
    view.target.Show(reduced, view.target.level, view.target.layer);
    for (s32 i = 1; i < RenderBuffer::ColorTargetCount; ++i) view.buffer.SetRenderTargetColor(i, nullptr);
    view.buffer.SetRenderTargetDepth(nullptr);
    view.buffer.SetRenderTargetColor(0, &view.target);
    view.buffer.SetVirtualSize(width, height);
    // (the game leaves the far corner's height as it is)
    view.buffer.SetPhysicalArea(width <= 0.0f ? width : 0.0f, height <= 0.0f ? height : 0.0f, width <= 0.0f ? 0.0f : width, height);

    // the picture into the reduced texture
    Viewport reducedViewport;
    reducedViewport.vtable = record::GetViewportVirtuals();
    reducedViewport.bounds = CalcViewportBounds(width, height, s_ViewportMode);
    record::BeginTargets(view.buffer, holder, &viewport, 1);
    record::SetViewport(reducedViewport, holder, view.buffer);
    record::TextureDraw draw;
    draw.pSampler = &color;
    draw.pViewport = &viewport;
    draw.pScale = engine::pBlitUnkA;      // 1, 1
    draw.pPosition = engine::pBlitUnkB;   // 0, 0
    record::CopyTexture(holder, draw);
    record::PopTarget(view.buffer, holder);
    record::BarrierStages stages;
    stages.flags = 2;
    record::Barrier(view.target.texture.memory, holder, stages);

    // both into the target
    Viewport targetViewport;
    targetViewport.vtable = record::GetViewportVirtuals();
    targetViewport.bounds = CalcViewportBounds(view.buffer.GetVirtualWidth(), view.buffer.GetVirtualHeight(), s_ViewportMode);
    record::BeginTargets(target, holder, &targetViewport, 0);
    record::SetViewportAlone(targetViewport, holder, target);
    record::SetScissor(viewport, holder, target);
    const f32 rcpColor[2] = {1.0f / static_cast<f32>(GetShownWidth(color)), 1.0f / static_cast<f32>(GetShownHeight(color))};
    const ShaderProgram& program = record::GetSystemProgram(SystemShaderProgram::ReduceAa);
    record::BindProgram(program, holder);
    record::SetConstantVec2(program, holder, kConstant_RcpColor, rcpColor);
    record::BindTexture(program, holder, kSlot_Color, color);
    record::BindTexture(program, holder, kSlot_Reduced, view.colorSampler);
    // DOUBT: the game's shape is the one libs calls the sphere (+0xd28 / +0x1f0)
    const VertexArray& shape = record::GetShapeVertexArrays().sphere;
    record::BindVertexStates(shape, holder);
    record::BindVertexBuffers(shape, holder);
    const auto& mesh = record::GetShapeMeshes().sphere;
    record::DrawIndices(mesh, holder, mesh.primitive, 1);
    target.UnbindFrame(holder);
    DynamicTexture* pReduced = &reduced;
    record::FreeTexture(pReduced);
}

namespace {

/// The groups of 16 that cover the size (the last part one too)
u32 GetGroups16(f32 size) {
    const f32 groups = size * 0.0625f;
    const s32 whole = static_cast<s32>(groups);
    return static_cast<u32>(whole + ((groups != static_cast<f32>(whole) && groups >= 0.0f) ? 1 : 0));
}

/// A viewport of the rectangle from the corner at (x, y) (f_80dd9840)
Viewport MakeRectangle(f32 x, f32 y, f32 width, f32 height) {
    const f32 x1 = width + x;
    const f32 y1 = height + y;
    Viewport viewport;
    viewport.vtable = record::GetViewportVirtuals();
    viewport.bounds.x0 = x1 <= x ? x1 : x;
    viewport.bounds.y0 = y1 <= y ? y1 : y;
    viewport.bounds.x1 = x1 <= x ? x : x1;
    viewport.bounds.y1 = y1 <= y ? y : y1;
    viewport.bounds.mode = s_ViewportMode;
    viewport.bounds.depthNear = 0.0f;
    viewport.bounds.depthFar = 1.0f;
    return viewport;
}

/// The view's buffer of its color target alone, over the rectangle
void SetBufferArea(FilterAAView& view, const Viewport& area) {
    for (s32 i = 1; i < RenderBuffer::ColorTargetCount; ++i) view.buffer.SetRenderTargetColor(i, nullptr);
    view.buffer.SetRenderTargetDepth(nullptr);
    view.buffer.SetRenderTargetColor(0, &view.target);
    view.buffer.SetPhysicalArea(area.bounds.x0, area.bounds.y0, area.bounds.x1, area.bounds.y1);
    view.buffer.SetVirtualSize(area.bounds.x1 - area.bounds.x0, area.bounds.y1 - area.bounds.y0);
}

/// The program's image at its index-th image location
void BindImageAt(DrawHolder& holder, const ShaderProgram& program, u32 index, TextureImage& image) {
    record::ResolveProgram(program.state.lock, program);
    BindImage(image, holder, program.pSlots50[program.slots50Count > index ? index : 0u].location, 0);
}

void BindLineConstants(DrawHolder& holder, const ShaderProgram& program, const FilterAAView& view) {
    record::ResolveProgram(program.state.lock, program);
    record::BindBlockAt(view.lineConstants, holder, program.pUniformLocations[0].location, 0);
}

void Barrier(DrawHolder& holder, const TextureData& texture, u32 flags) {
    record::BarrierStages stages;
    stages.flags = flags;
    record::Barrier(texture.memory, holder, stages);
}

void Barrier(DrawHolder& holder, const RenderBuffer& buffer, u32 flags) {
    record::BarrierStages stages;
    stages.flags = flags;
    record::Barrier(buffer, holder, stages);
}

constexpr u32 kBarrier_Shader = 1;
constexpr u32 kBarrier_Texture = 2;

}  // namespace

void FilterAA::DrawLumaOfPreset(DrawHolder& holder, TextureSamplerData& color, const f32* pSize, u32 preset) const {
    constexpr f32 kLumaEdges[2][3] = {{0.3f, 0.1875f, 0.15f}, {0.15f, 0.09375f, 0.075f}};
    constexpr s32 kLumaQuality = 5;
    f32 edge[4] = {1.5f, 1.5f, 1.0f, 1.0f};
    if (preset < 3) {
        edge[0] = kLumaEdges[0][preset];
        edge[1] = kLumaEdges[1][preset];
    }
    struct {
        f32 subpixel;
        u32 value7e8;
        f32 rcpSpan;
        f32 scale;
    } settings = {subpixel, value7e8, 1.0f / (edgeSpan * 8.0f), edgeScale * kEdgeScaleFactor};
    DrawLuma(holder, color, pSize, kLumaQuality, 1, edge, reinterpret_cast<const f32*>(&settings));
}

void FilterAA::DrawLineMap(DrawHolder& holder, u32 viewSlot, const FilterAADrawArg& arg) {
    constexpr auto kFormat_Luma = static_cast<TextureFormat>(1);
    constexpr auto kFormat_Lines = static_cast<TextureFormat>(10);
    constexpr auto kFormat_LinesCompute = static_cast<TextureFormat>(30);
    constexpr auto kFormat_Weights = static_cast<TextureFormat>(30);
    constexpr auto kFormat_StorageA = static_cast<TextureFormat>(21);
    constexpr auto kFormat_StorageB = static_cast<TextureFormat>(24);
    constexpr auto kFormat_Stencil = static_cast<TextureFormat>(92);
    constexpr u32 kStorageWidth = 1024;
    constexpr f32 kThresholds[3] = {0.15f, 0.1f, 0.075f};
    constexpr f32 kContrasts[3] = {2.5f, 2.25f, 2.0f};
    constexpr s32 kWeightPresets = 4;
    enum : u32 { Slot_Color = 0, Slot_History = 1, Slot_Velocity = 2, Slot_Luma = 3, Slot_Lines = 4, Slot_Weights = 5,
                 Slot_Search = 6, Slot_Area = 7 };

    if (amount <= 0.0f) {
        CopyPicture(holder, arg);
        arg.pTarget->UnbindFrame(holder);
        return;
    }
    FilterAAView& view = GetView(viewSlot);
    TextureSamplerData& color = *arg.pColor;
    const u32 colorWidth = GetShownWidth(color);
    const u32 colorHeight = GetShownHeight(color);
    const f32 size[2] = {static_cast<f32>(colorWidth), static_cast<f32>(colorHeight)};
    f32 pixels[2];
    CalcPixelSize(pixels, *arg.pViewport, *arg.pTarget);
    const f32 targetSize[2] = {static_cast<f32>(static_cast<u32>(pixels[0])), static_cast<f32>(static_cast<u32>(pixels[1]))};
    const Viewport colorArea = MakeRectangle(0.0f, 0.0f, size[0], size[1]);

    const bool isCompute = lineCompute != 0;
    const bool hasStencil = !isCompute && lineStencil != 0;
    const bool stencilFromDepth = hasStencil && lineStencilFromDepth != 0;
    const bool hasHistory = lineHistory == 1;

    // the constants (the pixel passes take them as constants, the compute passes from the view's block)
    nn::util::Float4 constants[6] = {};
    constants[0] = {size[0], size[1], 1.0f / size[0], 1.0f / size[1]};
    f32 threshold = lineThreshold;
    u32 contrast = lineContrast;
    if (lineThresholdPreset < 3) {
        threshold = kThresholds[lineThresholdPreset];
        contrast = std::bit_cast<u32>(kContrasts[lineThresholdPreset]);
    }
    constants[1] = {threshold, std::bit_cast<f32>(contrast), 0.0f, 0.0f};
    constants[2] = {0.75f, 0.0f, 0.0f, 0.0f};
    if (hasHistory) {
        const f32 scale = (view.flags & FilterAAView::Flag_DoubleHistory) != 0 ? 2.0f : 1.0f;
        constants[3] = {scale, scale, scale, 0.0f};
    }
    constants[4] = {arg.historyScale, 1.0f / arg.historyScale, 0.0f, 0.0f};
    constants[5] = {0.001f, 0.0f, std::bit_cast<f32>(lineValue948), 0.0f};
    // the edge storage's rows: the pixels in 1024s, the rows rounded up to 64
    const u32 pixelCount = colorHeight * colorWidth;
    u32 storageRows = (pixelCount >> 10) + ((pixelCount & 0x3ff) != 0 ? 1 : 0);
    if ((storageRows & 0x3f) != 0) storageRows = (storageRows & 0x7fffc0) + 0x40;
    if (lineResolveCompute != 0 || isCompute) {
        UniformBlock& block = view.lineConstants;
        block.SetCurrentCopy(block.GetNextCopy());
        for (s32 i = 0; i < 6; ++i) block.WriteMember(i, constants[i]);
        block.FlushElement(0);
    }
    DrawState drawState;
    record::Initialize(drawState);
    drawState.depthTest = 0;
    drawState.depthWrite = 0;
    drawState.flags &= ~1u;

    // the luma, when it is not given
    DynamicTexture* pOwnLuma = nullptr;
    DynamicTexture* pLuma = arg.pLuma;
    if (pLuma == nullptr) {
        DynamicTextureDesc desc;
        desc.pName = "luma";
        desc.format = kFormat_Luma;
        desc.width = colorWidth;
        desc.height = colorHeight;
        desc.unk28 = lumaFormat;
        pOwnLuma = &record::AllocateTexture(holder, desc, engine::TexturePlace::LineMapLuma);
        view.colorSampler.Show(color);
        view.target.Show(*pOwnLuma, view.target.level, view.target.layer);
        for (s32 i = 1; i < RenderBuffer::ColorTargetCount; ++i) view.buffer.SetRenderTargetColor(i, nullptr);
        view.buffer.SetRenderTargetDepth(nullptr);
        view.buffer.SetRenderTargetColor(0, &view.target);
        view.buffer.SetVirtualSize(size[0], size[1]);
        view.buffer.SetPhysicalArea(size[0] <= 0.0f ? size[0] : 0.0f, 0.0f, size[0] <= 0.0f ? 0.0f : size[0], size[1]);
        const Viewport lumaViewport = record::MakeViewport(view.buffer);
        record::BeginTargets(view.buffer, holder, &lumaViewport, 1);
        record::SetViewport(lumaViewport, holder, view.buffer);
        record::Apply(drawState, holder);
        DrawLumaOfPreset(holder, view.colorSampler, size, lineLumaPreset);
        record::PopTarget(view.buffer, holder);
        pLuma = pOwnLuma;
    }

    // the edges into the line map
    DynamicTexture* pLines = nullptr;
    DynamicTexture* pStorage = nullptr;
    DynamicTexture* pStencil = nullptr;
    const auto allocate = [&](const char* pName, TextureFormat format, u32 width, u32 height, engine::TexturePlace place) {
        DynamicTextureDesc desc;
        desc.pName = pName;
        desc.format = format;
        desc.width = width;
        desc.height = height;
        return &record::AllocateTexture(holder, desc, place);
    };
    RenderBufferClearValues clearValues;
    clearValues.depth = 1.0f;
    bool drawsEdges = true;
    if (hasStencil) {
        pStencil = allocate("stencilDepth", kFormat_Stencil, colorWidth, colorHeight, engine::TexturePlace::LineMapStencil);
        view.depthTarget.Show(*pStencil, view.depthTarget.level, view.depthTarget.layer);
        if (stencilFromDepth) {
            // the stencil cleared with the line map
            pLines = allocate("lineMap", kFormat_LinesCompute, colorWidth, colorHeight, engine::TexturePlace::LineMapStencilLines);
            SetBufferArea(view, colorArea);
            view.buffer.SetRenderTargetDepth(&view.depthTarget);
            view.target.Show(*pLines, 0, 0);
            constexpr u32 kColorAndStencil = 0x101;
            record::SetUpTargets(view.buffer, holder, colorArea, kColorAndStencil, kColorAndStencil, clearValues);
            record::PopTarget(view.buffer, holder);
            Barrier(holder, view.buffer, kBarrier_Texture);
            Barrier(holder, view.target.texture, kBarrier_Texture);
            Barrier(holder, view.depthTarget.texture, kBarrier_Texture);
            for (s32 i = 0; i < RenderBuffer::ColorTargetCount; ++i) view.buffer.SetRenderTargetColor(i, nullptr);
            view.buffer.SetRenderTargetDepth(nullptr);
        }
    } else if (isCompute) {
        drawsEdges = false;
        pLines = allocate("lineMap", kFormat_LinesCompute, colorWidth, colorHeight, engine::TexturePlace::LineMapComputeLines);
        pStorage = allocate("edgeStorage", lineFormat == 0 ? kFormat_StorageB : kFormat_StorageA, kStorageWidth, storageRows,
                            engine::TexturePlace::LineMapEdgeStorage);
        // the line counts cleared
        const Viewport countsArea = MakeRectangle(0.0f, 0.0f, static_cast<f32>(GetShownWidth(view.lineCounts)),
                                                  static_cast<f32>(GetShownHeight(view.lineCounts)));
        SetBufferArea(view, countsArea);
        view.target.Show(view.lineCounts, 0, 0);
        record::SetUpTargets(view.buffer, holder, colorArea, 1, 1, clearValues);
        record::PopTarget(view.buffer, holder);
        Barrier(holder, view.buffer, kBarrier_Texture);
        Barrier(holder, view.target.texture, kBarrier_Texture);
        // the line map cleared
        view.target.Show(*pLines, view.target.level, view.target.layer);
        SetBufferArea(view, colorArea);
        record::SetUpTargets(view.buffer, holder, colorArea, 1, 1, clearValues);
        record::PopTarget(view.buffer, holder);
        Barrier(holder, view.target.texture, kBarrier_Texture);
        // the edges
        view.colorSampler.Show(*pLuma);
        const ShaderProgram& program = *pLineEdgeComputePrograms[lineFormat];
        record::BindProgram(program, holder);
        record::Image lines(*pLines);
        record::Image counts(view.lineCounts);
        record::Image storage(*pStorage);
        BindImageAt(holder, program, 0, lines.Get());
        BindImageAt(holder, program, 1, counts.Get());
        BindImageAt(holder, program, 2, storage.Get());
        BindLineConstants(holder, program, view);
        record::BindTexture(program, holder, Slot_Luma, view.colorSampler);
        record::Dispatch(holder, GetGroups16(size[0]), GetGroups16(size[1]), 1);
        Barrier(holder, lines.Get(), kBarrier_Shader);
        Barrier(holder, counts.Get(), kBarrier_Shader);
        Barrier(holder, storage.Get(), kBarrier_Shader);
        if (lineIndirect == 1) {
            // the weight pass's groups from the counts
            const ShaderProgram& arguments = *pLineArgumentsProgram;
            record::BindProgram(arguments, holder);
            counts.Get().Show(view.lineCounts, counts.Get().level, counts.Get().layer);
            BindImageAt(holder, arguments, 1, counts.Get());
            record::ResolveProgram(arguments.state.lock, arguments);
            record::BindBlock(view.lineArguments, holder, arguments.pStorageLocations[0].location, 0);
            record::Dispatch(holder, 1, 1, 1);
            record::FlushForRead(holder, view.lineArguments);
        }
    }
    if (drawsEdges) {
        if (pLines == nullptr) {
            pLines = allocate("lineMap", kFormat_Lines, colorWidth, colorHeight, engine::TexturePlace::LineMapLines);
        }
        view.colorSampler.Show(*pLuma);
        view.target.Show(*pLines, view.target.level, view.target.layer);
        SetBufferArea(view, colorArea);
        if (hasStencil) view.buffer.SetRenderTargetDepth(&view.depthTarget);
        record::BeginTargets(view.buffer, holder, &colorArea, 0);
        const Viewport edgeViewport = record::MakeViewport(view.buffer);
        record::SetViewport(edgeViewport, holder, view.buffer);
        const ShaderProgram& program = *pLineEdgePrograms[stencilFromDepth ? 1 : 0][hasStencil && !stencilFromDepth ? 1 : 0];
        record::BindProgram(program, holder);
        record::SetConstantVec4(program, holder, 0, &constants[0].x);
        record::SetConstantVec4(program, holder, 1, &constants[1].x);
        record::BindTexture(program, holder, Slot_Luma, view.colorSampler);
        DrawState edgeState;
        record::Initialize(edgeState);
        edgeState.depthTest = hasStencil ? 1 : 0;
        edgeState.depthWrite = hasStencil ? 1 : 0;
        edgeState.flags &= ~1u;
        record::Apply(edgeState, holder);
        DrawScreenQuad(holder);
        record::PopTarget(view.buffer, holder);
        Barrier(holder, view.target.texture, kBarrier_Texture);
        if (hasStencil) Barrier(holder, view.depthTarget.texture, kBarrier_Texture);
    }
    if (pOwnLuma != nullptr) record::FreeTexture(pOwnLuma);

    // the weights
    DynamicTexture* pWeights = allocate("weightMap", kFormat_Weights, colorWidth, colorHeight, engine::TexturePlace::LineMapWeights);
    const s32 weightPreset = lineWeightPreset > kWeightPresets - 1 ? 0 : lineWeightPreset;
    view.colorSampler.Show(*pLines);
    view.target.Show(*pWeights, view.target.level, view.target.layer);
    SetBufferArea(view, colorArea);
    if (!isCompute) {
        const Viewport weightViewport = record::MakeViewport(view.buffer);
        if (lineStencil == 0) {
            record::BeginTargets(view.buffer, holder, &weightViewport, 0);
        } else {
            view.buffer.SetRenderTargetDepth(&view.depthTarget);
            record::BeginTargets(view.buffer, holder, &weightViewport, 0);
            record::SetViewport(weightViewport, holder, view.buffer);
            // DOUBT: the game's clear color is a stack object it does not set on this path; zeros here
            const f32 clearColor[4] = {};
            const Viewport clearViewport = record::MakeViewport(view.buffer);
            record::ClearTarget(view.buffer, holder, 0, record::ClearFlag::Color, clearColor, 0, clearViewport, 1.0f);
        }
        record::SetViewport(weightViewport, holder, view.buffer);
        const ShaderProgram& program = *pLineWeightPrograms[weightPreset];
        record::BindProgram(program, holder);
        record::SetConstantVec4(program, holder, 0, &constants[0].x);
        record::SetConstantVec4(program, holder, 2, &constants[2].x);
        record::SetConstantVec4(program, holder, 3, &constants[3].x);
        record::BindTexture(program, holder, Slot_Lines, view.colorSampler);
        record::BindTexture(program, holder, Slot_Area, areaSampler);
        record::BindTexture(program, holder, Slot_Search, searchSampler);
        DrawState weightState;
        record::Initialize(weightState);
        weightState.depthTest = lineStencil;
        weightState.depthWrite = 0;
        weightState.flags &= ~1u;
        record::Apply(weightState, holder);
        DrawScreenQuad(holder);
        record::PopTarget(view.buffer, holder);
        // DOUBT: the game's barrier stages are a stack object it reuses; the texture's (2) here
        Barrier(holder, view.target.texture, kBarrier_Texture);
    } else {
        const Viewport weightViewport = record::MakeViewport(view.buffer);
        record::SetUpTargets(view.buffer, holder, weightViewport, 1, 1, clearValues);
        record::PopTarget(view.buffer, holder);
        Barrier(holder, view.target.texture, kBarrier_Texture);
        const ShaderProgram& program = *pLineWeightComputePrograms[weightPreset][lineFormat];
        record::BindProgram(program, holder);
        record::Image weights(*pWeights);
        record::Image counts(view.lineCounts);
        record::Image storage(*pStorage);
        BindImageAt(holder, program, 0, weights.Get());
        BindImageAt(holder, program, 1, counts.Get());
        BindImageAt(holder, program, 2, storage.Get());
        BindLineConstants(holder, program, view);
        record::BindTexture(program, holder, Slot_Lines, view.colorSampler);
        record::BindTexture(program, holder, Slot_Area, areaSampler);
        record::BindTexture(program, holder, Slot_Search, searchSampler);
        if (lineIndirect == 1) {
            record::DispatchIndirect(holder, view.lineArguments, 0, 0);
        } else {
            const f32 groups = static_cast<f32>(storageRows) / 64.0f;
            const s32 whole = static_cast<s32>(groups);
            record::Dispatch(holder, static_cast<u32>(whole + (groups != static_cast<f32>(whole) ? 1 : 0)), 1, 1);
        }
        Barrier(holder, weights.Get(), kBarrier_Shader);
        Barrier(holder, counts.Get(), kBarrier_Shader);
        Barrier(holder, storage.Get(), kBarrier_Shader);
    }
    record::FreeTexture(pLines);
    if (pStencil != nullptr) record::FreeTexture(pStencil);
    if (pStorage != nullptr) record::FreeTexture(pStorage);

    // the blend: into the target, a screen of its own (resizes) or the frame's history
    const TextureFormat targetFormat = arg.pTarget->GetRenderTargetColor(0)->texture.format;
    DynamicTexture* pScreen = nullptr;
    FilterAAHistory* pHistory = nullptr;
    bool isIntoTarget = true;
    if (!hasHistory) {
        if (resizes == 1) {
            pScreen = allocate("temporaryScreen", targetFormat, colorWidth, colorHeight, engine::TexturePlace::LineMapScreen);
            view.target.Show(*pScreen, view.target.level, view.target.layer);
            SetBufferArea(view, colorArea);
            isIntoTarget = false;
        }
    } else {
        pHistory = GetHistory(viewSlot, view.historyIndex, static_cast<u32>(targetFormat), size);
        view.target.Show(pHistory->texture, view.target.level, view.target.layer);
        SetBufferArea(view, colorArea);
        isIntoTarget = false;
    }
    if (lineResolveCompute == 0) {
        if (isIntoTarget) {
            record::BeginTargets(*arg.pTarget, holder, arg.pViewport, 0);
            record::SetViewport(*arg.pViewport, holder, *arg.pTarget);
        } else {
            const Viewport blendViewport = record::MakeViewport(view.buffer);
            record::BeginTargets(view.buffer, holder, &blendViewport, 0);
            record::SetViewportAlone(blendViewport, holder, view.buffer);
        }
        view.colorSampler.Show(*pWeights);
        const ShaderProgram& program = *pLineResolveProgram;
        record::BindProgram(program, holder);
        record::SetConstantVec4(program, holder, 0, &constants[0].x);
        record::SetConstantVec4(program, holder, 5, &constants[5].x);
        record::BindTexture(program, holder, Slot_Color, color);
        record::BindTexture(program, holder, Slot_Weights, view.colorSampler);
        record::Apply(drawState, holder);
        DrawScreenQuad(holder);
        if (isIntoTarget) {
            arg.pTarget->UnbindFrame(holder);
            record::FreeTexture(pWeights);
            return;
        }
        record::PopTarget(view.buffer, holder);
    } else {
        view.colorSampler.Show(*pWeights);
        const ShaderProgram& program = *pLineResolveComputeProgram;
        record::BindProgram(program, holder);
        record::Image output(isIntoTarget ? arg.pTarget->GetRenderTargetColor(0)->texture : view.target.texture);
        BindImageAt(holder, program, 0, output.Get());
        BindLineConstants(holder, program, view);
        record::BindTexture(program, holder, Slot_Color, color);
        record::BindTexture(program, holder, Slot_Weights, view.colorSampler);
        const f32* pSize = isIntoTarget ? targetSize : size;
        record::Dispatch(holder, GetGroups16(pSize[0]), GetGroups16(pSize[1]), 1);
        Barrier(holder, output.Get(), kBarrier_Shader);
    }
    record::FreeTexture(pWeights);

    if (hasHistory) {
        // this frame's with the frame before
        Barrier(holder, view.buffer, kBarrier_Texture);
        const u32 count = view.historyCount;
        const s32 before = static_cast<s32>(view.historyIndex + count - 1);
        const u32 index = static_cast<u32>(count != 0 ? before % static_cast<s32>(count) : before);
        FilterAAHistory& last = view.history[index > 1 ? 0 : index];
        record::BeginTargets(*arg.pTarget, holder, arg.pViewport, 0);
        record::SetViewport(*arg.pViewport, holder, *arg.pTarget);
        record::Apply(drawState, holder);
        if (last.isValid == 1) {
            // DOUBT: the game makes this sampler with its constructor (f_80ec8de0) and shows the texture on it
            TextureSamplerData velocity;
            const ShaderProgram& program = *pLineHistoryPrograms[arg.pVelocity != nullptr ? 1 : 0];
            record::BindProgram(program, holder);
            record::SetConstantVec4(program, holder, 0, &constants[0].x);
            record::SetConstantVec4(program, holder, 4, &constants[4].x);
            record::SetConstantVec4(program, holder, 5, &constants[5].x);
            record::BindTexture(program, holder, Slot_Color, pHistory->sampler);
            record::BindTexture(program, holder, Slot_History, last.sampler);
            if (arg.pVelocity != nullptr) {
                velocity.Initialize(*arg.pVelocity);
                record::BindTexture(program, holder, Slot_Velocity, velocity);
            }
            DrawScreenQuad(holder);
        } else {
            gsys::DrawFullTexture(holder, pHistory->sampler, {});
        }
        arg.pTarget->UnbindFrame(holder);
        return;
    }
    if (pScreen == nullptr) return;
    // the screen over the target
    Barrier(holder, view.buffer, kBarrier_Texture);
    record::BeginTargets(*arg.pTarget, holder, arg.pViewport, 0);
    record::SetViewport(*arg.pViewport, holder, *arg.pTarget);
    TextureSamplerData screen;
    screen.Initialize(*pScreen);
    gsys::DrawFullTexture(holder, screen, {});
    arg.pTarget->UnbindFrame(holder);
    record::FreeTexture(pScreen);
}

void FilterAA::DrawLuma(DrawHolder& holder, TextureSamplerData& color, const f32* pSize, s32 quality, u32 isAsked, const f32* pEdge,
                        const f32* pSettings) const {
    const f32 rcpFrame[4] = {1.0f / pSize[0], 1.0f / pSize[1], 0.0f, 0.0f};
    const f32 rcpFrameOpt[4] = {rcpFrame[0] * 0.5f, rcpFrame[1] * 0.5f, rcpFrame[0] * kRcpFrameOptScale, rcpFrame[1] * kRcpFrameOptScale};
    const f32 rcpFrameFull[4] = {rcpFrame[0], rcpFrame[1], rcpFrameOpt[0], rcpFrameOpt[1]};
    struct {
        f32 values[2];
        u32 value998;
        u32 zero;
    } values = {{values990[0], values990[1]}, value998, 0};
    const ShaderProgram& program = *pLumaPrograms[((quality > 4 ? 1u : 0u) | isAsked) & 1];
    record::BindProgram(program, holder);
    record::SetConstantVec4(program, holder, Constant_RcpFrame, rcpFrameFull);
    record::SetConstantVec4(program, holder, Constant_RcpFrameOpt, rcpFrameOpt);
    record::SetConstantVec4(program, holder, Constant_Values990, reinterpret_cast<const f32*>(&values));
    record::SetConstantVec4(program, holder, Constant_Edge, pEdge);
    record::SetConstantVec4(program, holder, Constant_Settings, pSettings);
    record::SetConstantFloat(program, holder, Constant_Depth, 0.0f);
    record::BindTexture(program, holder, kSlot_Color, color);
    DrawScreenQuad(holder);
}

void FilterAA::Draw(DrawHolder& holder, u32 viewSlot, const FilterAADrawArg& arg) {
    FilterAAView& first = GetView(viewSlot);
    first.drawState.depthTest = 0;
    first.drawState.depthWrite = 0;
    record::Apply(first.drawState, holder);

    const bool isDrawn = isOn == 1 && GetView(viewSlot).isOn == 1 && amount > 0.0f;
    if (!isDrawn) {
        CopyPicture(holder, arg);
        arg.pTarget->UnbindFrame(holder);
        TargetBarrier(holder, *arg.pTarget);
        return;
    }
    TargetBarrier(holder, *arg.pTarget);

    switch (type) {
        case Type::Reduce:
            DrawReduce(holder, viewSlot, arg);
            break;
        case Type::LineMap:
            DrawLineMap(holder, viewSlot, arg);
            break;
        case Type::Custom: {
            FilterAACustomArg custom;
            custom.pFilter = this;
            custom.pHolder = &holder;
            custom.viewSlot = viewSlot;
            custom.pTarget = arg.pTarget;
            custom.pViewport = arg.pViewport;
            custom.pColor = arg.pColor;
            custom.pTextureA = arg.pTextureA;
            custom.pTextureB = arg.pTextureB;
            custom.historyIndex = arg.historyIndex;
            pCustom->Draw(custom);
            break;
        }
        case Type::Fxaa:
            DrawFxaa(holder, viewSlot, arg);
            break;
        default:
            break;
    }
    TargetBarrier(holder, *arg.pTarget);
}

void FilterAA::DrawFxaa(DrawHolder& holder, u32 viewSlot, const FilterAADrawArg& arg) {
    const TextureData& color = *arg.pColor;
    const bool isReprojected = arg.pTextureA != nullptr && arg.pTextureB != nullptr && reprojects != 0;
    FilterAAView& view = GetView(viewSlot);
    RenderBuffer* pTarget = arg.pTarget;
    const Viewport* pViewport = arg.pViewport;
    const u32 colorWidth = GetShownWidth(color);
    const u32 colorHeight = GetShownHeight(color);

    // The picture's size in the target's pixels
    f32 width = pViewport->bounds.x1 - pViewport->bounds.x0;
    f32 height = pViewport->bounds.y1 - pViewport->bounds.y0;
    if (IsTurned(pViewport->bounds.mode)) {
        const f32 turned = width;
        width = height;
        height = turned;
    }
    const f32(&area)[4] = pTarget->GetPhysicalArea();
    const u32 targetWidth = static_cast<u32>(((area[2] - area[0]) * width) / pTarget->GetVirtualWidth());
    const u32 targetHeight = static_cast<u32>(((area[3] - area[1]) * height) / pTarget->GetVirtualHeight());
    f32 size[2] = {static_cast<f32>(targetWidth), static_cast<f32>(targetHeight)};

    // DOUBT: the temporary target's locals (the game's own render buffer and viewport objects) are libs' LocalBuffer
    record::LocalBuffer temp;
    record::LocalColorTarget tempColor;
    DynamicTexture* pTemp = nullptr;
    const bool isOwnTarget =
        resizes == 1 && !((static_cast<f32>(colorWidth) == size[0] && static_cast<f32>(colorHeight) == size[1]) ||
                          (depthMode != DepthMode_None && pTarget->GetRenderTargetDepth() != nullptr));
    if (isOwnTarget) {
        DynamicTextureDesc desc;
        desc.pName = "temp_target";
        desc.format = pTarget->GetRenderTargetColor(0)->texture.format;
        desc.width = colorWidth;
        desc.height = colorHeight;
        pTemp = &record::AllocateTexture(holder, desc, engine::TexturePlace::FilterAATemp);
        tempColor.SetTexture(pTemp);
        size[0] = static_cast<f32>(colorWidth);
        size[1] = static_cast<f32>(colorHeight);
        temp.buffer.SetVirtualSize(size[0], size[1]);
        temp.buffer.SetPhysicalArea(0.0f, 0.0f, size[0], size[1]);
        temp.buffer.SetRenderTargetColor(0, &tempColor.Get());
        temp.viewport.vtable = record::GetViewportVirtuals();
        // DOUBT: the game's viewport is made by its constructor (f_80ec5770); only its corners are set here
        temp.viewport.bounds.x0 = size[0] <= 0.0f ? size[0] : 0.0f;
        temp.viewport.bounds.y0 = 0.0f;
        temp.viewport.bounds.x1 = size[0];
        temp.viewport.bounds.y1 = size[1];
        pTarget = &temp.buffer;
        pViewport = &temp.viewport;
    }

    const f32 rcpFrame[4] = {1.0f / size[0], 1.0f / size[1], 1.0f / size[0] * 0.5f, 1.0f / size[1] * 0.5f};
    const f32 rcpFrameOpt[4] = {rcpFrame[2], rcpFrame[3], rcpFrame[0] * kRcpFrameOptScale, rcpFrame[1] * kRcpFrameOptScale};
    f32 edgeX = 1.0f;
    f32 edgeY = 1.0f;
    if (preset < 3) {
        edgeX = kEdgeScales[0][preset];
        edgeY = kEdgeScales[1][preset];
    }
    f32 edge[4] = {edgeX * kHighQualityScale, edgeY * kHighQualityScale, 1.0f, 1.0f};
    if (quality < kHighQuality) {
        edge[0] = edgeX;
        edge[1] = edgeY;
    }
    struct {
        f32 values[2];
        u32 value998;
        u32 zero;
    } values = {{values990[0], values990[1]}, value998, 0};
    struct {
        f32 subpixel;
        u32 value7e8;
        f32 rcpSpan;
        f32 scale;
    } settings = {subpixel, value7e8, 1.0f / (edgeSpan * 8.0f), edgeScale * kEdgeScaleFactor};

    view.colorSampler.Show(color);
    DynamicTexture* pOwnLuma = nullptr;
    if (hasLuma == 1) {
        DynamicTexture* pLuma = arg.pLuma;
        if (pLuma == nullptr) {
            DynamicTextureDesc desc;
            desc.pName = "luma";
            desc.format = static_cast<TextureFormat>(1);
            desc.unk28 = lumaFormat;
            desc.width = static_cast<u32>(size[0]);
            desc.height = static_cast<u32>(size[1]);
            pLuma = &record::AllocateTexture(holder, desc, engine::TexturePlace::FilterAALuma);
            view.target.Show(*pLuma, view.target.level, view.target.layer);
            for (s32 i = 1; i < RenderBuffer::ColorTargetCount; ++i) view.buffer.SetRenderTargetColor(i, nullptr);
            view.buffer.SetRenderTargetDepth(nullptr);
            view.buffer.SetRenderTargetColor(0, &view.target);
            view.buffer.SetVirtualSize(size[0], size[1]);
            view.buffer.SetPhysicalArea(size[0] <= 0.0f ? size[0] : 0.0f, size[1] <= 0.0f ? size[1] : 0.0f, size[0] <= 0.0f ? 0.0f : size[0],
                                        size[1] <= 0.0f ? 0.0f : size[1]);
            Viewport lumaViewport;
            lumaViewport.vtable = record::GetViewportVirtuals();
            lumaViewport.bounds = CalcViewportBounds(view.buffer.GetVirtualWidth(), view.buffer.GetVirtualHeight(), s_ViewportMode);
            record::BeginTargets(view.buffer, holder, &lumaViewport, 1);
            record::SetViewport(lumaViewport, holder, view.buffer);
            DrawLuma(holder, view.colorSampler, size, quality, 0, edge, reinterpret_cast<const f32*>(&settings));
            record::PopTarget(view.buffer, holder);
            record::BarrierStages stages;
            stages.flags = 2;
            record::Barrier(view.target.texture.memory, holder, stages);
            pOwnLuma = pLuma;
        }
        view.lumaSampler.Show(*pLuma);
    } else {
        view.lumaSampler.Show(*static_cast<const TextureData*>(gsys::scene::GetSystemTextures().pFluid));   // (the primitive texture 2)
    }

    bool hasColor = false;
    for (s32 i = 0; i < RenderBuffer::ColorTargetCount; ++i) hasColor |= pTarget->GetRenderTargetColor(i) != nullptr;
    const char* pName = !hasColor && pTarget->GetRenderTargetDepth() == nullptr ? "Empty" : engine::pEmptyString;
    record::PushTarget(holder, *pTarget, pName);
    record::SetTargets(*pTarget, holder, 0, 0);
    record::SetViewport(*pViewport, holder, *pTarget);

    f32 depth = 0.0f;
    if (depthMode != DepthMode_None && pTarget->GetRenderTargetDepth() != nullptr) {
        if (depthMode < DepthMode_None) view.drawState.depthFunc = static_cast<u8>(depthMode + 1);
        view.drawState.depthTest = 1;
        view.drawState.depthWrite = 0;
        record::Apply(view.drawState, holder);
        depth = depthValue;
    }
    const f32 blend = 1.0f - amount;
    const u32 hasLumaIndex = hasLuma;
    const s32 qualityIndex = quality > QualityCount - 1 ? 0 : quality;
    const u32 belowOne = amount != 1.0f ? 1 : 0;
    const f32 gamma = isGamma == 0 ? 1.0f : kInverseGamma;

    if (!isReprojected) {
        const ShaderProgram& program = *(variant == 0 ? pFxaaPrograms[hasLumaIndex][belowOne][qualityIndex]
                                                      : pVariantPrograms[hasLumaIndex][qualityIndex][variant > 3 ? 0 : variant - 1]);
        record::BindProgram(program, holder);
        // DOUBT: the game writes the first constant through the system constants' buffer, the others through the
        // render manager's (inlined shader_uniform_block_bind); both are SetConstantVec4 here
        record::SetConstantVec4(program, holder, Constant_RcpFrame, rcpFrame);
        record::SetConstantVec4(program, holder, Constant_RcpFrameOpt, rcpFrameOpt);
        record::SetConstantVec4(program, holder, Constant_Values990, reinterpret_cast<const f32*>(&values));
        record::SetConstantVec4(program, holder, Constant_Edge, edge);
        record::SetConstantVec4(program, holder, Constant_Settings, reinterpret_cast<const f32*>(&settings));
        record::SetConstantFloat(program, holder, Constant_Blend, blend);
        record::SetConstantFloat(program, holder, Constant_Gamma, gamma);
        record::SetConstantFloat(program, holder, Constant_Depth, depth);
        record::BindTexture(program, holder, kSlot_Color, view.colorSampler);
        record::BindTexture(program, holder, kSlot_Luma, view.lumaSampler);
        DrawScreenQuad(holder);
    } else {
        const ShaderProgram& program =
            *(variant == 0 ? pReprojectPrograms[hasLumaIndex][arg.historyIndex][belowOne][qualityIndex]
                           : pVariantPrograms[hasLumaIndex][qualityIndex][variant > 3 ? 0 : variant - 1]);
        const TextureData& textureB = record::GetShown(arg.pTextureB);
        const f32 sizeScale = kSqrt2 / reprojectScale;
        const f32 sizeB[4] = {static_cast<f32>(GetShownWidth(textureB)), static_cast<f32>(GetShownHeight(textureB)),
                              sizeScale * static_cast<f32>(GetShownWidth(textureB)), sizeScale * static_cast<f32>(GetShownHeight(textureB))};
        // DOUBT: the products below are written plainly; the game's fused order is not checked
        f32 current[4][4];
        MultiplyAffine(current, view.projection, view.view);
        nn::util::MatrixRowMajor4x4f inverse{};
        nn::util::MatrixInverse(&inverse, reinterpret_cast<const nn::util::MatrixRowMajor4x4f&>(current));
        f32 last[4][4];
        MultiplyAffine(last, view.lastProjection, view.lastView);
        // to the texture's coordinates: x / 2 + w / 2, -y / 2 + w / 2
        f32 rows[4][4];
        for (s32 j = 0; j < 4; ++j) {
            const f32 zero0 = last[0][j] * 0.0f;
            const f32 zero01 = zero0 + last[1][j] * 0.0f;
            rows[0][j] = last[0][j] * 0.5f + last[1][j] * 0.0f + last[2][j] * 0.0f + last[3][j] * 0.5f;
            rows[1][j] = zero0 + last[1][j] * -0.5f + last[2][j] * 0.0f + last[3][j] * 0.5f;
            rows[2][j] = last[2][j] + zero01 + last[3][j] * 0.0f;
            rows[3][j] = last[3][j] + zero01 + last[2][j] * 0.0f;
        }
        f32 reprojection[4][4];
        for (s32 i = 0; i < 4; ++i) {
            for (s32 j = 0; j < 4; ++j) {
                reprojection[i][j] = inverse.m[0][j] * rows[i][0] + inverse.m[1][j] * rows[i][1] + inverse.m[2][j] * rows[i][2] +
                                     inverse.m[3][j] * rows[i][3];
            }
        }
        record::BindProgram(program, holder);
        record::SetConstantVec4(program, holder, Constant_RcpFrame, rcpFrame);
        record::SetConstantVec4(program, holder, Constant_RcpFrameOpt, rcpFrameOpt);
        record::SetConstantVec4(program, holder, Constant_Values990, reinterpret_cast<const f32*>(&values));
        record::SetConstantVec4(program, holder, Constant_Edge, edge);
        record::SetConstantVec4(program, holder, Constant_Settings, reinterpret_cast<const f32*>(&settings));
        record::SetConstantFloat(program, holder, Constant_Gamma, gamma);
        record::SetConstantMatrix44(program, holder, Constant_Reprojection, &reprojection[0][0]);
        record::SetConstantVec4(program, holder, Constant_Size, sizeB);
        record::SetConstantVec4(program, holder, Constant_InverseRow, inverse.m[0]);
        record::SetConstantVec4(program, holder, Constant_ProjectionRow, current[0]);
        record::SetConstantFloat(program, holder, Constant_Depth, depth);
        record::SetConstantFloat(program, holder, Constant_Blend, blend);
        record::BindTexture(program, holder, kSlot_Color, view.colorSampler);
        record::BindTexture(program, holder, kSlot_Luma, view.lumaSampler);
        record::BindTexture(program, holder, kSlot_TextureB, *arg.pTextureB);
        record::BindTexture(program, holder, kSlot_TextureA, *arg.pTextureA);
        DrawScreenQuad(holder);
    }

    pTarget->UnbindFrame(holder);
    if (pOwnLuma != nullptr) record::FreeTexture(pOwnLuma);
    if (pTarget != arg.pTarget) {
        TextureSamplerData sampler;
        sampler.Initialize(*pTemp);
        record::BeginTargets(*arg.pTarget, holder, arg.pViewport, 0);
        record::SetViewport(*arg.pViewport, holder, *arg.pTarget);
        gsys::DrawFullTexture(holder, sampler, {});
        arg.pTarget->UnbindFrame(holder);
        record::FreeTexture(pTemp);
    }
}

}  // namespace agl
