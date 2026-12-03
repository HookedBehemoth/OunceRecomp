#include "agl/agl_TextureLevels.h"

#include <algorithm>
#include <optional>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "nvn/nvn_Procs.h"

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
    return *(*static_cast<const Programs* const*>(engine::GetAddresses().pAglPrograms))->ppEntries[kProgram]->pVariations;
}

bool IsDepthFormat(u8 format) {
    constexpr u32 kFirst = 0x5a;
    constexpr u32 kCount = 5;
    return static_cast<u32>(format) - kFirst < kCount;
}

u32 GetDepth(const DynamicTextureShape& shape) {
    constexpr u32 kTypesWithLayers = 0x350;   // (a bit for each texture type)
    constexpr u16 kTypes = 10;
    const bool hasLayers = shape.type < kTypes && (1u << shape.type & kTypesWithLayers) != 0;
    return hasLayers ? shape.depth : std::max<u32>(shape.depth, 1);
}

u32 GetLeastHeight(const DynamicTextureShape& shape) { return shape.type == DynamicTextureShape::Type_1dArray ? shape.height : 1; }

void Wait(DrawHolder& holder, u32 order) {
    constexpr u32 kTextures = 0x10;
    constexpr u32 kL2Cache = 0x100;
    const bool takesL2 = (GetRenderManager().barrierFlags & RenderManager::BarrierFlag_L2Cache) != 0;
    nvn::GetProcs().CommandBufferBarrier(holder.pCommands, takesL2 ? order | kTextures | kL2Cache : order | kTextures);
}

u32 GetGroups(u32 size) { return (size + kGroupSize - 1) / kGroupSize; }

}  // namespace

void MakeTextureLevels(DrawHolder& holder, const RegisteredTextureData& texture, s32 option) {
    constexpr u32 kOrderAfterDispatch = 1;
    constexpr u32 kOrderAtEnd = 2;
    const DynamicTextureShape& shape = texture.shape;
    if (shape.levels < 2 || IsDepthFormat(texture.format)) return;

    const bool takesOption = shape.type == DynamicTextureShape::Type_2dArray || shape.type == DynamicTextureShape::Type_2d;
    const ShaderProgramVariations& programs = GetPrograms();
    const ShaderProgram& program = *programs.GetVariation(takesOption && option > 0 ? static_cast<u32>(option) : 0);
    BindProgram(holder, program);
    {
        Sampler sampler(true);
        sampler.Set(const_cast<RegisteredTextureData*>(&texture));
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
        nvn::GetProcs().CommandBufferDispatchCompute(holder.pCommands, static_cast<s32>(GetGroups(writtenWidth)),
                                                     static_cast<s32>(GetGroups(writtenHeight)), static_cast<s32>(GetDepth(shape)));
    }
    Wait(holder, kOrderAtEnd);
}

}  // namespace agl::record
