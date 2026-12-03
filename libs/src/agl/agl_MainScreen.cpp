#include "agl/agl_MainScreen.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_Layer.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"

namespace agl {

namespace {

constexpr u32 kTargetWrites = 2;

template <typename T>
const T& GetObject(const void* pSlot) { return **static_cast<const T* const*>(pSlot); }

/// A matrix of colors, by rows: what red, green and blue become
struct ColorMatrix {
    f32 rows[3][3];

    ColorMatrix GetHalf() const {
        ColorMatrix half;
        for (s32 i = 0; i < 3; ++i) {
            for (s32 k = 0; k < 3; ++k) half.rows[i][k] = (rows[i][k] + (i == k ? 1.0f : 0.0f)) * 0.5f;
        }
        return half;
    }
};

struct ColorMatrixPair {
    ColorMatrix matrices[2];
    f32 plane[3];
};

/// What the program is given
struct Uniforms {
    f32 rows[6][4] = {};   // a matrix, then the second
    f32 plane[4] = {};     // +0x60
    u32 isUnk70 = 0;       // +0x70
    u32 unk74[3] = {};
};
static_assert(NN_OFFSETOF(Uniforms, plane) == 0x60);
static_assert(sizeof(Uniforms) == 0x80);

constexpr u32 kTypeCount = 3;
constexpr f32 kLuminance[3] = {0.2126f, 0.7152f, 0.0722f};
// By the type, and for each the two strengths
constexpr ColorMatrix kMatricesEach[kTypeCount * 2] = {
    {{{0.458064f, 0.679578f, -0.137642f}, {0.092785f, 0.846313f, 0.060902f}, {-0.007494f, -0.016807f, 1.024301f}}},
    {{{0.152286f, 1.052583f, -0.204868f}, {0.114503f, 0.786281f, 0.099216f}, {-0.003882f, -0.048116f, 1.051998f}}},
    {{{0.547494f, 0.607765f, -0.155259f}, {0.181692f, 0.781742f, 0.036566f}, {-0.01041f, 0.027275f, 0.983136f}}},
    {{{0.367322f, 0.860646f, -0.227968f}, {0.280085f, 0.672501f, 0.047413f}, {-0.01182f, 0.04294f, 0.968881f}}},
    {{{1.017277f, 0.027029f, -0.044306f}, {-0.006113f, 0.958479f, 0.047634f}, {0.006379f, 0.248708f, 0.744913f}}},
    {{{1.255528f, -0.076749f, -0.178779f}, {-0.078411f, 0.930809f, 0.147602f}, {0.004733f, 0.691367f, 0.3039f}}},
};
constexpr ColorMatrix kMatricesOne[kTypeCount] = {
    {{{0.11238f, 0.88762f, 0.0f}, {0.11238f, 0.88762f, -0.0f}, {0.00401f, -0.00401f, 1.0f}}},
    {{{0.29275f, 0.70725f, 0.0f}, {0.29275f, 0.70725f, -0.0f}, {-0.02234f, 0.02234f, 1.0f}}},
    {{{1.0f, 0.14461f, -0.14461f}, {0.0f, 0.85924f, 0.14076f}, {-0.0f, 0.85924f, 0.14076f}}},
};
constexpr ColorMatrixPair kMatrixPairs[kTypeCount] = {
    {{{{{0.1498f, 1.19548f, -0.34528f}, {0.10764f, 0.84864f, 0.04372f}, {0.00384f, -0.0054f, 1.00156f}}},
      {{{0.1457f, 1.16172f, -0.30742f}, {0.10816f, 0.85291f, 0.03892f}, {0.00386f, -0.00524f, 1.00139f}}}},
     {0.00048f, 0.00393f, -0.00441f}},
    {{{{{0.36477f, 0.86381f, -0.22858f}, {0.26294f, 0.64245f, 0.09462f}, {-0.02006f, 0.02728f, 0.99278f}}},
      {{{0.37298f, 0.88166f, -0.25464f}, {0.25954f, 0.63506f, 0.1054f}, {-0.0198f, 0.02784f, 0.99196f}}}},
     {-0.00281f, -0.00611f, 0.00892f}},
    {{{{{1.01277f, 0.13548f, -0.14826f}, {-0.01243f, 0.86812f, 0.14431f}, {0.07589f, 0.805f, 0.11911f}}},
      {{{0.93678f, 0.18979f, -0.12657f}, {0.06154f, 0.81526f, 0.1232f}, {-0.37562f, 1.12767f, 0.24796f}}}},
     {0.03901f, -0.02788f, -0.01113f}},
};

void SetRows(f32 (*pRows)[4], const ColorMatrix& matrix) {
    for (s32 i = 0; i < 3; ++i) {
        for (s32 k = 0; k < 3; ++k) pRows[i][k] = matrix.rows[i][k];
    }
}

Uniforms MakeUniforms(const ColorVisionFilter& filter) {
    Uniforms made;
    made.isUnk70 = filter.unk10 == 0 ? 1 : 0;
    if (filter.type == ColorVisionFilter::Type_Gray) {
        for (s32 i = 0; i < 3; ++i) {
            for (s32 k = 0; k < 3; ++k) made.rows[i][k] = kLuminance[k];
        }
        return made;
    }
    const u32 type = filter.type < kTypeCount ? filter.type : 0u;
    const bool isHalf = filter.strength == ColorVisionFilter::Strength_Half;
    const auto scale = [&](const ColorMatrix& matrix) { return isHalf ? matrix.GetHalf() : matrix; };
    switch (filter.method) {
    case ColorVisionFilter::Method_OneMatrixEach: {
        const u32 index = filter.type * 2 - static_cast<u32>(filter.strength) + 1;
        SetRows(made.rows, kMatricesEach[index < kTypeCount * 2 ? index : 0u]);
        break;
    }
    case ColorVisionFilter::Method_OneMatrix: SetRows(made.rows, scale(kMatricesOne[type])); break;
    case ColorVisionFilter::Method_TwoMatrices: {
        const ColorMatrixPair& pair = kMatrixPairs[type];
        SetRows(made.rows, scale(pair.matrices[0]));
        SetRows(made.rows + 3, scale(pair.matrices[1]));
        for (s32 i = 0; i < 3; ++i) made.plane[i] = pair.plane[i];
        break;
    }
    default: break;
    }
    return made;
}

const ShaderProgram& GetColorVisionProgram(const ColorVisionFilter& filter) {
    struct Programs {
        u8 reserved00[0x10] = {};
        const ShaderProgram* const* ppPrograms = nullptr;   // +0x10
    };
    constexpr s32 kProgram = 247;
    const ShaderProgram& base = *GetObject<Programs>(engine::GetAddresses().pScaledDrawPrograms).ppPrograms[kProgram];
    const bool hasTwo = filter.method == ColorVisionFilter::Method_TwoMatrices && filter.type != ColorVisionFilter::Type_Gray;
    const char* pName = "METHOD";
    const char* pValue = hasTwo ? "0" : "1";
    const s32 index = base.pVariations->FindVariation(1, &pName, &pValue, base.variation);
    return *base.pVariations->GetVariation(index > 0 ? static_cast<u32>(index) : 0);
}

void EndBuffer(DrawHolder& holder, RenderBuffer& buffer) {
    constexpr u32 kRenderBufferEnd = 0x28 / 8;
    void* pCode = engine::GetVirtual(&buffer, kRenderBufferEnd);
    if (pCode == engine::GetAddresses().pRenderBufferEnd) {
        record::PopTarget(holder);
    } else {
        engine::GetCalls().render_buffer_end(pCode, &buffer, &holder);
    }
}

/// The time the frame's lists take, for the profiler
class ProfilerSection {
public:
    ProfilerSection() {
        constexpr u32 kColor = 3;
        const char* pName = "Draw(drawMainScreen_)";
        if (GetListener() != nullptr) engine::GetCalls().profiler_begin(GetProfiler(), &pName, kColor);
    }
    ~ProfilerSection() {
        constexpr u32 kEnd = 0x18 / 8;
        void* pListener = GetListener();
        if (pListener != nullptr) engine::GetCalls().profiler_end(engine::GetVirtual(pListener, kEnd), pListener, 0);
    }
    ProfilerSection(const ProfilerSection&) = delete;
    ProfilerSection& operator=(const ProfilerSection&) = delete;

private:
    using Profiler = lyr::LayerProfiler;
    static constexpr u32 kStateOff = 0;

