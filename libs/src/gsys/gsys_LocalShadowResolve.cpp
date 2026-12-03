// The local shadows' pass: each light's depth map, and its shadow drawn into the view's mask

#include <algorithm>
#include <cmath>

#include "agl/agl_DepthBufferDraw.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/util/util_Arithmetic.h"
#include "nn/vfx/vfx_System.h"
#include "sead/sead_Projection.h"

namespace gsys {

namespace {

using Matrix34 = nn::util::MatrixRowMajor4x3f;
using Matrix44 = nn::util::MatrixRowMajor4x4f;

constexpr s32 kTexture_Mask = scene::kTexture_LightDirection;
constexpr s32 kTexture_LinearDepth = 20;
constexpr s32 kTexture_HalfLinearDepth = 21;
constexpr s32 kTexture_Shared = 25;          // (shown to the casters too, meaning unknown)
constexpr u32 kBarrier_BeforeLight = 0x12;
constexpr u32 kBarrier_End = 0x92;
constexpr u32 kVfxMethod = 0xe;
constexpr u32 kVfxMethodMask = 1u << kVfxMethod;

agl::TextureSamplerData& GetData(agl::record::Sampler& sampler) { return reinterpret_cast<agl::TextureSamplerData&>(sampler.Get()); }

void BindUniform(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, const agl::UniformBlock& block) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, block, program.GetUniformBlockLocation(slot), 0);
}

void BindTexture(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, agl::TextureSamplerData& sampler) {
    agl::record::BindTexture(holder, program, slot, reinterpret_cast<agl::TextureSampler&>(sampler));
}

void BindEnv(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, RmViewRecord& view) {
    JobEnvBlock& env = *reinterpret_cast<JobPass&>(view).pEnvs;
    if (__atomic_fetch_or(&env.written, 1u, __ATOMIC_ACQ_REL) == 0) view.WriteEnvBlock(0);
    BindUniform(holder, program, slot, env.block);
}

void BindCamera(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, RmViewRecord& view) {
    RenderViewCamera& camera = *view.pCameras;
    camera.flags46a |= RenderViewCamera::Flag46a_Started;
    BindUniform(holder, program, slot, camera.viewBlock);
}

const Matrix34& GetInverseView(const RmViewRecord& view) {
    struct Camera {
        u8 unk00[0x30] = {};
        Matrix34 inverseView{};
    };
    return reinterpret_cast<const Camera*>(view.pCameras)->inverseView;
}

/// The values of the view's projection, by its class
struct ProjectionValues {
    f32 nearZ = 0.0f, farZ = 0.0f, fovy = 0.0f, aspect = 0.0f;

    explicit ProjectionValues(const void* pProjection) {
        const engine::Addresses& addresses = engine::GetAddresses();
        if (engine::HasVirtuals(pProjection, addresses.pPerspectiveVirtuals)) {
            Read<sead::PerspectiveProjection>(pProjection);
        } else if (engine::HasVirtuals(pProjection, addresses.pDirectProjectionVirtuals)) {
            Read<sead::DirectProjection>(pProjection);
        } else {
            // (a frustum given by its sides has the orthographic one's fields)
            Read<sead::OrthoProjection>(pProjection);
            const auto& ortho = *static_cast<const sead::OrthoProjection*>(pProjection);
            const bool isFrustum = engine::HasVirtuals(pProjection, addresses.pFrustumProjectionVirtuals);
            if (isFrustum) fovy = 2.0f * std::atan2((ortho.GetTop() - ortho.GetBottom()) * 0.5f, nearZ);
        }
    }

private:
    /// (the functions by name: the object's own table is the game's)
    template <typename T>
    void Read(const void* pProjection) {
        const auto& projection = *static_cast<const T*>(pProjection);
        nearZ = projection.T::GetNear();
        farZ = projection.T::GetFar();
        fovy = projection.T::GetFovy();
        aspect = projection.T::GetAspect();
    }
};

/// The projection's matrix, up to date
const Matrix44& GetProjectionMatrix(void* pProjection) {
    return *static_cast<const Matrix44*>(engine::GetCalls().projection_matrix(pProjection));
}

