#include "gsys/gsys_SkyTables.h"
#include "nn/util/util_MinMax.h"

#include <cstring>

#include "agl/agl_LocalTargets.h"
#include "agl/agl_TextureDraw.h"
#include "engine/engine_Calls.h"
#include "engine/engine_Deviation.h"
#include "gsys/gsys_SkyAtmosphere.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "ounce/ounce_Texels.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace gsys {

namespace {

constexpr u32 kTexture_Transmittance = 4;
constexpr u32 kTexture_Unk428 = 5;
constexpr u32 kTexture_Unk238 = 6;
constexpr u32 kColorMaskAll = 0xf;
constexpr u32 kColorMaskRgb = 7;

void DrawScreenQuad(agl::DrawHolder& holder) {
    const agl::VertexArray& quad = agl::record::GetShapeVertexArrays().screenQuad;
    agl::record::BindVertexStates(quad, holder);
    agl::record::BindVertexBuffers(quad, holder);
    const auto& mesh = agl::record::GetShapeMeshes().screenQuad;
    agl::record::DrawIndices(mesh, holder, mesh.primitive, 1);
}

/// Draws into one of the view's textures (f_802a41f0 and what follows it)
class TableTarget {
public:
    TableTarget(agl::DrawHolder& holder, EnvSkyFogSettings& view, const agl::TextureData& texture)
        : m_Holder(holder), m_View(view) {
        constexpr u32 kAllTargets = 0xff;
        agl::RenderBuffer& buffer = view.GetBuffer();
        for (s32 i = 0; i < agl::RenderBuffer::ColorTargetCount; ++i) buffer.SetRenderTargetColor(i, nullptr);
        buffer.SetRenderTargetDepth(nullptr);
        constexpr u16 k2dArray = 3;
        const u32 least = texture.shape.type == k2dArray ? texture.shape.height : 1u;
        const auto width = static_cast<f32>(nn::util::Max<u32>(texture.shape.width, 1));
        const auto height = static_cast<f32>(nn::util::Max<u32>(texture.shape.height, least));
        buffer.SetVirtualSize(width, height);
        buffer.SetPhysicalArea(0.0f, 0.0f, width, height);
        const agl::Viewport viewport = agl::record::MakeViewport(width, height);
        agl::record::SetViewport(viewport, holder, buffer);
        agl::TargetData& target = view.GetTarget();
        target.Show(texture, 0, 0);
        buffer.SetRenderTargetColor(0, &target);
        view.usedTargets |= 1;
        agl::record::BeginTargets(buffer, holder, kAllTargets);
    }
    ~TableTarget() {
        constexpr u32 kTargetsThenTextures = nn::gfx::BarrierBit_OrderFragments | nn::gfx::BarrierBit_InvalidateTexture;
        agl::record::PopTarget(m_Holder);
        const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
        nn::gfx::CommandBuffer(m_Holder.pCommands).Barrier(takesL2 ? kTargetsThenTextures | nn::gfx::BarrierBit_InvalidateL2Cache
                                                                         : kTargetsThenTextures);
        m_View.usedTargets = 0;
    }
    TableTarget(const TableTarget&) = delete;
    TableTarget& operator=(const TableTarget&) = delete;

private:
    agl::DrawHolder& m_Holder;
    EnvSkyFogSettings& m_View;
};

void ApplyState(agl::DrawHolder& holder, u32 colorMask) {
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    if (colorMask != kColorMaskAll) state.colorMask = (state.colorMask & ~kColorMaskAll) | colorMask;
    agl::record::Apply(state, holder);
}

void BindBlocks(agl::DrawHolder& holder, const agl::ShaderProgram& program, RmSkyGround& sky, EnvSkyFogSettings& view) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(sky.GetDimsBlock(), holder, program.GetUniformBlockLocation(0), 0);
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(view.GetAtmosphereBlock(), holder, program.GetUniformBlockLocation(1), 0);
}

agl::TextureSampler& AsSampler(agl::TextureSamplerData& sampler) { return sampler; }

const agl::ShaderProgram& GetSkyProgram(const RmSkyGround& sky) {
    constexpr u32 kOption_Stars = 2;   // (both names are guesses)
    constexpr u32 kOption_Second = 1;
    const agl::ShaderProgramVariations& variations = *sky.GetProgram(RmSkyGround::Program_Table).pVariations;
    u32 index = 0;
    if ((sky.flags & RmSkyGround::Flag_TableOption1) != 0) index += variations.GetOptionStride(kOption_Second);
    if ((sky.flags & RmSkyGround::Flag_TableOption2) != 0) index += variations.GetOptionStride(kOption_Stars);
    return *variations.GetVariation(index);
}

/// The same colour on the texture's whole area
void FillTable(agl::DrawHolder& holder, EnvSkyFogSettings& view, agl::TextureSamplerData& table) {
    const TableTarget target(holder, view, table);
    const auto* pColor = engine::pSkyTableFill;
    const f32 color[4] = {pColor[0], pColor[1], pColor[2], 1.0f};
    agl::record::FillColor(holder, table.shape, color);
}

}  // namespace

