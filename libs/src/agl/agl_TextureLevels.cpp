#include "agl/agl_TextureLevels.h"

#include <algorithm>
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

constexpr u32 kProgram = 248;
constexpr u32 kLevelsPerDispatch = 6;
constexpr u32 kGroupSize = 32;

struct Values {
    s32 levelCount = 0;
    u32 firstLevel = 0;   // the one that is read
    s32 lastX = 0;
    s32 lastY = 0;
};

const ShaderProgramVariations& GetPrograms() {
    struct Programs {
        struct Entry {
            u8 reserved00[8] = {};
            const ShaderProgramVariations* pVariations = nullptr;   // +0x08
        };
        u8 reserved00[0x10] = {};
        const Entry* const* ppEntries = nullptr;   // +0x10
    };
    return *(static_cast<const Programs*>(hr_pAglPrograms))->ppEntries[kProgram]->pVariations;
}

u32 GetDepth(const DynamicTextureShape& shape) {
    constexpr u32 kTypesWithLayers = (1u << DynamicTextureShape::Type_2dArray) |
                                     (1u << DynamicTextureShape::Type_2dMultisampleArray) |
                                     (1u << DynamicTextureShape::Type_Cube) |
                                     (1u << DynamicTextureShape::Type_CubeArray);
    constexpr u16 kTypes = 10;
    const bool hasLayers = shape.type < kTypes && (1u << shape.type & kTypesWithLayers) != 0;
    return hasLayers ? shape.depth : std::max<u32>(shape.depth, 1);
}

u32 GetLeastHeight(const DynamicTextureShape& shape) { return shape.type == DynamicTextureShape::Type_1dArray ? shape.height : 1; }

void Wait(DrawHolder& holder, u32 order) {
    constexpr u32 kTextures = nn::gfx::BarrierBit_InvalidateTexture;
    const bool takesL2 = (GetRenderManager().barrierFlags & RenderManager::BarrierFlag_L2Cache) != 0;
    nn::gfx::CommandBuffer(holder.pCommands)
        .Barrier(takesL2 ? order | kTextures | nn::gfx::BarrierBit_InvalidateL2Cache : order | kTextures);
}

/// A level of the texture on the whole viewport (texture_mip_level_draw_2d)
void DrawTextureLevel(DrawHolder& holder, f32 level, const TextureDraw& draw) {
    constexpr s32 kProgram_Texture = 9;
    constexpr u32 kVariation_Level = 2;
    constexpr u32 kConstant_Level = 3;
    const ShaderProgram& program = *GetSystemProgram(kProgram_Texture).pVariations->GetVariation(kVariation_Level);
    BindProgram(holder, program);
    SetConstant(holder, program, kConstant_Level, &level, sizeof level);
    DrawTexture(holder, program, draw);
}

u32 GetGroups(u32 size) { return (size + kGroupSize - 1) / kGroupSize; }

}  // namespace

void MakeTextureLevels(DrawHolder& holder, const RegisteredTextureData& texture, s32 option) {
    constexpr u32 kOrderAfterDispatch = 1;
    constexpr u32 kOrderAtEnd = 2;
    const DynamicTextureShape& shape = texture.shape;
    if (shape.levels < 2 || IsDepth(texture.format)) return;

    const bool takesOption = shape.type == DynamicTextureShape::Type_2dArray || shape.type == DynamicTextureShape::Type_2d;
    const ShaderProgramVariations& programs = GetPrograms();
    const ShaderProgram& program = *programs.GetVariation(takesOption && option > 0 ? static_cast<u32>(option) : 0);
    BindProgram(holder, program);
    {
        Sampler sampler(true);
        sampler.Set(&texture);
        sampler.Bind(holder, program, 0);
    }
    const u32 lowerLevels = shape.levels - 1;
    for (u32 first = 0; first < lowerLevels; first += kLevelsPerDispatch) {
        const u32 count = std::min(lowerLevels - first, kLevelsPerDispatch);
        const u32 width = shape.width >> first;
        const u32 height = std::max<u32>(shape.height >> first, GetLeastHeight(shape));
        const Values values = {static_cast<s32>(count), first, static_cast<s32>(width == 0 ? 0 : width - 1),
                               static_cast<s32>(height) - 1};
        const UniformBlock& block = GetUniformRing().Allocate(&values, sizeof values);
        ResolveProgram(program.state.lock, program);
        BindBlock(holder, block, program.GetUniformBlockLocation(0), 0);

        std::optional<Image> images[kLevelsPerDispatch];
        for (u32 i = 0; i < count; ++i) images[i].emplace(texture, first + 1 + i);
        for (u32 i = 0; i < count; ++i) {
            ResolveProgram(program.state.lock, program);
            agl::BindImage(holder, images[i]->Get(), program.pSlots50[i < program.slots50Count ? i : 0u].location, 0);
        }
        Wait(holder, kOrderAfterDispatch);
        const u32 writtenWidth = std::max<u32>(shape.width >> (first + 1), 1);
        const u32 writtenHeight = std::max<u32>(shape.height >> (first + 1), GetLeastHeight(shape));
        nn::gfx::CommandBuffer(holder.pCommands).Dispatch(static_cast<s32>(GetGroups(writtenWidth)),
                                                     static_cast<s32>(GetGroups(writtenHeight)), static_cast<s32>(GetDepth(shape)));
    }
    Wait(holder, kOrderAtEnd);
}

void DrawTextureLevels(DrawHolder& holder, const RegisteredTextureData& texture) {
    constexpr BarrierStages kAfterFragments = {nn::gfx::BarrierBit_OrderFragments};
    const DynamicTextureShape& shape = texture.shape;
    if (shape.levels < 2) return;

    LocalColorTarget target;
    reinterpret_cast<TargetData&>(target.Get()).Show(texture, 0, 0);
    LocalBuffer buffer;
    buffer.buffer.SetRenderTargetColor(0, &target.Get());

    Sampler sampler(false);
    sampler.Set(&texture);
    auto& data = reinterpret_cast<TextureSamplerData&>(sampler.Get());
    constexpr u32 kDirty_Filter = 4;
    constexpr u32 kDirty_Lod = 8;
    data.desc.mipFilter = 1;
    data.dirty |= kDirty_Filter;

    DrawState state;
    Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    Apply(holder, state);

    const auto getSize = [&shape](u32 level) {
        return Size{static_cast<f32>(std::max<u32>(shape.width >> level, 1)),
                    static_cast<f32>(std::max<u32>(shape.height >> level, GetLeastHeight(shape)))};
    };
    const Size whole = getSize(0);
    for (u32 level = 1; level < shape.levels; level++) {
        const Size size = getSize(level);
        const f32 source = static_cast<f32>(level - 1);
        data.desc.minLod = data.desc.maxLod = source;
        data.desc.lodBias = 0.0f;
        data.dirty |= kDirty_Lod;

        buffer.SetSize(size);
        SetViewport(holder, buffer.viewport, buffer.buffer);
        Barrier(holder, reinterpret_cast<const BarrierTarget&>(texture), kAfterFragments);
        target.Get().SetMipLevel(level);
        BeginTargets(holder, buffer.buffer, 1);
        const f32 scale[2] = {size.width / whole.width, size.height / whole.height};
        const f32 position[2] = {};
        TextureDraw draw;
        draw.pSampler = &data;
        draw.pViewport = &buffer.viewport;
        draw.pScale = scale;
        draw.pPosition = position;
        DrawTextureLevel(holder, source, draw);
        PopTarget(holder);
    }
    Barrier(holder, reinterpret_cast<const BarrierTarget&>(texture), kAfterFragments);
}

}  // namespace agl::record
