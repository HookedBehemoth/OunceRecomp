#include "gsys/gsys_ToneMapping.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "agl/agl_RecordSampler.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_RenderPipeline.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

namespace {

constexpr u32 kSlot_Color = 0;
constexpr u32 kSlot_Bloom = 1;
constexpr u32 kSlot_Grading = 2;
constexpr u32 kSlot_View = 3;
constexpr u32 kSlot_ExposureA = 4;
constexpr u32 kSlot_ExposureB = 5;
constexpr u32 kBlock_View = 0;
constexpr u32 kBlock_Values = 1;
constexpr u32 kBlock_Grading = 2;

/// The exposure of the views (its first part)
struct Exposure {
    struct View {
        void* pTextureA = nullptr;
        void* pTextureB = nullptr;
    };

    s32 viewCount = 0;             // +0x00
    u8 reserved04[4] = {};
    const View* pViews = nullptr;  // +0x08: null: none
    f32 scale = 1.0f;              // +0x10
};
static_assert(NN_OFFSETOF(Exposure, pViews) == 0x08);
static_assert(NN_OFFSETOF(Exposure, scale) == 0x10);

struct Grading {
    struct Textures {
        u8 reserved000[0x88] = {};
        u8 block[0x118 - 0x88] = {};   // +0x088: a uniform block
        u8 sampler[0x10] = {};         // +0x118: a texture sampler
        f32 exposure = 0.0f;           // +0x128: a power of two
    };
    static_assert(NN_OFFSETOF(Textures, block) == 0x88);
    static_assert(NN_OFFSETOF(Textures, sampler) == 0x118);

    u8 reserved000[0x1c8] = {};
    Textures* pTextures = nullptr;     // +0x1c8
};
static_assert(NN_OFFSETOF(Grading, pTextures) == 0x1c8);

/// What the environment gives the tone mapping (its first part)
struct Environment {
    u8 reserved000[0xbb8] = {};
    const Exposure* pExposure = nullptr;   // +0xbb8
    u8 reservedbc0[0xca8 - 0xbc0] = {};
    const Grading* pGrading = nullptr;     // +0xca8
};
static_assert(NN_OFFSETOF(Environment, pExposure) == 0xbb8);
static_assert(NN_OFFSETOF(Environment, pGrading) == 0xca8);

struct World {
    u8 reserved000[0x1e8] = {};
    const Environment* pEnvironment = nullptr;   // +0x1e8
    u8 reserved1f0[0x29c - 0x1f0] = {};
    f32 sunDirection[3] = {};                    // +0x29c (the name is a guess)
};
static_assert(NN_OFFSETOF(World, pEnvironment) == 0x1e8);
static_assert(NN_OFFSETOF(World, sunDirection) == 0x29c);

/// The pipelines by their index (its first part)
struct PipelineList {
    struct Entry {
        RenderPipeline* pPipeline = nullptr;
        u8 reserved08[0x58] = {};
    };
    static_assert(sizeof(Entry) == 0x60);

    u8 reserved00[0x50] = {};
    u32 count = 0;              // +0x50
    u8 reserved54[4] = {};
    Entry* pEntries = nullptr;  // +0x58

    RenderPipeline& Get(u32 index) const { return *pEntries[index < count ? index : 0u].pPipeline; }
};
static_assert(NN_OFFSETOF(PipelineList, pEntries) == 0x58);

/// The settings of the pictures' end (the same object as the anti-aliasing's)
struct PostSettings {
    static constexpr u32 Flag_Bloom = 1u << 0;
    static constexpr u32 Flag_Option2 = 1u << 2;
    static constexpr u32 Flag_Option2Twice = 1u << 7;
    static constexpr u32 Flag_Option3 = 1u << 8;
    static constexpr u32 Flag_Option4 = 1u << 11;   // with Flag_Option3
    static constexpr u32 Flag_Grading = 1u << 12;
    static constexpr u32 Curve_Option1 = 6;

