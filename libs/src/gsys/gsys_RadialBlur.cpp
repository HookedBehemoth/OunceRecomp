#include "gsys/gsys_RadialBlur.h"

#include <algorithm>

#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureDraw.h"
#include "nvn/nvn_Enum.h"

namespace gsys {

namespace {

constexpr s32 kProgramBlur = 142;
constexpr s32 kProgramBlurred = 143;
constexpr u32 kConstant_Size = 0;
constexpr u32 kConstant_Place = 1;
constexpr u32 kConstant_Colors = 2;
constexpr f32 kBorder = 2.83f;   // in pixels

template <typename T>
const T& GetObject(const void* pSlot) { return **static_cast<const T* const*>(pSlot); }

agl::TextureSamplerData& AsData(ShadowTextureSampler& sampler) { return reinterpret_cast<agl::TextureSamplerData&>(sampler); }

const agl::ShaderProgramVariations& GetProgram(const void* pSlot, s32 index) {
    struct Programs {
        u8 reserved00[0x10] = {};
        const agl::ShaderProgram* const* ppPrograms = nullptr;   // +0x10
    };
    return *GetObject<Programs>(pSlot).ppPrograms[index]->pVariations;
}

agl::Viewport MakeViewport(const agl::RenderBuffer& buffer) {
    agl::Viewport viewport;
    viewport.vtable = reinterpret_cast<u64>(engine::GetAddresses().pViewportVtable) + agl::kVirtualTableHeader;
    viewport.bounds = agl::CalcViewportBounds(buffer.GetVirtualWidth(), buffer.GetVirtualHeight(),
                                              *static_cast<const s32*>(engine::GetAddresses().pViewportMode));
    return viewport;
}

void BeginBuffer(agl::DrawHolder& holder, agl::RenderBuffer& buffer) {
    const agl::Viewport viewport = MakeViewport(buffer);
    agl::record::BeginTargets(holder, buffer, 0);
    agl::record::SetViewport(holder, viewport, buffer);
}

void EndBuffer(agl::DrawHolder& holder, agl::RenderBuffer& buffer) {
    constexpr u32 kRenderBufferEnd = 0x28 / 8;
    void* pCode = engine::GetVirtual(&buffer, kRenderBufferEnd);
    if (pCode == engine::GetAddresses().pRenderBufferEnd) {
        agl::record::PopTarget(holder);
    } else {
        engine::GetCalls().render_buffer_end(pCode, &buffer, &holder);
    }
}

/// Wait until what was drawn into the texture can be read
void WaitForTexture(agl::DrawHolder& holder, const agl::RegisteredTextureData& texture) {
    constexpr u32 kTargetWrites = 2;
    agl::record::Barrier(holder, reinterpret_cast<const agl::record::BarrierTarget&>(texture.memory), {kTargetWrites});
}

void SetPlainState(agl::DrawHolder& holder) {
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    agl::record::Apply(holder, state);
}

void SetLinear(ShadowTextureSampler& sampler) {
    constexpr u8 kLinear = ShadowSamplerFilter::Value1;
    sampler.SetFilter(kLinear, kLinear, ShadowSamplerFilter::None);
}

struct PlaceConstant {
    f32 x;
    f32 y;
    f32 depth;
    f32 strength;
};

}  // namespace

agl::DrawState RadialBlur::Item::MakeState() const {
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = depthTest;
    state.depthWrite = 0;
    state.flags = (state.flags & ~1u) | blends;
    state.blend[0].srcColor = state.blend[0].srcAlpha = blendSource;
    state.blend[0].dstColor = state.blend[0].dstAlpha = blendDestination;
    state.blend[0].colorEquation = state.blend[0].alphaEquation = blendEquation;
    return state;
}

void RadialBlur::Texture::Allocate(agl::DrawHolder& holder, const agl::RegisteredTextureData& like, u32 divisor, const char* pName,
                                   engine::TexturePlace place) {
    Free();
    agl::DynamicTextureDesc desc;
    desc.pName = pName;
    desc.format = like.format;
    desc.width = (divisor == 1 ? like.GetWidth() : like.shape.width) / divisor;
    desc.height = like.GetHeight() / divisor;
    pTexture = &agl::record::AllocateTexture(holder, desc, place);
    memory = pTexture->memory;
}

void RadialBlur::Texture::Free() {
    void* pOld = pTexture;
    agl::record::FreeTexture(pOld);
    pTexture = nullptr;
}

void RadialBlur::View::ShowMemory(const Texture& memory, const agl::RegisteredTextureData& like, u32 width, u32 height) {
    const u8 flags = memory.pTexture->shape.flags;
    if (blurred.GetWidth() != width || blurred.GetHeight() != height || blurred.format != like.format || blurred.shape.flags != flags) {
        blurred.format = like.format;
        blurred.SetUpShape(agl::DynamicTextureShape::Type_2d, width, height, 1, 1, flags, 0);
    }
    blurred.memory = memory.memory;
    blurred.Reregister(nullptr, false);
}

void RadialBlur::View::BeginBlurred(agl::DrawHolder& holder, u32 width, u32 height) {
    agl::record::SetTargetTexture(target, blurred);
    buffer.SetRenderTargetColor(0, &target);
    buffer.SetVirtualSize(static_cast<f32>(width), static_cast<f32>(height));
    buffer.SetPhysicalArea(0.0f, 0.0f, static_cast<f32>(width), static_cast<f32>(height));
    BeginBuffer(holder, buffer);
}

void RadialBlur::View::Reduce(agl::DrawHolder& holder, const agl::RegisteredTextureData& source) {
    const u32 width = source.shape.width / 2u;
    const u32 height = source.GetHeight() / 2;
    ShowMemory(half, source, width, height);
    BeginBlurred(holder, width, height);
    AsData(sampler).Show(source);
    sampler.SetLod(0.0f, 1.0f, 0.0f);
    SetLinear(sampler);
    SetPlainState(holder);

    const agl::Viewport viewport = MakeViewport(buffer);
    const f32 scale[2] = {1.0f, 1.0f};
    const f32 position[2] = {};
    agl::record::TextureDraw draw;
    draw.pSampler = &AsData(sampler);
    draw.pViewport = &viewport;
    draw.pScale = scale;
    draw.pPosition = position;
    agl::record::DrawReducedTexture(holder, draw, 1, 1.0f);
    agl::record::PopTarget(holder);
    WaitForTexture(holder, blurred);
}

void RadialBlur::View::Blur(agl::DrawHolder& holder, const Item& item, const Place& place, const agl::RegisteredTextureData& source) {
    const agl::DynamicTexture& memory = *picture.pTexture;
    const auto scaled = [&](u32 size, u32 largest) {
        const s32 value = static_cast<s32>(item.scale * static_cast<f32>(size));
        return static_cast<u32>(value < 1 ? 1 : std::min(value, static_cast<s32>(largest)));
    };
    const u32 width = scaled(source.GetWidth(), memory.GetWidth());
    const u32 height = scaled(source.GetHeight(), memory.GetHeight());
    ShowMemory(picture, source, width, height);

    const agl::ShaderProgramVariations& variations = GetProgram(engine::GetAddresses().pScaledDrawPrograms, kProgramBlur);
    const s32 last = static_cast<s32>(variations.count);
    const s32 variation = item.sampleCount > 1 ? std::min(item.sampleCount / 2 - 1, last) : 0;
    const agl::ShaderProgram& program = *variations.GetVariation(static_cast<u32>(variation));

    BeginBlurred(holder, width, height);
    AsData(sampler).Show(source);
    sampler.SetLod(0.0f, 1.0f, 0.0f);
    SetLinear(sampler);
    agl::record::BindProgram(holder, program);
    const PlaceConstant placeConstant = {place.x, place.y, place.depth, item.strength};
    agl::record::SetConstant(holder, program, kConstant_Place, &placeConstant, sizeof placeConstant);
    const f32 size = kBorder / static_cast<f32>(height) + place.size;
    const f32 sizeConstant[2] = {size, size * static_cast<f32>(width) / static_cast<f32>(height)};
    agl::record::SetConstant(holder, program, kConstant_Size, sizeConstant, sizeof sizeConstant);

    const auto& arrays = GetObject<agl::PrimitiveShapeVertexArrays>(engine::GetAddresses().pPrimitiveVertexArrays);
    const auto& meshes = GetObject<agl::PrimitiveShapeMeshes>(engine::GetAddresses().pPrimitiveMeshes);
    agl::record::BindVertexStates(holder, arrays.unk14a8);
    agl::record::BindVertexBuffers(holder, arrays.unk14a8);
    agl::record::BindTexture(holder, program, 0, reinterpret_cast<agl::TextureSampler&>(sampler));
    agl::record::DrawIndices(holder, meshes.unke90, meshes.unke90.primitive, 1);
    agl::record::PopTarget(holder);
    WaitForTexture(holder, blurred);
}

void RadialBlur::View::DrawBlurred(agl::DrawHolder& holder, const Item& item, const RadialBlur& blur, const Place& place) {
    const agl::ShaderProgram& program = *GetProgram(engine::GetAddresses().pAglPrograms, kProgramBlurred).pDefault;
    SetLinear(sampler);
    AsData(sampler).Show(blurred);
    agl::record::BindProgram(holder, program);
    const PlaceConstant placeConstant = {place.x, place.y, place.depth, item.strength};
    agl::record::SetConstant(holder, program, kConstant_Place, &placeConstant, sizeof placeConstant);
    const f32 sizeConstant[2] = {place.size,
                                 place.size * static_cast<f32>(blurred.GetWidth()) / static_cast<f32>(blurred.GetHeight())};
    agl::record::SetConstant(holder, program, kConstant_Size, sizeConstant, sizeof sizeConstant);
    agl::record::SetConstant(holder, program, kConstant_Colors, item.colors, sizeof item.colors);

    agl::record::BindVertexStates(holder, blur.vertices);
    agl::record::BindVertexBuffers(holder, blur.vertices);
    agl::record::BindTexture(holder, program, 0, reinterpret_cast<agl::TextureSampler&>(sampler));
    const auto& stream = reinterpret_cast<const agl::IndexStream&>(blur.indices);
    agl::record::DrawIndices(holder, stream, stream.primitive, 1);
}

void RadialBlur::Begin(agl::DrawHolder& holder, u32 view, const agl::RegisteredTextureData& color) {
    GetView(view).picture.Allocate(holder, color, 1, "radial_blur", engine::TexturePlace::RadialBlur);
}

void RadialBlur::End(u32 view) { GetView(view).picture.Free(); }

void RadialBlur::DrawOver(agl::DrawHolder& holder, View& view, const Item& item, const Place& place, agl::RenderBuffer& buffer,
                          const agl::RegisteredTextureData& source, bool isObject) {
    SetPlainState(holder);
    view.Blur(holder, item, place, source);
    BeginBuffer(holder, buffer);
    agl::DrawState state = item.MakeState();
    if (isObject) state.depthFunc = view.isDepthReversed & 1 ? static_cast<u8>(nvn::DepthFunc::Gequal) : static_cast<u8>(nvn::DepthFunc::Lequal);
    agl::record::Apply(holder, state);
    view.DrawBlurred(holder, item, *this, place);
    EndBuffer(holder, buffer);
    WaitForTexture(holder, agl::record::GetShown(*const_cast<agl::RenderTargetColor*>(buffer.GetRenderTargetColor(0))));
}

void RadialBlur::DrawObjects(agl::DrawHolder& holder, u32 viewIndex, agl::RenderBuffer& buffer,
                             const agl::RegisteredTextureData& color) {
    const s32 depthMode = *static_cast<const s32*>(engine::GetAddresses().pGraphicsDepthMode);
    const f32 nearest = depthMode != 0 ? 0.0f : -1.0f;
    const f32 farthest = static_cast<u32>(depthMode) > 1 ? 0.0f : 1.0f;
    View& view = GetView(viewIndex);
    for (s32 i = 0; i < count; ++i) {
        const u32 object = view.pOrder[static_cast<u32>(i) < view.orderCount ? i : 0];
        if ((pViewMasks[object < maskCount ? object : 0u] & 1u << (viewIndex & 31u)) == 0) continue;
        const Place& place = view.pPlaces[object < view.placeCount ? object : 0u];
        if (!(nearest <= place.depth && place.depth <= farthest)) continue;
        DrawOver(holder, view, pItems[object < itemCount ? object : 0u], place, buffer, color, true);
    }
}

void RadialBlur::DrawMiddle(agl::DrawHolder& holder, u32 viewIndex, agl::RenderBuffer& buffer,
                            const agl::RegisteredTextureData& color) {
    View& view = GetView(viewIndex);
    view.half.Allocate(holder, color, 2, "radial_blur_HalfBuffer", engine::TexturePlace::RadialBlurHalf);
    view.Reduce(holder, color);
    if ((viewMask >> (viewIndex & 31u) & 1u) != 0) DrawOver(holder, view, middle, view.middle, buffer, *view.half.pTexture, false);
    view.half.Free();
}

}  // namespace gsys
