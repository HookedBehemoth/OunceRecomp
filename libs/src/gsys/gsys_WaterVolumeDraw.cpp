#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_MaterialBind.h"
#include "gsys/gsys_RenderJob.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_Water.h"

namespace gsys {

namespace {

constexpr u32 kColor0 = 1u << 0;
constexpr u32 kColor1 = 1u << 1;
constexpr u32 kDepth = 1u << 8;
constexpr f32 kFarDistance = 50000.0f;

constexpr u32 kColorMaskX = 0x1;
constexpr u32 kColorMaskXy = 0x3;
constexpr u32 kColorMaskAll = 0xf;
constexpr u32 kColorMaskXX = 0x11;   // x of two targets
constexpr u32 kTargetColorMask = 0xf;
constexpr u32 kTwoTargetsMask = 0xff;
constexpr u8 kDepthLess = 4;
constexpr u8 kCullFront = 1;
constexpr u8 kCullBack = 2;
constexpr u8 kBlendOne = 2;
constexpr u8 kBlendAdd = 1;

/// The program's two options: what it draws, and the volumes' shape
enum Step : u32 { Step_SurfaceDepth, Step_FrontInfo, Step_Addition, Step_Merge };
enum Shape : u32 { Shape_Primitive, Shape_Surface, Shape_Model };
constexpr u32 kOption_Step = 0;
constexpr u32 kOption_Shape = 1;

/// What a step draws of the actors' volumes and of the model volumes
struct StepShapes {
    Step step = Step_SurfaceDepth;
    Shape actor = Shape_Primitive;
    bool isSurface = false;
};

/// The pictures the merge reads
struct MergeInputs {
    agl::record::Sampler surfaceDepth{false};
    agl::record::Sampler frontInfo{false};
    agl::record::Sampler frontDepth{false};
    agl::record::Sampler addition{false};

    void Bind(agl::DrawHolder& holder, const agl::ShaderProgram& program) {
        constexpr u32 kSlot_SurfaceDepth = 0;
        constexpr u32 kSlot_FrontInfo = 1;
        constexpr u32 kSlot_FrontDepth = 2;
        constexpr u32 kSlot_Addition = 4;
        surfaceDepth.Bind(holder, program, kSlot_SurfaceDepth);
        frontInfo.Bind(holder, program, kSlot_FrontInfo);
        frontDepth.Bind(holder, program, kSlot_FrontDepth);
        addition.Bind(holder, program, kSlot_Addition);
    }
};

const agl::UniformBlock& GetViewBlock(RmViewRecord& view) {
    RenderViewCamera& camera = *view.pCameras;
    camera.flags46a |= RenderViewCamera::Flag46a_Started;
    return camera.viewBlock;
}

const agl::UniformBlock& GetEnvBlock(RmViewRecord& view) {
    JobEnvBlock& env = *reinterpret_cast<JobPass&>(view).pEnvs;
    if (__atomic_fetch_or(&env.written, 1u, __ATOMIC_ACQ_REL) == 0) view.WriteEnvBlock(0);
    return env.block;
}

void BindBlock(agl::DrawHolder& holder, const agl::ShaderProgram& program, const agl::UniformBlock& block, u32 slot, s32 element = 0) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, block, program.GetUniformBlockLocation(slot), element);
}

void DrawPrimitive(agl::DrawHolder& holder, const agl::VertexArray& vertices, const agl::IndexStream& indices) {
    agl::record::BindVertexStates(holder, vertices);
    agl::record::BindVertexBuffers(holder, vertices);
    agl::record::DrawIndices(holder, indices, indices.primitive, 1);
}

void DrawActorVolume(agl::DrawHolder& holder, const WaterVolumeItem& item, Shape shape) {
    const agl::PrimitiveShapeMeshes& meshes = agl::record::GetShapeMeshes();
    const agl::PrimitiveShapeVertexArrays& arrays = agl::record::GetShapeVertexArrays();
    if (shape == Shape_Surface) {
        // (the members' names are guesses: this mesh is the unit rectangle)
        DrawPrimitive(holder, arrays.sphere, reinterpret_cast<const agl::IndexStream&>(meshes.sphere));
    } else if (item.shapeKind == PhysicsShape::Kind_WaterA) {
        DrawPrimitive(holder, arrays.box, meshes.boxTriangles);
    } else if (item.shapeKind == PhysicsShape::Kind_WaterB) {
        DrawPrimitive(holder, arrays.cylinder, meshes.cylinders[1]);
    }
}