/// The inverse of a matrix whose last row is 0, 0, 0, 1, with each step rounded as in the game. Without a determinant
/// the result stays as it was
void Invert(Matrix44& out, const f32 (&a)[3][4]) {
    const f32* p = a[0];
    const f32* q = a[1];
    const f32* r = a[2];
    const f32 rq01 = r[0] * q[1], qr01 = q[0] * r[1], rq02 = r[0] * q[2], qr02 = q[0] * r[2];
    const f32 qr12 = r[2] * q[1], rq12 = r[1] * q[2];
    const f32 positive = std::fma(qr01, p[2], std::fma(qr12, p[0], rq02 * p[1]));
    const f32 negative = std::fma(qr02, p[1], std::fma(rq01, p[2], rq12 * p[0]));
    const f32 determinant = positive - negative;
    if (determinant == 0.0f) return;
    const f32 scale = 1.0f / determinant;
    const f32 minor12 = rq12 - qr12, minor20 = qr02 - rq02, minor01 = rq01 - qr01;
    const f32 w0 = r[0] * q[3] - q[0] * r[3];
    const f32 w1 = r[3] * q[1] - r[1] * q[3];
    const f32 w2 = r[2] * q[3] - r[3] * q[2];
    auto& m = out.m;
    m[0][0] = scale * std::fma(r[2], q[1], -(r[1] * q[2]));
    m[0][1] = scale * std::fma(-p[1], r[2], r[1] * p[2]);
    m[0][2] = scale * std::fma(q[2], p[1], -(q[1] * p[2]));
    m[0][3] = scale * std::fma(w2, p[1], std::fma(w1, p[2], minor12 * p[3]));
    m[1][0] = scale * std::fma(-q[0], r[2], r[0] * q[2]);
    m[1][1] = scale * std::fma(r[2], p[0], -(r[0] * p[2]));
    m[1][2] = scale * std::fma(-p[0], q[2], q[0] * p[2]);
    m[1][3] = scale * std::fma(-p[0], w2, std::fma(w0, p[2], minor20 * p[3]));
    m[2][0] = scale * std::fma(r[1], q[0], -(r[0] * q[1]));
    m[2][1] = scale * std::fma(-p[0], r[1], r[0] * p[1]);
    m[2][2] = scale * -std::fma(-q[1], p[0], q[0] * p[1]);
    m[2][3] = scale * std::fma(minor01, p[3], -std::fma(w1, p[0], w0 * p[1]));
    // (zeros: the signs they get in the game)
    const f32 r0z = r[2] * 0.0f - r[0] * 0.0f, r1z = r[2] * 0.0f - r[1] * 0.0f, r2z = r[1] * 0.0f - r[0] * 0.0f;
    const f32 q0z = q[1] * 0.0f - q[2] * 0.0f, q1z = q[2] * 0.0f - q[0] * 0.0f, q2z = q[0] * 0.0f - q[1] * 0.0f;
    m[3][0] = scale * std::fma(-q[1], r0z, std::fma(r1z, q[0], r2z * q[2]));
    m[3][1] = scale * std::fma(r0z, p[1], -std::fma(r1z, p[0], r2z * p[2]));
    m[3][2] = -(std::fma(q2z, p[2], std::fma(q0z, p[0], q1z * p[1])) * scale);
    m[3][3] = -(std::fma(minor01, p[2], std::fma(minor12, p[0], minor20 * p[1])) * scale);
}

/// What a light's program reads (of LocalShadowBlock's 0x200 bytes)
constexpr usize kBlockSize = 0x180;

/// One run of the pass for a view
class Renderer {
public:
    Renderer(LocalShadowManager& shadows, agl::DrawHolder& holder, RmViewRecord& view, RenderPipeline& pipeline,
             const LocalShadowViewCamera& camera)
        : m_Shadows(shadows), m_Holder(holder), m_View(view), m_Pipeline(pipeline), m_Camera(camera), m_Linear(true) {
        constexpr s32 kDepthKind_Half = 1;
        m_IsHalf = scene::GetDepthKind(pipeline) == kDepthKind_Half;
        agl::record::SetTargetTexture(m_Color.Get(), *static_cast<const agl::record::ShownTexture*>(view.pTextures[kTexture_Mask]));
        agl::record::SetTargetTexture(m_Depth.Get(), GetDepth());
        m_Buffer.buffer.SetRenderTargetColor(0, &m_Color.Get());
        m_Buffer.buffer.SetRenderTargetDepth(&m_Depth.Get());
        m_Buffer.SetSize(agl::record::GetSize(m_Color.Get()));
        agl::TextureSamplerData& linear = GetData(m_Linear);
        linear.desc.magFilter = linear.desc.minFilter = linear.desc.mipFilter = 0;
        linear.dirty |= kDirty_Filter;
        linear.Show(*static_cast<const agl::RegisteredTextureData*>(view.pTextures[m_IsHalf ? kTexture_HalfLinearDepth : kTexture_LinearDepth]));
    }

