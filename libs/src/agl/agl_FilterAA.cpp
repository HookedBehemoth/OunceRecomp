#include "agl/agl_FilterAA.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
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
        case Type::Mode2:
            DrawMode2(holder, viewSlot, arg);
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
