#include "gsys/gsys_WetMask.h"

#include <algorithm>
#include <cmath>

#include "agl/agl_DepthBufferDraw.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/vfx/vfx_System.h"

namespace gsys {

namespace {

using Matrix34 = nn::util::MatrixRowMajor4x3f;

constexpr u32 kFormat = 0x1e;
constexpr u32 kTextureOption = 4;     // (DynamicTextureDesc::unk30, meaning unknown)
constexpr u32 kHalfSize = 1;
constexpr u32 kQuarterSize = 2;
constexpr u32 kVfxMethod = 0xf;
constexpr u32 kVfxMethodMask = 1u << kVfxMethod;
constexpr u32 kChannelMask = 0xf;
constexpr u8 kBlendFactorOne = 2;
constexpr u8 kBlendEquation = 5;      // (NVN's; its name was not looked up)
constexpr u8 kDepthFunc = 7;          // (NVN's)
constexpr u8 kCullMode = 1;

template <typename T>
T& GetObject(const void* pAddress) { return **static_cast<T* const*>(pAddress); }

agl::TextureSamplerData& GetData(agl::record::Sampler& sampler) { return reinterpret_cast<agl::TextureSamplerData&>(sampler.Get()); }

/// The cameras of a view (the part read here)
struct Camera {
    u8 unk000[0x30] = {};
    Matrix34 inverseView{};               // +0x030 (meaning not established)
    u8 unk060[0x1a8 - 0x60] = {};
    f32 projection[4][4] = {};            // +0x1a8
    u8 unk1e8[0x228 - 0x1e8] = {};
    f32 nearFar[2] = {};                  // +0x228
    f32 value90 = 0.0f;                   // +0x230: what the effects' camera block calls so
    f32 value8c = 0.0f;                   // +0x234
    u8 unk238[4] = {};
    f32 value94 = 0.0f;                   // +0x23c
    u8 unk240[8] = {};
    f32 value98 = 0.0f;                   // +0x248
    f32 value9c = 0.0f;                   // +0x24c
    u8 unk250[0x3e0 - 0x250] = {};
    agl::UniformBlock block;              // +0x3e0
    u8 unk468[0x46a - 0x3e0 - sizeof(agl::UniformBlock)] = {};
    u8 flags = 0;                         // +0x46a
    u8 unk46b[0x480 - 0x46b] = {};
    static constexpr u8 Flag_Read = 1u << 0;
};
static_assert(NN_OFFSETOF(Camera, projection) == 0x1a8);
static_assert(NN_OFFSETOF(Camera, block) == 0x3e0);
static_assert(NN_OFFSETOF(Camera, flags) == 0x46a);
static_assert(sizeof(Camera) == 0x480);

/// The parts of a view that are read here
struct WetView {
    struct TextureList {
        u32 count = 0;
        u32 unk04 = 0;
        const u64* pCopies = nullptr;    // +0x08: addresses of the copies, one of which is current
        u8 current = 0;                  // +0x10
        u8 unk11[7] = {};
    };
    static_assert(sizeof(TextureList) == 0x18);
    static constexpr s32 TextureList_Effects = 30;

    u8 unk000[0x18] = {};
    Camera* pCameras = nullptr;                        // +0x018
    u8 unk020[0xd0] = {};
    agl::TextureSamplerData* pTexture = nullptr;       // +0x0f0
    u8 unk0f8[0x448 - 0xf8] = {};
    u32 textureListCount = 0;                          // +0x448
    u32 unk44c = 0;
    const TextureList* pTextureLists = nullptr;        // +0x450