    void Draw(bool hasPostPass) {
        const bool hasResolve = (m_Shadows.flags & LocalManagerFlag::kResolve) != 0;
        for (s32 i = 0; i < m_Shadows.activeLightCount; i++) {
            const LocalShadowLightSlot& slot = *m_Shadows.ppActiveLights[i];
            LocalShadowLight& light = *slot.pLight;
            if ((light.flags & LocalLightFlag::kDrawDepth) == 0) continue;
            light.pDrawMarks[light.drawMarkCount - 1] = 0;
            m_Shadows.DrawLightMap(m_Holder, slot);
            light.pDrawMarks[light.drawMarkCount - 1] = 0;
            if (hasResolve) DrawLight(light);
            light.flags |= LocalLightFlag::kDrawn;
        }
        BeginMask();
        if (HasEffects()) DrawEffects();
        agl::record::PopTarget(m_Holder);
        if (hasPostPass && (m_Shadows.flags & LocalManagerFlag::kPostPass) != 0) DrawStoredMap();
        scene::Barrier(m_Holder, kBarrier_End);
    }

private:
    static constexpr u32 kDirty_Filter = 1u << 2;
    static constexpr u32 kDirty_Compare = 0x33;   // (the border, the wrap and the compare function)
    static constexpr u8 kWrap_Border = 5;
    static constexpr u8 kCompare_LessOrEqual = 4;
    static constexpr u8 kSamplerFlag_Unk2 = 1u << 2;
    static constexpr u32 kGreen = 1u << 1;
    static constexpr u32 kBlue = 1u << 2;
    static constexpr u32 kAlpha = 1u << 3;
    static constexpr u32 kAllChannels = 0xf;

    agl::record::ShownTexture& GetDepth() {
        auto& depths = reinterpret_cast<agl::DepthBufferDraw&>(m_Pipeline.pPassConfig->GetEntry(m_View.viewSlot).depthBuffer);
        return agl::record::GetShown(&depths.levels[m_IsHalf ? 1 : 0].kinds[agl::DepthLevel::Raw].samplers[agl::DepthLevel::Sampler_A]);
    }

    void BeginMask() {
        agl::record::SetViewport(m_Holder, m_Buffer.viewport, m_Buffer.buffer);
        agl::record::BeginTargets(m_Holder, m_Buffer.buffer, 0);
    }

    /// The light's shadow in the mask: its box is drawn
    void DrawLight(LocalShadowLight& light) {
        scene::Barrier(m_Holder, kBarrier_BeforeLight);
        BeginMask();
        if (light.aoType != 0 || light.shadowAlpha > 0.0f) {
            ApplyLightState(light);
            const auto& program = *reinterpret_cast<const agl::ShaderProgram*>(SelectLocalShadowResolveProgram(m_Shadows, light));
            agl::record::BindProgram(m_Holder, program);
            agl::record::Sampler map(true);
            ShowMap(GetData(map), light);
            BindTexture(m_Holder, program, 0, GetData(map));
            BindTexture(m_Holder, program, 1, GetData(m_Linear));
            BindUniform(m_Holder, program, 0, MakeBlock(light));
            BindEnv(m_Holder, program, 1, m_View);
            BindCamera(m_Holder, program, 2, m_View);
            const agl::VertexArray& vertices = agl::record::GetShapeVertexArrays().unk1e8;
            agl::record::BindVertexStates(m_Holder, vertices);
            agl::record::BindVertexBuffers(m_Holder, vertices);
            const agl::IndexStream& box = agl::record::GetShapeMeshes().boxTriangles;
            agl::record::DrawIndices(m_Holder, box, box.primitive, 1);
        }
        agl::record::PopTarget(m_Holder);
    }

