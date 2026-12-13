#include "agl/agl_TextureLevels.h"
#include "nn/util/util_MinMax.h"

#include <optional>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureDraw.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace agl::record {

namespace {

constexpr u32 kLevelsPerDispatch = 6;
constexpr u32 kGroupSize = 32;
constexpr u32 kConstant_Level = 3;
constexpr u32 kConstant_Layer = 4;   // a float: the layer, or the depth's fraction
constexpr u32 kConstant_Face = 0x12;
constexpr s32 kFaces = 6;

struct Values {
    s32 levelCount = 0;
    u32 firstLevel = 0;   // the one that is read
    s32 lastX = 0;
    s32 lastY = 0;
};

const ShaderProgramVariations& GetPrograms() { return *GetSystemProgram(SystemShaderProgram::Mipmap).pVariations; }

bool HasLayers(const DynamicTextureShape& shape) {
    constexpr u32 kTypesWithLayers = (1u << DynamicTextureShape::Type_2dArray) |
                                     (1u << DynamicTextureShape::Type_2dMultisampleArray) |
                                     (1u << DynamicTextureShape::Type_Cube) |
                                     (1u << DynamicTextureShape::Type_CubeArray);
    constexpr u16 kTypes = 10;
    return shape.type < kTypes && (1u << shape.type & kTypesWithLayers) != 0;
}

u32 GetDepth(const DynamicTextureShape& shape) { return HasLayers(shape) ? shape.depth : nn::util::Max<u32>(shape.depth, 1); }

u32 GetLeastHeight(const DynamicTextureShape& shape) { return shape.type == DynamicTextureShape::Type_1dArray ? shape.height : 1; }

void Wait(DrawHolder& holder, u32 order) {
    constexpr u32 kTextures = nn::gfx::BarrierBit_InvalidateTexture;
    const bool takesL2 = (GetRenderManager().barrierFlags & RenderManager::BarrierFlag_L2Cache) != 0;
    nn::gfx::CommandBuffer(holder.pCommands)
        .Barrier(takesL2 ? order | kTextures | nn::gfx::BarrierBit_InvalidateL2Cache : order | kTextures);
}

/// A level of the texture on the whole viewport (texture_mip_level_draw_2d)
void DrawTextureLevel(DrawHolder& holder, f32 level, const TextureDraw& draw) {
    constexpr u32 kVariation_Level = 2;
    const ShaderProgram& program = *GetSystemProgram(SystemShaderProgram::Texture).pVariations->GetVariation(kVariation_Level);
    BindProgram(program, holder);
    SetConstant(holder, program, kConstant_Level, &level, sizeof level);
    DrawTexture(holder, program, draw);
}

/// A layer of a level of a texture with layers or depth: the shape's program (its default for the level -1), the
/// layer or the face as given, the level and the draw (f_83558c80, f_83558d70, f_83558e50, f_83558f40)
void DrawLayerLevel(DrawHolder& holder, SystemShaderProgram index, f32 level, const f32* pLayer, const s32* pFace,
                    const TextureDraw& draw) {
    const ShaderProgramVariations& variations = *GetSystemProgram(index).pVariations;
    const ShaderProgram& program = level == -1.0f ? *variations.pDefault : *variations.pPrograms;
    BindProgram(program, holder);
    if (pLayer != nullptr) SetConstant(holder, program, kConstant_Layer, pLayer, sizeof *pLayer);
    if (pFace != nullptr) SetConstant(holder, program, kConstant_Face, pFace, sizeof *pFace);
    SetConstant(holder, program, kConstant_Level, &level, sizeof level);
    DrawTexture(holder, program, draw);
}

u32 GetGroups(u32 size) { return (size + kGroupSize - 1) / kGroupSize; }

}  // namespace

void MakeTextureLevels(DrawHolder& holder, const TextureData& texture, s32 option) {
    constexpr u32 kOrderAfterDispatch = 1;
    constexpr u32 kOrderAtEnd = 2;
    const DynamicTextureShape& shape = texture.shape;
    if (shape.levels < 2 || IsDepth(texture.format)) return;

    const bool takesOption = shape.type == DynamicTextureShape::Type_2dArray || shape.type == DynamicTextureShape::Type_2d;
    const ShaderProgramVariations& programs = GetPrograms();
    const ShaderProgram& program = *programs.GetVariation(takesOption && option > 0 ? static_cast<u32>(option) : 0);
    BindProgram(program, holder);
    {
        Sampler sampler(true);
        sampler.Set(&texture);
        sampler.Bind(holder, program, 0);
    }
    const u32 lowerLevels = shape.levels - 1;
    for (u32 first = 0; first < lowerLevels; first += kLevelsPerDispatch) {
        const u32 count = nn::util::Min(lowerLevels - first, kLevelsPerDispatch);
        const u32 width = shape.width >> first;
        const u32 height = nn::util::Max<u32>(shape.height >> first, GetLeastHeight(shape));
        const Values values = {static_cast<s32>(count), first, static_cast<s32>(width == 0 ? 0 : width - 1),
                               static_cast<s32>(height) - 1};
        const UniformBlock& block = GetUniformRing().Allocate(&values, sizeof values);
        ResolveProgram(program.state.lock, program);
        BindBlock(block, holder, program.GetUniformBlockLocation(0), 0);

        std::optional<Image> images[kLevelsPerDispatch];
        for (u32 i = 0; i < count; ++i) images[i].emplace(texture, first + 1 + i);
        for (u32 i = 0; i < count; ++i) {
            ResolveProgram(program.state.lock, program);
            agl::BindImage(images[i]->Get(), holder, program.pSlots50[i < program.slots50Count ? i : 0u].location, 0);
        }
        Wait(holder, kOrderAfterDispatch);
        const u32 writtenWidth = nn::util::Max<u32>(shape.width >> (first + 1), 1);
        const u32 writtenHeight = nn::util::Max<u32>(shape.height >> (first + 1), GetLeastHeight(shape));
        nn::gfx::CommandBuffer(holder.pCommands).Dispatch(static_cast<s32>(GetGroups(writtenWidth)),
                                                     static_cast<s32>(GetGroups(writtenHeight)), static_cast<s32>(GetDepth(shape)));
    }
    Wait(holder, kOrderAtEnd);
}