    Camera& GetCamera() const { return pCameras[0]; }
    const Camera& GetEffectsCamera() const { return pCameras[2]; }
    u64 GetEffectsTexture() const {
        const TextureList& list = pTextureLists[textureListCount > TextureList_Effects ? TextureList_Effects : 0];
        return list.pCopies[list.current < list.count ? list.current : 0u];
    }
};
static_assert(NN_OFFSETOF(WetView, pTexture) == 0xf0);
static_assert(NN_OFFSETOF(WetView, pTextureLists) == 0x450);

/// What the volumes' program reads
struct VolumeValues {
    Matrix34 transform;
    Matrix34 fromView;     // the view's own matrix, then the volume's inverse
    f32 fade[3] = {};
    f32 unk6c = 0.0f;
    f32 strength = 0.0f;
    f32 unk68 = 0.0f;
    u32 unused[2] = {};
};
static_assert(sizeof(VolumeValues) == 0x80);

/// Without a determinant the result stays as it was (mtx34_inverse)
void Invert(Matrix34& out, const Matrix34& in) {
    const auto& m = in.m;
    const f32 c0 = std::fma(m[1][1], m[2][2], -(m[1][2] * m[2][1]));
    const f32 c1 = std::fma(m[2][0], m[1][2], -(m[1][0] * m[2][2]));
    const f32 c2 = std::fma(m[1][0], m[2][1], -(m[2][0] * m[1][1]));
    const f32 determinant = std::fma(c2, m[0][2], std::fma(c1, m[0][1], c0 * m[0][0]));
    if (determinant == 0.0f) return;
    const f32 scale = 1.0f / determinant;
    const f32 r00 = scale * c0;
    const f32 r10 = scale * c1;
    const f32 r20 = scale * c2;
    const f32 r01 = scale * std::fma(m[0][2], m[2][1], -(m[0][1] * m[2][2]));
    const f32 r11 = scale * std::fma(m[2][2], m[0][0], -(m[0][2] * m[2][0]));
    const f32 r21 = scale * std::fma(m[2][0], m[0][1], -(m[2][1] * m[0][0]));
    const f32 r02 = scale * std::fma(m[0][1], m[1][2], -(m[0][2] * m[1][1]));
    const f32 r12 = scale * std::fma(m[0][2], m[1][0], -(m[1][2] * m[0][0]));
    const f32 r22 = scale * std::fma(m[1][1], m[0][0], -(m[1][0] * m[0][1]));
    const f32 x = m[0][3], y = m[1][3], z = m[2][3];
    const f32 rows[3][3] = {{r00, r01, r02}, {r10, r11, r12}, {r20, r21, r22}};
    for (s32 i = 0; i < 3; i++) {
        const f32* p = rows[i];
        out.m[i][0] = p[0], out.m[i][1] = p[1], out.m[i][2] = p[2];
        out.m[i][3] = -std::fma(z, p[2], std::fma(y, p[1], x * p[0]));
    }
}

void Multiply(Matrix34& out, const Matrix34& a, const Matrix34& b) {
    for (s32 row = 0; row < 3; row++) {
        for (s32 i = 0; i < 4; i++) {
            f32 sum = i == 3 ? a.m[row][3] : 0.0f;
            for (s32 k = 0; k < 3; k++) sum = std::fma(b.m[k][i], a.m[row][k], sum);
            out.m[row][i] = sum;
        }
    }
}

void BindUniform(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, const agl::UniformBlock& block) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, block, program.GetUniformBlockLocation(slot), 0);
}

void BindCamera(agl::DrawHolder& holder, const agl::ShaderProgram& program, Camera& camera) {
    camera.flags |= Camera::Flag_Read;
    BindUniform(holder, program, 0, camera.block);
}

void BindTexture(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, agl::TextureSamplerData& sampler) {
    agl::record::BindTexture(holder, program, slot, reinterpret_cast<agl::TextureSampler&>(sampler));
}

void DrawShape(agl::DrawHolder& holder, const agl::VertexArray& vertices, const agl::IndexStream& indices) {
    agl::record::BindVertexStates(holder, vertices);
    agl::record::BindVertexBuffers(holder, vertices);
    agl::record::DrawIndices(holder, indices, indices.primitive, 1);
}