    u8 reserved000[0x1c8] = {};
    const Grading::Textures* pTextures = nullptr;   // +0x1c8: (its exposure)
    u32 curve = 0;                                  // +0x1d0
    u8 reserved1d4[0x208 - 0x1d4] = {};
    u32 stepsA = 0;                                 // +0x208
    u32 stepScale = 0;                              // +0x20c
    u32 stepsB = 0;                                 // +0x210
    u8 reserved214[0x230 - 0x214] = {};
    f32 valueA = 0.0f;                              // +0x230
    u8 reserved234[0x250 - 0x234] = {};
    f32 valueB = 0.0f;                              // +0x250
    u8 reserved254[0x270 - 0x254] = {};
    f32 valueC = 0.0f;                              // +0x270
    u8 reserved274[4] = {};
    u32 flags = 0;                                  // +0x278
};
static_assert(NN_OFFSETOF(PostSettings, curve) == 0x1d0);
static_assert(NN_OFFSETOF(PostSettings, stepsA) == 0x208);
static_assert(NN_OFFSETOF(PostSettings, valueA) == 0x230);
static_assert(NN_OFFSETOF(PostSettings, valueB) == 0x250);
static_assert(NN_OFFSETOF(PostSettings, valueC) == 0x270);
static_assert(NN_OFFSETOF(PostSettings, flags) == 0x278);

/// The bloom's settings (its first part)
struct BloomSettings {
    u8 reserved000[0x580] = {};
    u8 isDouble = 0;       // +0x580: 1
    u8 reserved581[0x5a0 - 0x581] = {};
    f32 amount = 0.0f;     // +0x5a0
};
static_assert(NN_OFFSETOF(BloomSettings, isDouble) == 0x580);
static_assert(NN_OFFSETOF(BloomSettings, amount) == 0x5a0);

/// The cameras of a view, each with its uniform block (the view's first part)
struct ViewCameras {
    static constexpr u8 Flag_Used = 1u << 0;

    struct Entry {
        f32 rows[3][4] = {};            // +0x000: the camera's matrix
        u8 reserved030[0x3e0 - 0x30] = {};
        u8 block[0x46a - 0x3e0] = {};   // +0x3e0: a uniform block
        u8 flags = 0;                   // +0x46a
        u8 reserved46b[0x480 - 0x46b] = {};
    };
    static_assert(NN_OFFSETOF(Entry, block) == 0x3e0);
    static_assert(NN_OFFSETOF(Entry, flags) == 0x46a);
    static_assert(sizeof(Entry) == 0x480);

    u8 reserved00[0x10] = {};
    u32 count = 0;               // +0x10
    u8 reserved14[4] = {};
    Entry* pEntries = nullptr;   // +0x18

    Entry& Get(u32 index) const { return pEntries[index < count ? index : 0u]; }
};
static_assert(NN_OFFSETOF(ViewCameras, pEntries) == 0x18);

/// The program's values
struct Values {
    f32 curve[12];
    f32 unused30 = 0.0f;
    f32 bloomAmount = 0.0f;
    f32 exposure = 0.0f;
    f32 exposureScale = 0.0f;
    f32 steps = 0.0f;
    f32 valueA = 0.0f;
    f32 valueB = 0.0f;
    f32 valueC = 0.0f;
    f32 sunDirection[3] = {};
    f32 one5c = 1.0f;
    f32 colorA[3] = {};
    f32 unused6c = 0.0f;
    f32 colorB[8] = {};
};
static_assert(sizeof(Values) == 0x90);

/// An object that an address of the game's image points to
template <typename T>
T& GetObject(const void* pAddress) { return **static_cast<T* const*>(pAddress); }

void SetState(agl::DrawHolder& holder) {
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    agl::record::Apply(holder, state);
}

void BindBlock(agl::DrawHolder& holder, const agl::ShaderProgram& program, const agl::UniformBlock& block, u32 slot) {
    agl::record::ResolveProgram(program.state.lock, program);
    const u32 index = program.uniformCount > slot ? slot : 0u;
    agl::record::BindBlock(holder, block, program.pUniformLocations[index].location, 0);
}

/// What one draw needs
class ToneMappingDraw {
public:
    ToneMappingDraw(const ToneMapping& pass_, agl::DrawHolder& holder_, const ToneMapping::Input& input_)
        : pass(pass_), holder(holder_), input(input_),
          world(GetObject<World>(engine::GetAddresses().pWorld)), environment(*world.pEnvironment),
          pipeline(GetObject<PipelineList>(engine::GetAddresses().pPipelineList).Get(pass_.pipeline)),
          settings(*static_cast<const PostSettings*>(pipeline.viewHelper.pSmaa)),
          bloom(*reinterpret_cast<const BloomSettings*>(pipeline.viewHelper.pPost60)) {
        hasBloom = input.pBloom != nullptr && (settings.flags & PostSettings::Flag_Bloom) != 0;
        if (pass.pipeline == 0) pExposure = environment.pExposure;
        if (pExposure != nullptr && pExposure->pViews != nullptr && pExposure->viewCount > input.pView->viewSlot) {
            exposureView = pExposure->pViews[input.pView->viewSlot];
        }
    }