/// A volume's shape of its model (water_volume_draw_shape)
void DrawModelVolume(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 viewSlot, const WaterVolumeItem& item,
                     const ModelInstance* pInstance, bool isSurface) {
    constexpr u32 kSlot_Shape = 2;
    const ShapeListItem* pShape = isSurface ? item.pSurfaceShape : item.pVolumeShape;
    if (pShape == nullptr) return;
    if (pInstance != nullptr) {
        BindBlock(holder, program, *pInstance->pUniformBlock, kSlot_Shape, static_cast<s32>(pInstance->GetElement(pInstance->GetCopy())));
    } else {
        const nn::g3d::ShapeObj& object = pShape->pModel->pShapeEntries[pShape->entryIndex];
        constexpr u32 kHasBlock = 1u << 0;
        if ((object.GetFlags() & kHasBlock) != 0 && object.GetShapeBlockSlot(0) != nullptr) {
            agl::record::ResolveProgram(program.state.lock, program);
            BindShapeBlock(holder.pCommands, object, program.GetUniformBlockLocation(kSlot_Shape), viewSlot, 0);
        }
    }
    BindVertexInput(reinterpret_cast<const ShapeResource&>(*pShape->pSlots), holder.pCommands, 0);
    DrawShapeLod(reinterpret_cast<const agl::ShapeResource&>(*pShape->pSlots), holder.pCommands, 0, 1);
}

/// The program of a step and its blocks
const agl::ShaderProgram& BeginStep(agl::DrawHolder& holder, const agl::ShaderProgramVariations& variations, Step step, Shape shape,
                                    const WaterVolumeViewList& list, const agl::UniformBlock& viewBlock,
                                    const agl::UniformBlock& envBlock, MergeInputs* pInputs) {
    const u32 index = variations.GetOptionStride(kOption_Step) * step + variations.GetOptionStride(kOption_Shape) * shape;
    const agl::ShaderProgram& program = *variations.GetVariation(index);
    agl::record::BindProgram(holder, program);
    if (pInputs != nullptr) pInputs->Bind(holder, program);
    constexpr u32 kSlot_View = 0;
    constexpr u32 kSlot_Env = 1;
    BindBlock(holder, program, viewBlock, kSlot_View);
    BindBlock(holder, program, envBlock, kSlot_Env);
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, list.table, program.GetStorageBlockLocation(0), 0);
    return program;
}

/// One picture: the actors' volumes, then the model volumes
void DrawStep(agl::DrawHolder& holder, const agl::ShaderProgramVariations& variations, StepShapes step, const WaterVolumeViewList& list,
              u32 viewSlot, RmViewRecord& view, MergeInputs* pInputs = nullptr) {
    constexpr u32 kSlot_Volume = 3;
    const agl::UniformBlock& viewBlock = GetViewBlock(view);
    const agl::UniformBlock& envBlock = GetEnvBlock(view);
    if (list.hasActorVolume == 1) {
        const agl::ShaderProgram& program = BeginStep(holder, variations, step.step, step.actor, list, viewBlock, envBlock, pInputs);
        for (s32 i = 0; i < list.count; i++) {
            const WaterVolumeItem& item = *list.ppItems[i];
            if ((item.flags & WaterVolumeItem::Flag_FromModel) != 0) continue;
            BindBlock(holder, program, *list.ppBlocks[item.GetIndex()], kSlot_Volume);
            DrawActorVolume(holder, item, step.actor);
        }
    }
    if (list.hasModelVolume == 1) {
        const agl::ShaderProgram& program = BeginStep(holder, variations, step.step, Shape_Model, list, viewBlock, envBlock, pInputs);
        for (s32 i = 0; i < list.count; i++) {
            const WaterVolumeItem& item = *list.ppItems[i];
            if ((item.flags & WaterVolumeItem::Flag_FromModel) == 0) continue;
            BindBlock(holder, program, *list.ppBlocks[item.GetIndex()], kSlot_Volume);
            DrawModelVolume(holder, program, viewSlot, item, item.pModel->pInstanceSet != nullptr ? item.pInstance : nullptr, step.isSurface);
        }
    }
}