agl::record::ShownTexture& GetDepth(RenderPassConfigEntry& entry, u32 size) {
    auto& depths = reinterpret_cast<agl::DepthBufferDraw&>(entry.depthBuffer);
    return agl::record::GetShown(depths.levels[size].GetDepthTarget());
}

/// One run of the pass for a view
class Renderer {
public:
    Renderer(const WetMask& pass, WetMask::View& result, agl::DrawHolder& holder, u32 viewSlot, const WetMask::Input& input)
        : m_Pass(pass), m_Result(result), m_Holder(holder), m_ViewSlot(viewSlot), m_Input(input),
          m_Entry(input.pPipeline->pPassConfig->GetEntry(viewSlot)), m_View(reinterpret_cast<WetView&>(*input.pView)) {}

    void Draw() {
        const bool hasVolumes = m_Result.volumeCount > 0;
        const bool hasEffects = HasEffects();
        const bool isOn = (hasEffects || hasVolumes) && (m_Pass.flags & WetMask::Flag_On) != 0;
        if (!isOn && m_Input.hasSecondDraw == 0) return;
        DrawMask(hasVolumes, hasEffects);
        if (m_Input.hasSecondDraw != 0) DrawSecond();
    }

private:
    static VfxManager& GetVfx() { return GetObject<VfxManager>(engine::GetAddresses().pVfxManager); }

    static bool HasEffects() {
        const VfxManager& vfx = GetVfx();
        if ((vfx.methodEnable & kVfxMethodMask) == 0) return false;
        const engine::Calls& calls = engine::GetCalls();
        if ((calls.vfx_group_has_emitters(vfx.pSystem, 0, kVfxMethodMask) & 1) != 0) return true;
        const u32 lastGroup = calls.vfx_system_last_group(vfx.pSystem);
        return (calls.vfx_group_has_emitters(vfx.pSystem, lastGroup, kVfxMethodMask) & 1) != 0;
    }

    void* AllocateMask() {
        constexpr u16 kType_1dArray = 3;
        const agl::DynamicTextureShape& shape = GetDepth(m_Entry, kQuarterSize).shape;
        agl::DynamicTextureDesc desc;
        desc.pName = "wet_mask";
        desc.format = kFormat;
        desc.width = std::max<u32>(shape.width, 1);
        desc.height = shape.type == kType_1dArray ? shape.height : std::max<u32>(shape.height, 1);
        desc.unk30 = kTextureOption;
        return &agl::record::AllocateTexture(m_Holder, desc, engine::TexturePlace::WetMask);
    }

    void DrawMask(bool hasVolumes, bool hasEffects) {
        void* pMask = AllocateMask();
        const auto& shown = agl::record::GetShown(*static_cast<const agl::DynamicTexture*>(pMask));
        agl::record::LocalColorTarget color;
        agl::record::LocalDepthTarget depth;
        agl::record::LocalBuffer buffer;
        agl::record::SetTargetTexture(color.Get(), shown);
        agl::record::SetTargetTexture(depth.Get(), GetDepth(m_Entry, kQuarterSize));
        const agl::record::Size size = agl::record::GetSize(depth.Get());
        buffer.SetSize(size);
        buffer.buffer.SetRenderTargetColor(0, &color.Get());
        buffer.buffer.SetRenderTargetDepth(&depth.Get());
        agl::record::SetViewport(m_Holder, buffer.viewport, buffer.buffer);
        agl::RenderBufferClearValues clear;
        clear.depth = 1.0f;
        agl::record::SetUpTargets(m_Holder, buffer.buffer, buffer.viewport, 1, 1, clear);

        agl::DrawState state;
        agl::record::Initialize(state);
        state.depthTest = 1;
        state.depthWrite = 0;
        state.flags |= 1;
        state.blend[0] = {kBlendFactorOne, kBlendFactorOne, kBlendFactorOne, kBlendFactorOne, kBlendEquation, kBlendEquation};
        state.colorMask = (state.colorMask & ~kChannelMask) | 1;
        state.depthFunc = kDepthFunc;
        state.cullMode = kCullMode;
        agl::record::Apply(m_Holder, state);
        if (hasVolumes) {
            for (s32 i = 0; i < m_Result.volumeCount; i++) DrawVolume(*m_Result.ppVolumes[i]);
        }
        if (hasEffects) DrawEffects(size);
        m_Result.pTexture = pMask;
        m_Result.sampler.Show(shown);
        agl::record::PopTarget(m_Holder);
    }