    void Draw() {
        agl::record::BeginTargets(holder, *input.pBuffer, 0);
        agl::record::SetViewport(holder, *input.pViewport, *input.pBuffer);
        SetState(holder);
        const agl::ShaderProgram& program = *pass.pProgram->pVariations->GetVariation(GetVariation());
        agl::record::BindProgram(holder, program);
        BindTextures(program);
        BindValues(program);
        agl::record::BindVertexStates(holder, GetObject<agl::PrimitiveShapeVertexArrays>(engine::GetAddresses().pPrimitiveVertexArrays).screenQuad);
        agl::record::BindVertexBuffers(holder, GetObject<agl::PrimitiveShapeVertexArrays>(engine::GetAddresses().pPrimitiveVertexArrays).screenQuad);
        const auto& meshes = GetObject<agl::PrimitiveShapeMeshes>(engine::GetAddresses().pPrimitiveMeshes);
        const auto& quad = reinterpret_cast<const agl::IndexStream&>(meshes.screenQuad);
        agl::record::DrawIndices(holder, quad, quad.primitive, 1);
        EndTargets();
    }

private:
    bool HasExposureTextures() const { return exposureView.pTextureA != nullptr && exposureView.pTextureB != nullptr; }

    /// The index of the program's variation: each option that is on adds its stride
    u32 GetVariation() const {
        const agl::ShaderProgramVariations& variations = *pass.pProgram->pVariations;
        const auto stride = [&](u32 option) -> u32 { return variations.GetOptionStride(option); };
        const u32 flags = settings.flags;
        u32 index = 0;
        if (hasBloom) index = bloom.isDouble == 1 ? stride(0) * 2 : stride(0);
        if (settings.curve == PostSettings::Curve_Option1) index += stride(1);
        if ((flags & PostSettings::Flag_Option2Twice) != 0) {
            index += stride(2) * 2;
        } else if ((flags & PostSettings::Flag_Option2) != 0) {
            index += stride(2);
        }
        if ((flags & PostSettings::Flag_Option3) != 0) {
            index += stride(3);
            if ((flags & PostSettings::Flag_Option4) != 0) index += stride(4) + 1;
        }
        if ((flags & PostSettings::Flag_Grading) != 0) index += stride(5);
        if (pass.hasViewBlock != 0) index += stride(6);
        if (pass.option7 != 0) index += stride(7);
        if ((pass.flags & ToneMapping::Flag_Option8) != 0) index += stride(8);
        if (HasExposureTextures()) index += stride(9);
        return index;
    }

    void BindTextures(const agl::ShaderProgram& program) {
        agl::record::Sampler color(true);
        color.Set(input.pColor);
        color.Bind(holder, program, kSlot_Color);
        agl::record::Sampler exposureA(true);
        agl::record::Sampler exposureB(true);
        exposureB.SetNearest();
        if (HasExposureTextures()) {
            exposureA.Set(exposureView.pTextureA);
            exposureB.Set(exposureView.pTextureB);
            exposureA.Bind(holder, program, kSlot_ExposureA);
            exposureB.Bind(holder, program, kSlot_ExposureB);
        }
        agl::record::BindTexture(holder, program, kSlot_Bloom, hasBloom ? *input.pBloom : GetNoBloom());
    }

    /// The system's texture that stands for no bloom
    static agl::TextureSampler& GetNoBloom() {
        struct Textures {
            u8 reserved00[0x18] = {};
            agl::TextureSampler* pBlack = nullptr;   // +0x18
        };
        return *GetObject<Textures>(engine::GetAddresses().pSystemTextures).pBlack;
    }