void SetColorMask(agl::DrawState& state, u32 targets, u32 mask) { state.colorMask = (state.colorMask & ~targets) | mask; }

agl::DynamicTexture& Allocate(agl::DrawHolder& holder, const char* pName, u32 format, u32 width, u32 height, engine::TexturePlace place) {
    constexpr u32 kTextureOption = 4;   // (DynamicTextureDesc::unk30, meaning unknown)
    agl::DynamicTextureDesc desc;
    desc.pName = pName;
    desc.format = format;
    desc.width = width;
    desc.height = height;
    desc.unk30 = kTextureOption;
    return agl::record::AllocateTexture(holder, desc, place);
}

}  // namespace

void WaterVolumeObject::Draw(agl::DrawHolder& holder, u32 viewSlot, RmViewRecord& view, RenderPassConfig& config) {
    constexpr u32 kQueueItems = 0xc0000;   // the water's records of the first queue
    constexpr u32 kFormat_Merge = 0x2f;
    constexpr u32 kFormat_Depth = 0x5c;
    constexpr u32 kFormat_Distance = 0x14;
    constexpr u32 kFormat_FrontInfo = 0x09;
    constexpr u32 kFormat_Addition = 0x19;
    constexpr u32 kDivisor = 4;

    auto& shown = reinterpret_cast<agl::TextureSamplerData&>(texture);
    shown.Show(reinterpret_cast<const agl::RegisteredTextureData&>(noTexture));
    if ((flags & Flag_Enabled) == 0) {
        flags &= ~(Flag_Enabled | Flag_Drawn);
        return;
    }
    const WaterVolumeViewList& list = GetViewList(viewSlot);
    const RenderQueue* pQueue = view.pQueues;
    const bool hasItems = pQueue != nullptr && (pQueue->presentMask & kQueueItems) != 0 && pQueue->recordCount > 0;
    if (!hasItems && list.count == 0) {
        flags &= ~Flag_Drawn;
        return;
    }
    flags |= Flag_Drawn;

    const f32* pArea = config.GetEntry(viewSlot).scissor;
    const u32 width = static_cast<u32>(pArea[2] - pArea[0]) / kDivisor;
    const u32 height = static_cast<u32>(pArea[3] - pArea[1]) / kDivisor;
    using Place = engine::TexturePlace;
    agl::DynamicTexture& merge = Allocate(holder, "merge", kFormat_Merge, width, height, Place::WaterVolumeMerge);
    pTexture = &merge;
    shown.Show(merge);
    void* pDepth = &Allocate(holder, "depth", kFormat_Depth, width, height, Place::WaterVolumeDepth);
    void* pSurfaceDepth = &Allocate(holder, "closest_surface_depth", kFormat_Distance, width, height, Place::WaterVolumeSurfaceDepth);
    void* pFrontInfo = &Allocate(holder, "closest_front_info", kFormat_FrontInfo, width, height, Place::WaterVolumeFrontInfo);
    void* pFrontDepth = &Allocate(holder, "closest_front_depth", kFormat_Distance, width, height, Place::WaterVolumeFrontDepth);
    void* pAddition = &Allocate(holder, "addition", kFormat_Addition, width, height, Place::WaterVolumeAddition);

    const agl::ShaderProgramVariations& variations = *pProgram->pVariations;
    agl::record::LocalColorTarget color;
    agl::record::LocalColorTarget secondColor;
    agl::record::LocalDepthTarget depth;
    color.SetTexture(pSurfaceDepth);
    depth.SetTexture(pDepth);
    agl::record::LocalBuffer local;
    local.SetSize(agl::record::GetSize(color.Get()));
    local.buffer.SetRenderTargetColor(0, &color.Get());
    local.buffer.SetRenderTargetDepth(&depth.Get());
    agl::record::SetViewport(holder, local.viewport, local.buffer);
    const auto begin = [&](u32 targets, const agl::RenderBufferClearValues& values) {
        agl::record::SetUpTargets(holder, local.buffer, local.viewport, targets, targets, values);
    };

    // the nearest water surface
    agl::RenderBufferClearValues values;
    values.depth = 1.0f;
    for (auto& clear : values.colors) clear[0] = kFarDistance;
    begin(kColor0 | kDepth, values);
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = state.depthWrite = 1;
    state.depthFunc = kDepthLess;
    state.cullMode = kCullFront;
    state.flags &= ~kColor0;
    SetColorMask(state, kTargetColorMask, kColorMaskX);
    agl::record::Apply(holder, state);
    DrawStep(holder, variations, {Step_SurfaceDepth, Shape_Surface, true}, list, viewSlot, view);
    agl::record::PopTarget(holder);

    // the nearest front of a volume: what it is, and its distance
    color.SetTexture(pFrontInfo);
    secondColor.SetTexture(pFrontDepth);
    local.buffer.SetRenderTargetColor(1, &secondColor.Get());
    for (auto& clear : values.colors) clear[0] = 0.0f;
    begin(kColor0 | kColor1 | kDepth, values);
    agl::record::Initialize(state);
    state.depthTest = state.depthWrite = 1;
    state.depthFunc = kDepthLess;
    state.cullMode = kCullBack;
    state.flags &= ~(kColor0 | kColor1);
    SetColorMask(state, kTwoTargetsMask, kColorMaskXX);
    agl::record::Apply(holder, state);
    DrawStep(holder, variations, {Step_FrontInfo, Shape_Primitive, false}, list, viewSlot, view);
    agl::record::PopTarget(holder);

    // the volumes' fronts and backs added up
    local.buffer.SetRenderTargetColor(1, nullptr);
    color.SetTexture(pAddition);
    begin(kColor0, values);
    agl::record::Initialize(state);
    state.depthTest = state.depthWrite = 0;
    state.flags |= kColor0;
    SetColorMask(state, kTargetColorMask, kColorMaskXy);
    state.blend[0] = {kBlendOne, kBlendOne, kBlendOne, kBlendOne, kBlendAdd, kBlendAdd};
    for (u8 cullMode : {kCullBack, kCullFront}) {
        state.cullMode = cullMode;
        agl::record::Apply(holder, state);
        DrawStep(holder, variations, {Step_Addition, Shape_Primitive, false}, list, viewSlot, view);
    }
    agl::record::PopTarget(holder);
    scene::Barrier(holder, scene::kTargetBarrier);

    // all of it in one picture
    color.SetTexture(pTexture);
    for (auto& clear : values.colors) clear[0] = clear[1] = kFarDistance;
    begin(kColor0 | kDepth, values);
    agl::record::Initialize(state);
    state.depthTest = state.depthWrite = 1;
    state.depthFunc = kDepthLess;
    state.cullMode = kCullFront;
    state.flags &= ~kColor0;
    SetColorMask(state, kTargetColorMask, kColorMaskAll);
    agl::record::Apply(holder, state);
    {
        MergeInputs inputs;
        inputs.surfaceDepth.Set(pSurfaceDepth);
        inputs.frontInfo.Set(pFrontInfo);
        inputs.frontDepth.Set(pFrontDepth);
        inputs.addition.Set(pAddition);
        inputs.surfaceDepth.SetNearestMin();
        inputs.frontInfo.SetNearestMin();
        inputs.addition.SetNearestMin();
        DrawStep(holder, variations, {Step_Merge, Shape_Primitive, false}, list, viewSlot, view, &inputs);
    }
    agl::record::PopTarget(holder);
    scene::Barrier(holder, scene::kTargetBarrier);

    agl::record::FreeTexture(pDepth);
    agl::record::FreeTexture(pSurfaceDepth);
    agl::record::FreeTexture(pFrontInfo);
    agl::record::FreeTexture(pFrontDepth);
    agl::record::FreeTexture(pAddition);
}

}  // namespace gsys