void DrawTextureLevels(const TextureData& texture, DrawHolder& holder) {
    constexpr BarrierStages kAfterFragments = {nn::gfx::BarrierBit_OrderFragments};
    const DynamicTextureShape& shape = texture.shape;
    if (shape.levels < 2) return;

    LocalColorTarget target;
    target.Get().Show(texture, 0, 0);
    LocalBuffer buffer;
    buffer.buffer.SetRenderTargetColor(0, &target.Get());

    Sampler sampler(false);
    sampler.Set(&texture);
    auto& data = sampler.Get();
    constexpr u32 kDirty_Filter = 4;
    constexpr u32 kDirty_Lod = 8;
    data.desc.mipFilter = 1;
    data.dirty |= kDirty_Filter;

    DrawState state;
    Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    Apply(state, holder);

    const auto getSize = [&shape](u32 level) {
        return Size{static_cast<f32>(nn::util::Max<u32>(shape.width >> level, 1)),
                    static_cast<f32>(nn::util::Max<u32>(shape.height >> level, GetLeastHeight(shape)))};
    };
    const Size whole = getSize(0);
    for (u32 level = 1; level < shape.levels; level++) {
        const Size size = getSize(level);
        const f32 source = static_cast<f32>(level - 1);
        data.desc.minLod = data.desc.maxLod = source;
        data.desc.lodBias = 0.0f;
        data.dirty |= kDirty_Lod;

        const u32 layers = HasLayers(shape) ? shape.depth : nn::util::Max<u32>(shape.depth >> level, 1);

        buffer.SetSize(size);
        SetViewport(buffer.viewport, holder, buffer.buffer);
        const f32 scale[2] = {size.width / whole.width, size.height / whole.height};
        const f32 position[2] = {};
        TextureDraw draw;
        draw.pSampler = &data;
        draw.pViewport = &buffer.viewport;
        draw.pScale = scale;
        draw.pPosition = position;
        Barrier(texture, holder, kAfterFragments);
        for (u32 layer = 0; layer < layers; layer++) {
            target.Get().SetLayer(layer);
            target.Get().SetMipLevel(level);
            BeginTargets(buffer.buffer, holder, 1);
            switch (shape.type) {
            case DynamicTextureShape::Type_2d:
                DrawTextureLevel(holder, source, draw);
                break;
            case DynamicTextureShape::Type_3d: {
                const f32 depth = static_cast<f32>(layer) / static_cast<f32>(layers);
                DrawLayerLevel(holder, SystemShaderProgram::Texture3d, source, &depth, nullptr, draw);
                break;
            }
            case DynamicTextureShape::Type_2dArray: {
                const f32 arrayLayer = static_cast<f32>(layer);
                DrawLayerLevel(holder, SystemShaderProgram::Texture2dArray, source, &arrayLayer, nullptr, draw);
                break;
            }
            case DynamicTextureShape::Type_Cube: {
                const s32 face = static_cast<s32>(layer);
                DrawLayerLevel(holder, SystemShaderProgram::TextureCubeMap, source, nullptr, &face, draw);
                break;
            }
            case DynamicTextureShape::Type_CubeArray: {
                const f32 cube = static_cast<f32>(static_cast<s32>(layer) / kFaces);
                const s32 face = static_cast<s32>(layer) % kFaces;
                DrawLayerLevel(holder, SystemShaderProgram::TextureCubeMapArray, source, &cube, &face, draw);
                break;
            }
            default:
                break;
            }
            PopTarget(holder);
        }
    }
    Barrier(texture, holder, kAfterFragments);
}

void DrawTextureLevel2d(f32 level, DrawHolder& holder, TextureSamplerData* pSampler, const Viewport* pViewport, const f32* pScale,
                        const f32* pPosition) {
    TextureDraw draw;
    draw.pSampler = pSampler;
    draw.pViewport = pViewport;
    draw.pScale = pScale;
    draw.pPosition = pPosition;
    DrawTextureLevel(holder, level, draw);
}

}  // namespace agl::record