    void BindValues(const agl::ShaderProgram& program) {
        const Values values = MakeValues();
        struct Result {
            agl::UniformBlock* pBlock = nullptr;
            u64 unused[7] = {};
        } result;
        engine::GetCalls().ubo_ring_16mb(&result, &values, sizeof(values));
        BindBlock(holder, program, *result.pBlock, kBlock_Values);
        if ((settings.flags & PostSettings::Flag_Grading) != 0) {
            Grading::Textures& textures = *environment.pGrading->pTextures;
            agl::record::BindTexture(holder, program, kSlot_Grading, reinterpret_cast<agl::TextureSampler&>(textures.sampler));
            BindBlock(holder, program, reinterpret_cast<const agl::UniformBlock&>(textures.block), kBlock_Grading);
        }
        if (pass.hasViewBlock != 0) {
            agl::record::BindTexture(holder, program, kSlot_View, *input.pViewTexture);
            ViewCameras::Entry& camera = GetCameras().Get(0);
            camera.flags |= ViewCameras::Flag_Used;
            BindBlock(holder, program, reinterpret_cast<const agl::UniformBlock&>(camera.block), kBlock_View);
        }
    }

    Values MakeValues() const {
        Values values;
        std::memcpy(values.curve, pass.curve, sizeof(values.curve));
        values.bloomAmount = hasBloom && bloom.isDouble == 1 ? bloom.amount : 0.0f;
        values.exposure = std::exp2(settings.pTextures->exposure);
        values.exposureScale = pExposure != nullptr ? pExposure->scale : 1.0f;
        values.steps = static_cast<f32>(std::min(settings.stepsA, settings.stepsB)) / static_cast<f32>(std::max(settings.stepScale, 1u));
        values.valueA = settings.valueA;
        values.valueB = settings.valueB;
        values.valueC = settings.valueC;
        const ViewCameras::Entry& camera = *GetCameras().pEntries;
        for (s32 i = 0; i < 3; ++i) {
            const f32* pRow = camera.rows[i];
            f32 sum = std::fma(pRow[0], world.sunDirection[0], pRow[3]);
            sum = std::fma(pRow[1], world.sunDirection[1], sum);
            values.sunDirection[i] = std::fma(pRow[2], world.sunDirection[2], sum);
            values.colorA[i] = pass.colorA[i];
        }
        std::memcpy(values.colorB, pass.colorB, sizeof(values.colorB));
        return values;
    }

    const ViewCameras& GetCameras() const { return reinterpret_cast<const ViewCameras&>(*input.pView); }

    void EndTargets() {
        agl::RenderBuffer& buffer = *input.pBuffer;
        constexpr u32 kEnd = 0x28 / 8;
        void* pCode = engine::GetVirtual(&buffer, kEnd);
        if (pCode == engine::GetAddresses().pRenderBufferEnd) {
            agl::record::PopTarget(holder);
        } else {
            engine::GetCalls().render_buffer_end(pCode, &buffer, &holder);
        }
        bool hasTarget = buffer.GetRenderTargetDepth() != nullptr;
        for (s32 i = 0; i < agl::RenderBuffer::ColorTargetCount; ++i) hasTarget |= buffer.GetRenderTargetColor(i) != nullptr;
        if (!hasTarget) return;
        constexpr u32 kTargetBarrier = 0x12;
        constexpr u32 kL2Cache = 0x100;
        const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
        nvn::GetProcs().CommandBufferBarrier(holder.pCommands, takesL2 ? kTargetBarrier | kL2Cache : kTargetBarrier);
    }

    const ToneMapping& pass;
    agl::DrawHolder& holder;
    const ToneMapping::Input& input;
    const World& world;
    const Environment& environment;
    RenderPipeline& pipeline;
    const PostSettings& settings;
    const BloomSettings& bloom;
    const Exposure* pExposure = nullptr;
    Exposure::View exposureView;
    bool hasBloom = false;
};

}  // namespace

void ToneMapping::Draw(agl::DrawHolder& holder, const Input& input) const {
    if ((flags & Flag_On) == 0) return;
    ToneMappingDraw(*this, holder, input).Draw();
}

}  // namespace gsys