    /// The darkest of the lights stays
    void ApplyLightState(const LocalShadowLight& light) {
        constexpr u8 kFactor_One = 2;
        constexpr u8 kEquation_Min = 4;
        constexpr u8 kDepthFunc = 7;   // (NVN's; its name was not looked up, nor the next one's)
        constexpr u8 kCullMode = 1;
        agl::DrawState state;
        agl::record::Initialize(state);
        state.depthTest = 1;
        state.depthWrite = 0;
        state.flags = 0xff;
        state.colorMask = (state.colorMask & ~kAllChannels) | (light.aoType != 0 ? kBlue : 0u) | (light.shadowAlpha > 0.0f ? kGreen : 0u);
        state.blend[0] = {kFactor_One, kFactor_One, kFactor_One, kFactor_One, kEquation_Min, kEquation_Min};
        state.depthFunc = kDepthFunc;
        state.cullMode = kCullMode;
        agl::record::Apply(m_Holder, state);
    }

    static void ShowMap(agl::TextureSamplerData& sampler, LocalShadowLight& light) {
        sampler.Show(reinterpret_cast<const agl::RegisteredTextureData&>(light.GetMap().sampler));
        for (f32& value : sampler.desc.borderColor) value = 1.0f;
        sampler.desc.wrap[0] = sampler.desc.wrap[1] = kWrap_Border;
        sampler.desc.compareFunc = kCompare_LessOrEqual;
        sampler.desc.flags |= agl::SamplerDesc::Flag_Compare;
        sampler.flags |= kSamplerFlag_Unk2;
        sampler.dirty |= kDirty_Compare;
    }

    agl::UniformBlock& MakeBlock(const LocalShadowLight& light) {
        const ProjectionValues projection(m_Camera.pProjection);
        const f32 nearZ = projection.nearZ;
        const f32 aspect = projection.aspect;
        const f32 tangent = nn::util::Tan(projection.fovy * 0.5f);
        LocalShadowBlock block;
        MakeBox(block, light);
        block.cameraWorld = GetInverseView(m_View);
        block.cameraNear = nearZ;
        block.cameraRange = projection.farZ - nearZ;
        block.tanAspect = tangent * aspect;
        block.negTan = -tangent;
        block.tanAspectZero = tangent * aspect * 0.0f;
        block.tanNegZero = tangent * -0.0f;
        FillLocalShadowLightValues(&block, light);
        const auto& view = m_Camera.pCamera->view.m;
        const nn::util::Float3& d = light.direction;
        f32* pDirection[3] = {&block.directionView.x, &block.directionView.y, &block.directionView.z};
        for (s32 i = 0; i < 3; i++) *pDirection[i] = std::fma(view[i][2], d.z, std::fma(view[i][1], d.y, view[i][0] * d.x));
        const agl::DynamicTextureShape& shape = GetData(m_Linear).shape;
        constexpr u16 kType_1dArray = 3;
        const u32 width = std::max<u32>(shape.width, 1);
        const u32 height = shape.type == kType_1dArray ? shape.height : std::max<u32>(shape.height, 1);
        block.invTargetSize = {1.0f / static_cast<f32>(width), 1.0f / static_cast<f32>(height)};
        return agl::GetUniformRing().Allocate(&block, kBlockSize);
    }