void DrawSkyTables(RmSkyGround& sky, agl::DrawHolder& holder, u32 viewSlot) {
    constexpr u32 kOn = 7;
    constexpr u32 kAnyUse = RmSkyGround::Flag_Unk5 | RmSkyGround::Flag_Fog;
    if ((sky.flags & kOn) != kOn) return;
    EnvSkyFogSettings& view = sky.pFogSettings[viewSlot < sky.viewCount ? viewSlot : 0];
    if (view.enabledA != 1 || (sky.flags & RmSkyGround::Flag_TablesKept) != 0 || (sky.flags & kAnyUse) == 0) return;

    ApplyState(holder, kColorMaskAll);
    {
        const TableTarget target(holder, view, view.table);
        const agl::ShaderProgram& program = GetSkyProgram(sky);
        agl::record::BindProgram(program, holder);
        BindBlocks(holder, program, sky, view);
        agl::record::BindTexture(program, holder, kTexture_Transmittance, AsSampler(sky.GetTexture330()));
        DrawScreenQuad(holder);
    }
    if ((sky.flags & RmSkyGround::Flag_MoreTables) != 0) {
        {
            const TableTarget target(holder, view, view.GetTableB());
            const agl::ShaderProgram& program = *sky.GetProgram(RmSkyGround::Program_TableB).pVariations->pDefault;
            agl::record::BindProgram(program, holder);
            BindBlocks(holder, program, sky, view);
            agl::record::BindTexture(program, holder, kTexture_Unk428, AsSampler(sky.GetTexture428()));
            agl::record::BindTexture(program, holder, kTexture_Unk238, AsSampler(sky.GetTexture238()));
            DrawScreenQuad(holder);
        }
        const TableTarget target(holder, view, view.GetTableC());
        const agl::ShaderProgram& program = *sky.GetProgram(RmSkyGround::Program_TableC).pVariations->pDefault;
        agl::record::BindProgram(program, holder);
        BindBlocks(holder, program, sky, view);
        agl::record::BindTexture(program, holder, kTexture_Unk238, AsSampler(sky.GetTexture238()));
        DrawScreenQuad(holder);
    }
    if ((sky.flags & RmSkyGround::Flag_FillTables) == 0) return;
    ApplyState(holder, kColorMaskRgb);
    FillTable(holder, view, view.table);
    if ((sky.flags & RmSkyGround::Flag_MoreTables) == 0) return;
    FillTable(holder, view, view.GetTableB());
    FillTable(holder, view, view.GetTableC());
}


namespace {

/// The texture's storage as the CPU sees it: null without a block, its pool or the pool's mapping
u8* GetStorage(const agl::TextureData& texture) {
    const agl::GPUMemBlockBase* pBlock = texture.memory.pBlock;
    if (pBlock == nullptr || pBlock->GetMemoryPool() == nullptr) return nullptr;
    u8* pBase = static_cast<u8*>(pBlock->GetMemoryPool()->GetCpuAddress());
    return pBase != nullptr ? pBase + texture.memory.offset : nullptr;
}

void CopyTablePart(const agl::TextureData& texture, const void* pPart, u64 size) {
    u8* pStorage = GetStorage(texture);
    // DEVIATION(sky-tables-host-texels): the part goes to the host's image of the texture, and the storage stays unwritten
    if (ounce::HandOverStorageTexels(pStorage, pPart, size)) {
        OUNCE_DEVIATION(sky-tables-host-texels);
        return;
    }
    std::memcpy(pStorage, pPart, size);
}

/// The CPU's cache of the texture's storage written back, where its pool is CPU-cached, and of its second memory
void FlushTable(const agl::TextureData& texture) {
    constexpr u32 kPoolFlag_CpuCached = 1u << 2;
    if (agl::detail::MemoryPool* pPool = texture.memory.pPool) {
        const u64 size = texture.shape.size;
        const u64 offset = texture.memory.offset;
        nn::gfx::ResourceBackend& backend = nn::gfx::GetResourceBackend();
        if ((backend.MemoryPoolGetFlags(pPool->GetNvnMemoryPool()) & kPoolFlag_CpuCached) != 0) {
            const u64 first = offset & ~u64{0x3f};
            backend.MemoryPoolFlushMappedRange(pPool->GetNvnMemoryPool(), static_cast<s64>(first),
                                               ((size + offset + 0x3f) & ~u64{0x3f}) - first);
        }
    }
    if (texture.secondMemory.pPool != nullptr) texture.secondMemory.FlushCpuCache(texture.shape.secondSize);
}

}  // namespace

bool CopySkyTables(RmSkyGround& sky, const void* pPart238, u64 size238, const void* pPart330, u64 size330,
                   const void* pPart428, u64 size428) {
    if (sky.texture238.shape.size != size238) return false;
    if (sky.texture330.shape.size != size330 || sky.texture428.shape.size != size428) return false;
    CopyTablePart(sky.texture238, pPart238, size238);
    CopyTablePart(sky.texture330, pPart330, size330);
    CopyTablePart(sky.texture428, pPart428, size428);
    FlushTable(sky.texture238);
    FlushTable(sky.texture330);
    FlushTable(sky.texture428);
    WriteSkyDimsBlock(sky);
    sky.flags &= ~(RmSkyGround::Flag_TablesKept | RmSkyGround::Flag_WriteDims);
    return true;
}

}  // namespace gsys