    static Profiler* GetProfiler() { return *static_cast<Profiler**>(engine::GetAddresses().pProfiler); }
    static void* GetListener() {
        Profiler* pProfiler = GetProfiler();
        if (pProfiler == nullptr || (pProfiler->flags & Profiler::Flag_On) == 0 || pProfiler->state == kStateOff) return nullptr;
        return (pProfiler->flags & Profiler::Flag_Own) != 0 ? pProfiler : pProfiler->pListener;
    }
};

/// The object as a window's owner
MainScreen::WindowOwner* CastToWindowOwner(void* pObject) {
    const engine::Addresses& addresses = engine::GetAddresses();
    // The type's object is made at its first use
    auto** pType = static_cast<void**>(addresses.pWindowOwnerType);
    if (*pType == nullptr) *pType = static_cast<u8*>(addresses.pWindowOwnerTypeVtable) + kVirtualTableHeader;
    return reinterpret_cast<MainScreen::WindowOwner*>(
        engine::GetCalls().runtime_cast(engine::GetVirtual(pObject, 0), pObject, pType));
}

}  // namespace

void ColorVisionFilter::Draw(DrawHolder& holder, RenderBuffer& buffer) const {
    if (isOn != 1) return;
    DrawState state;
    record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    record::Apply(holder, state);

    const ShaderProgram& program = GetColorVisionProgram(*this);
    record::BindProgram(holder, program);
    const Uniforms uniforms = MakeUniforms(*this);
    const UniformBlock& block = GetUniformRing().Allocate(&uniforms, sizeof uniforms);
    record::ResolveProgram(program.state.lock, program);
    record::BindBlock(holder, block, program.GetUniformBlockLocation(0), 0);

    const RegisteredTextureData& color = record::GetShown(*buffer.GetRenderTargetColor(0));
    {
        record::Sampler sampler(false);
        sampler.Set(const_cast<RegisteredTextureData*>(&color));
        sampler.SetNearestMin();
        sampler.Bind(holder, program, 0);
        record::Barrier(holder, reinterpret_cast<const record::BarrierTarget&>(
                                    reinterpret_cast<const RegisteredTextureData&>(sampler.Get()).memory), {kTargetWrites});
    }
    record::BeginTargets(holder, buffer, 0);

    const auto& arrays = GetObject<PrimitiveShapeVertexArrays>(engine::GetAddresses().pPrimitiveVertexArrays);
    const auto& quad = reinterpret_cast<const IndexStream&>(
        GetObject<PrimitiveShapeMeshes>(engine::GetAddresses().pPrimitiveMeshes).screenQuad);
    record::BindVertexStates(holder, arrays.screenQuad);
    record::BindVertexBuffers(holder, arrays.screenQuad);
    record::DrawIndices(holder, quad, quad.primitive, 1);
    EndBuffer(holder, buffer);
    record::Barrier(holder, reinterpret_cast<const record::BarrierTarget&>(color.memory), {kTargetWrites});
}

RenderBuffer* MainScreen::Draw(DrawHolder& holder) const {
    const engine::Addresses& addresses = engine::GetAddresses();
    const ProfilerSection section;
    auto* const* ppRenderer = static_cast<lyr::LayerRenderer* const*>(addresses.pDisplayRenderer);
    lyr::LayerRenderer& renderer = **ppRenderer;
    renderer.CallLists(holder, 0);
    if (renderer.frameInterval != 0 ? renderer.frame % renderer.frameInterval != 0 : renderer.frame != 0) return nullptr;

    lyr::LayerDisplay& display = *renderer.ppDisplays[0];
    auto& buffer = reinterpret_cast<RenderBuffer&>(display.renderBuffer);
    record::BeginTargets(holder, buffer, 0);
    Viewport viewport;
    viewport.vtable = reinterpret_cast<u64>(addresses.pViewportVtable) + kVirtualTableHeader;
    viewport.bounds = CalcViewportBounds(buffer.GetVirtualWidth(), buffer.GetVirtualHeight(), *static_cast<const s32*>(addresses.pViewportMode));
    record::SetViewport(holder, viewport, buffer);
    EndBuffer(holder, buffer);
    if (pColorVision != nullptr) pColorVision->Draw(holder, buffer);

    const lyr::LayerDisplay& shown = *(*ppRenderer)->ppDisplays[0];
    if ((shown.flags & lyr::LayerDisplay::Flag_OwnWindowBlit) != 0) {
        const bool isBlit = (pPause->flags & Pause::Flag_NoBlit) == 0;
        CastToWindowOwner(pFramework->pOwner)->pBlit = isBlit ? shown.windowBlit : nullptr;
    }
    return &buffer;
}

}  // namespace agl
