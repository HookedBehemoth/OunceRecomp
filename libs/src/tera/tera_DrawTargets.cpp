#include "tera/tera_DrawTargets.h"

#include "agl/agl_CompressedCopy.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureDraw.h"
#include "engine/engine_System.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "nn/gfx/gfx_Enum.h"
#include "tera/tera_GroundDraw.h"
#include "tera/tera_ProgramConstant.h"

// the image's (0, 0, 0, 0) and (1, 1, 1, 1): the game passes their addresses, as these do
extern "C" const nn::util::Float4 hr_pTeraBakeZeros;
extern "C" const nn::util::Float4 hr_pTeraBakeOnes;

namespace tera {

void DrawResources::DrawBake(agl::DrawHolder& holder) const {
    constexpr u32 kTargetsBegun = 1;
    const agl::ShaderProgram& program = *bake;
    const nn::util::Float4 ones = {1.0f, 1.0f, 0.0f, 0.0f};
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags = 0;
    state.cullMode = 0;
    state.colorMask = ~0u;
    agl::record::Apply(state, holder);
    agl::record::BindProgram(program, holder);
    agl::record::SetConstantVec4(program, holder, DrawTextureConstant::PosMtx, ones);
    agl::record::SetConstantVec4(program, holder, DrawTextureConstant::TexMtx, ones);
    agl::record::BindTexture(program, holder, 0,
                             *agl::s_pPrimitiveTextures->Get(agl::PrimitiveTexture::Black2D));
    const agl::VertexArray& quad = agl::record::GetShapeVertexArrays().screenQuad;
    agl::record::BindVertexStates(quad, holder);
    agl::record::BindVertexBuffers(quad, holder);
    const agl::IndexStream& mesh = agl::record::GetShapeMeshes().screenQuad;

    // the first target: zero for layer 0, one for layer 1
    const nn::util::Float4* const colors[2] = {&hr_pTeraBakeZeros, &hr_pTeraBakeOnes};
    for (u32 layer = 0; layer < 2; ++layer) {
        System::GetInstance().SetTarget(holder, &bake_target_a, 0, layer, 0, kTargetsBegun);
        agl::record::SetConstantVec4(program, holder, DrawTextureConstant::ColorOffset, *colors[layer]);
        agl::record::DrawIndices(mesh, holder, mesh.primitive, 1);
        System::GetInstance().EndTargets(holder);
    }
    // the second: the offset, in the same slot (the program resolved first, its location read where it is kept)
    for (u32 layer = 0; layer < 2; ++layer) {
        System::GetInstance().SetTarget(holder, &bake_target_b, 0, layer, 0, kTargetsBegun);
        const nn::util::Float4 offset = {0.5f, 0.5f, 0.0f, 0.0f};
        constexpr u32 kColorOffset = static_cast<u32>(DrawTextureConstant::ColorOffset);
        agl::record::ResolveProgram(program.state.lock, program);
        const u32& location = program.pConstantOffsets[program.constantCount > kColorOffset ? kColorOffset : 0u].location;
        if (location != agl::LocationWord::kNone) agl::record::SetConstantWords(location, holder, 4, &offset);
        agl::record::DrawIndices(mesh, holder, mesh.primitive, 1);
        System::GetInstance().EndTargets(holder);
    }
}

void System::EndTargets(agl::DrawHolder& holder) {
    const u32 worker = engine::WorkerIndex();
    TargetSet& set = target_sets[worker < target_set_count ? worker : 0];
    agl::record::PopTarget(holder);
    // (one barrier for each slot set)
    for (const TargetSet::ColorSlot& slot : set.colors) {
        if (slot.texture != nullptr) agl::record::Barrier(set.buffer, holder, {nn::gfx::BarrierBit_OrderFragments});
    }
    for (TargetSet::ColorSlot& slot : set.colors) {
        if (slot.stand_in != nullptr) {
            agl::TextureCopyRange range;
            range.toLayer = static_cast<s32>(slot.layer);
            range.toLevel = static_cast<s32>(slot.level);
            agl::record::CompressTexture(holder, *slot.stand_in, *slot.texture, range);
            agl::record::FreeTexture(slot.stand_in);
        }
        slot.texture = nullptr;
        slot.layer = 0;
        slot.level = 0;
    }
    set.used = 0;
    set.depth.texture = nullptr;
    // (its pool serial stays)
    set.depth.zcull_memory.offset = 0;
    set.depth.zcull_memory.pPool = nullptr;
    set.depth.zcull_memory.pBlock = nullptr;
    set.depth.level = 0;
}

}  // namespace tera