    void DrawVolume(const WetMask::Volume& volume) {
        if (volume.kind == WetMask::Volume::Kind_None) return;
        const agl::ShaderProgramVariations& variations = *m_Pass.pVolumeProgram->pVariations;
        const u32 option = volume.unk6c < 0.0f ? 0u : variations.GetOptionStride(1);
        const agl::ShaderProgram& program = *variations.GetVariation(option + volume.kind * variations.GetOptionStride(0));
        agl::record::BindProgram(m_Holder, program);
        agl::record::Sampler depth(true);
        GetData(depth).Show(GetDepth(m_Entry, kQuarterSize));
        depth.Bind(m_Holder, program, 0);
        Camera& camera = m_View.GetCamera();
        BindCamera(m_Holder, program, camera);

        constexpr f32 kMostFade = 0.4999f;
        VolumeValues values;
        values.transform = volume.transform;
        Matrix34 inverse{};
        Invert(inverse, volume.transform);
        Multiply(values.fromView, inverse, camera.inverseView);
        for (s32 i = 0; i < 3; i++) {
            const f32 fade = volume.size[i] * 0.5f / volume.fadeSize[i];
            values.fade[i] = fade > kMostFade ? kMostFade : fade;
        }
        values.unk6c = volume.unk6c;
        values.strength = volume.scale * volume.strength;
        values.unk68 = volume.unk68;
        BindUniform(m_Holder, program, 1, agl::GetUniformRing().Allocate(&values, sizeof(values)));
        DrawShape(m_Holder, GetObject<agl::PrimitiveShapeVertexArrays>(engine::GetAddresses().pPrimitiveVertexArrays).box,
                  GetObject<agl::PrimitiveShapeMeshes>(engine::GetAddresses().pPrimitiveMeshes).boxTriangles);
    }

    /// The effects' emitters that draw into the mask
    void DrawEffects(const agl::record::Size& size) {
        const engine::Calls& calls = engine::GetCalls();
        VfxManager& vfx = GetVfx();
        auto& depths = reinterpret_cast<agl::DepthBufferDraw&>(m_Entry.depthBuffer);
        const auto& sampler = depths.levels[kQuarterSize].kinds[agl::DepthLevel::Raw].samplers[agl::DepthLevel::Sampler_A];
        const s64 depthId = agl::record::GetShown(const_cast<agl::TextureSamplerData*>(&sampler)).textureId;
        vfx.pSystem->SetCoreTexture(static_cast<s32>(calls.worker_index()), nn::gfx::DescriptorSlot(static_cast<u64>(depthId)));

        const Camera& camera = m_View.GetEffectsCamera();
        nn::vfx::CameraBlock block{};
        std::copy(&camera.unk000[0], &camera.unk000[sizeof(block.view)], reinterpret_cast<u8*>(block.view));
        std::copy(&camera.projection[0][0], &camera.projection[0][0] + 16, &block.projection[0][0]);
        for (s32 i = 0; i < 3; i++) {
            const auto& m = block.view;
            block.eye[i] = -std::fma(m[2][i], m[2][3], std::fma(m[1][3], m[1][i], m[0][i] * m[0][3]));
        }
        block.width = size.width;
        block.height = size.height;
        block.nearPlane = camera.nearFar[0];
        block.farPlane = camera.nearFar[1];
        block.value8c = camera.value8c;
        block.value90 = camera.value90;
        block.value94 = camera.value94;
        block.value98 = camera.value98;
        block.value9c = camera.value9c;
        block.pCameraExtra = &camera.unk060[0];
        block.pGfxContext = &m_Holder;
        block.viewIndex = m_ViewSlot;
        block.method = kVfxMethod;
        block.texture = nn::gfx::DescriptorSlot(m_View.GetEffectsTexture());
        block.targetD0 = -1;
        block.targetD4 = -1;
        const auto* pGroups = reinterpret_cast<const VfxGroupSet*>(m_Input.pView->pShadowHolder);
        block.pGroups = pGroups;
        calls.draw_method_dispatch(&vfx, &m_Holder, pGroups->groups, pGroups->count, kVfxMethodMask, &block, 1);
    }