    /// The light's box to the screen, and the view to the box
    void MakeBox(LocalShadowBlock& block, const LocalShadowLight& light) {
        const auto& view = m_Camera.pCamera->view.m;
        const auto& box = light.boxMatrix.m;
        constexpr f32 kLastRow[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        f32 rows[3][4];
        for (s32 i = 0; i < 3; i++) {
            for (s32 j = 0; j < 4; j++) {
                const f32 sum = std::fma(box[2][j], view[i][2], std::fma(box[1][j], view[i][1], box[0][j] * view[i][0]));
                rows[i][j] = std::fma(kLastRow[j], view[i][3], sum);
            }
        }
        const auto& matrix = GetProjectionMatrix(m_Camera.pProjection).m;
        for (s32 i = 0; i < 4; i++) {
            for (s32 j = 0; j < 4; j++) {
                const f32 sum = std::fma(rows[2][j], matrix[i][2], std::fma(rows[1][j], matrix[i][1], rows[0][j] * matrix[i][0]));
                block.boxClip.m[i][j] = std::fma(kLastRow[j], matrix[i][3], sum);
            }
        }
        Invert(block.boxInverse, rows);
    }

    static VfxManager& GetVfx() { return scene::GetObject<VfxManager>(engine::GetAddresses().pVfxManager); }

    static bool HasEffects() {
        const VfxManager& vfx = GetVfx();
        if ((vfx.methodEnable & kVfxMethodMask) == 0) return false;
        if (vfx.pSystem->HasGroupEmitters(0, kVfxMethodMask)) return true;
        const s32 lastGroup = vfx.pSystem->GetLastGroup();
        return vfx.pSystem->HasGroupEmitters(lastGroup, kVfxMethodMask);
    }

    /// The effects' emitters that draw into the mask
    void DrawEffects() {
        constexpr u32 kTextureTable = 30;
        const engine::Calls& calls = engine::GetCalls();
        VfxManager& vfx = GetVfx();
        const s64 depthId = GetDepth().textureId;
        vfx.pSystem->SetCoreTexture(static_cast<s32>(calls.worker_index()), nn::gfx::DescriptorSlot(static_cast<u64>(depthId)));
        const auto& view = reinterpret_cast<const VfxDrawView&>(m_View);
        nn::vfx::CameraBlock block{};
        view.pCameras[m_IsHalf ? 1 : 0].CopyToCameraBlock(block);
        for (s32 i = 0; i < 3; i++) {
            const auto& m = block.view;
            block.eye[i] = -std::fma(m[2][i], m[2][3], std::fma(m[1][3], m[1][i], m[0][i] * m[0][3]));
        }
        const f32* pArea = m_Buffer.buffer.GetPhysicalArea();
        block.width = pArea[2] - pArea[0];
        block.height = pArea[3] - pArea[1];
        block.pGfxContext = &m_Holder;
        block.viewIndex = m_View.viewSlot;
        block.method = kVfxMethod;
        block.texture = view.textureTables[static_cast<u32>(view.textureTables.size()) > kTextureTable ? static_cast<s32>(kTextureTable) : 0].GetCurrentTexture();
        block.targetD0 = -1;
        block.targetD4 = -1;
        block.pGroups = view.pGroups;
        vfx.DrawMethodDispatch(reinterpret_cast<VfxGfxContext*>(&m_Holder), view.pGroups->groups, view.pGroups->count, kVfxMethodMask, block, true);
    }

    /// The stored map's shadow over the whole mask (f_831e5990)
    void DrawStoredMap() {
        BeginMask();
        if (m_Shadows.mode == LocalManagerMode::kOutside) DrawStoredMapInTarget();
        agl::record::PopTarget(m_Holder);
    }

    void DrawStoredMapInTarget() {
        agl::DrawState state;
        agl::record::Initialize(state);
        state.depthTest = 0;
        state.depthWrite = 0;
        state.flags &= ~1u;
        state.colorMask = (state.colorMask & ~kAllChannels) | kAlpha;
        agl::record::Apply(m_Holder, state);
        const agl::ShaderProgramVariations& variations = *m_Shadows.pStoredMapProgram->pVariations;
        const bool hasOption = (m_Shadows.flags & LocalManagerFlag::kStoredMapOption) != 0;
        const s32 variation = static_cast<s32>((hasOption ? variations.GetOptionStride(1) : 0u) + m_Shadows.storedMapKind * variations.GetOptionStride(0));
        const agl::ShaderProgram& program = *variations.GetVariation(static_cast<u32>(std::max(variation, 0)));
        agl::record::BindProgram(m_Holder, program);
        BindTexture(m_Holder, program, 0, reinterpret_cast<agl::TextureSamplerData&>(m_Shadows.depthMap.sampler));
        BindTexture(m_Holder, program, 1, GetData(m_Linear));
        BindTexture(m_Holder, program, 2, GetLightTexture());
        BindUniform(m_Holder, program, 0, agl::GetUniformRing().Allocate(&MakeStoredMapValues(), sizeof(StoredMapValues)));
        BindCamera(m_Holder, program, 1, m_View);
        BindEnv(m_Holder, program, 2, m_View);
        const agl::VertexArray& vertices = agl::record::GetShapeVertexArrays().screenQuad;
        agl::record::BindVertexStates(m_Holder, vertices);
        agl::record::BindVertexBuffers(m_Holder, vertices);
        DrawQuad();
    }

    /// What the stored map's program reads
    struct StoredMapValues {
        Matrix44 viewToMap{};
        f32 filterSize[2] = {};   // +0x40
        f32 unk48[2] = {};        // +0x48
        f32 fadeStart = 0.0f;     // +0x50
        f32 fadeEnd = 0.0f;       // +0x54
        f32 unk58[2] = {};
    };
    static_assert(sizeof(StoredMapValues) == 0x60);

    const StoredMapValues& MakeStoredMapValues() {
        const auto& map = m_Shadows.depthMap.shadowMatrix.m;
        const auto& inverse = GetInverseView(m_View).m;
        for (s32 i = 0; i < 4; i++) {
            for (s32 j = 0; j < 4; j++) {
                f32 sum = j == 3 ? map[i][3] : 0.0f;
                for (s32 k = 0; k < 3; k++) sum = std::fma(inverse[k][j], map[i][k], sum);
                m_StoredMapValues.viewToMap.m[i][j] = sum;
            }
        }
        const f32 size = std::fma(m_Shadows.filterSizes[1] - m_Shadows.filterSizes[0], __builtin_bit_cast(f32, m_Shadows.unkC2c), m_Shadows.filterSizes[0]);
        m_Shadows.unkB88 = size;
        m_StoredMapValues.filterSize[0] = m_StoredMapValues.filterSize[1] = size * (1.0f / 12288.0f);
        m_StoredMapValues.unk48[0] = m_Shadows.unkBa4;
        m_StoredMapValues.unk48[1] = m_Shadows.unkBa8;
        m_StoredMapValues.fadeStart = m_Shadows.staticShadowEnd;
        m_StoredMapValues.fadeEnd = m_Shadows.unkC24 + m_Shadows.staticShadowEnd;
        return m_StoredMapValues;
    }

    /// The sun's static shadow texture
    agl::TextureSamplerData& GetLightTexture() {
        constexpr usize kTexture = 0x480;
        return *reinterpret_cast<agl::TextureSamplerData*>(m_Pipeline.shadowModule.staticShadowDraw + kTexture);
    }

    void DrawQuad() {
        const auto& quad = reinterpret_cast<const agl::IndexStream&>(agl::record::GetShapeMeshes().screenQuad);
        agl::record::DrawIndices(m_Holder, quad, quad.primitive, 1);
    }

    LocalShadowManager& m_Shadows;
    agl::DrawHolder& m_Holder;
    RmViewRecord& m_View;
    RenderPipeline& m_Pipeline;
    const LocalShadowViewCamera& m_Camera;
    bool m_IsHalf = false;
    agl::record::LocalColorTarget m_Color;
    agl::record::LocalDepthTarget m_Depth;
    agl::record::LocalBuffer m_Buffer;
    agl::record::Sampler m_Linear;
    StoredMapValues m_StoredMapValues;
};

}  // namespace

void LocalShadowManager::Draw(agl::DrawHolder& holder, RmViewRecord& view, RenderPipeline& pipeline, const LocalShadowViewCamera& camera,
                              bool hasPostPass) {
    const LightDirectionReceiver* pReceiver = pipeline.shadowModule.pLightReceiver;
    if (pReceiver == nullptr || pReceiver->flags != 1 || (flags & LocalManagerFlag::kOff) != 0) return;
    for (u32 i = 0; i < passListCount; i++) {
        RmViewRecord* pView = pPassList[i].pView;
        scene::SetTexture(*pView, kTexture_Shared, view.pTextures[kTexture_Shared]);
        WritePassSystemTextureTable(pView, 0);
    }
    const engine::Calls& calls = engine::GetCalls();
    calls.lock_mutex(&mutex);
    Renderer(*this, holder, view, pipeline, camera).Draw(hasPostPass);
    calls.unlock_mutex(&mutex);
}

}  // namespace gsys