    /// Over the whole mask, into its third and fourth channel
    void DrawSecond() {
        agl::record::LocalColorTarget color;
        agl::record::LocalBuffer buffer;
        agl::record::SetTargetTexture(color.Get(), agl::record::GetShown(*static_cast<const agl::DynamicTexture*>(m_Result.pTexture)));
        buffer.SetSize(agl::record::GetSize(color.Get()));
        buffer.buffer.SetRenderTargetColor(0, &color.Get());
        agl::record::SetViewport(m_Holder, buffer.viewport, buffer.buffer);
        agl::RenderBufferClearValues clear;
        for (auto& target : clear.colors) target[3] = 1.0f;
        clear.depth = 1.0f;
        agl::record::SetUpTargets(m_Holder, buffer.buffer, buffer.viewport, 0, 0, clear);

        constexpr u32 kBlueAndAlpha = 0xc;
        agl::DrawState state;
        agl::record::Initialize(state);
        state.depthTest = 0;
        state.depthWrite = 0;
        state.flags &= ~1u;
        state.colorMask = (state.colorMask & ~kChannelMask) | kBlueAndAlpha;
        agl::record::Apply(m_Holder, state);
        const agl::ShaderProgram& program = *m_Pass.pSecondProgram->pVariations->pDefault;
        agl::record::BindProgram(m_Holder, program);
        {
            agl::record::Sampler depth(true);
            GetData(depth).Show(GetDepth(m_Entry, kHalfSize));
            BindTexture(m_Holder, program, 1, *m_Input.pTexture);
            depth.Bind(m_Holder, program, 2);
            BindTexture(m_Holder, program, 0, *m_View.pTexture);
            BindCamera(m_Holder, program, m_View.GetCamera());
            JobEnvBlock& env = *reinterpret_cast<JobPass&>(*m_Input.pView).pEnvs;
            if (__atomic_fetch_or(&env.written, 1u, __ATOMIC_ACQ_REL) == 0) m_Input.pView->WriteEnvBlock(0);
            BindUniform(m_Holder, program, 1, env.block);
            const auto& meshes = GetObject<agl::PrimitiveShapeMeshes>(engine::GetAddresses().pPrimitiveMeshes);
            DrawShape(m_Holder, GetObject<agl::PrimitiveShapeVertexArrays>(engine::GetAddresses().pPrimitiveVertexArrays).screenQuad,
                      reinterpret_cast<const agl::IndexStream&>(meshes.screenQuad));
        }
        agl::record::PopTarget(m_Holder);
    }

    const WetMask& m_Pass;
    WetMask::View& m_Result;
    agl::DrawHolder& m_Holder;
    u32 m_ViewSlot = 0;
    const WetMask::Input& m_Input;
    RenderPassConfigEntry& m_Entry;
    WetView& m_View;
};

}  // namespace

void WetMask::Draw(agl::DrawHolder& holder, u32 viewSlot, const Input& input) {
    Renderer(*this, pViews[viewSlot < viewCount ? viewSlot : 0], holder, viewSlot, input).Draw();
}

}  // namespace gsys
