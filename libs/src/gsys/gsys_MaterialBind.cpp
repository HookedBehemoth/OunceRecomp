#include "gsys/gsys_MaterialBind.h"

#include <cstring>

#include "agl/agl_BlockBind.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_ModelViews.h"
#include "gsys/gsys_RenderJob.h"
#include "gsys/gsys_SunShadow.h"
#include "nn/g3d/g3d_ShapeObj.h"
#include "nn/g3d/g3d_SkeletonObj.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"

namespace gsys {

namespace {

agl::DrawHolder& HolderOf(const JobContext& ctx) {
    return *reinterpret_cast<agl::DrawHolder*>(ctx.job);
}
void* Marked(void* pCmd) {
    static_cast<u8*>(pCmd)[0x10] = 1;
    return pCmd;
}

// ---- A program as it is drawn: its locations, by kind -----------------------------

struct UniformLocations {
    u32 table = 0;           // +0x00: the same for the same view, material and env locations
    u32 view = 0;            // +0x04
    u32 sceneMaterial = 0;   // +0x08
    u32 env = 0;             // +0x0c
    u32 material = 0;        // +0x10
    u32 object = 0;          // +0x14: the program slot's own block
    u32 skeleton = 0;        // +0x18
    u32 skeletonBefore = 0;  // +0x1c: the previous frame's
    u32 shape = 0;           // +0x20
    u32 shapeBefore = 0;     // +0x24
    u32 set[4] = {};         // +0x28: DrawBlockSet::pUniforms
};
struct StorageLocations {
    u32 table = 0;           // +0x00
    u32 unk04 = 0;
    u32 set[8] = {};         // +0x08: DrawBlockSet::pStorages
    u32 pass[2] = {};        // +0x28
    u32 meshIndices = 0;     // +0x30
};
constexpr s32 kPassTextures = 30;
struct TextureLocations {
    u32 table = 0;                        // +0x00
    u32 mask = 0;                         // +0x04: the pass's textures it reads
    u32 locations[kPassTextures] = {};    // +0x08
    u32 materialA = 0;                    // +0x80
    u32 materialB = 0;                    // +0x84
};
static_assert(NN_OFFSETOF(TextureLocations, materialA) == 0x80);

struct DrawProgram {
    static constexpr u16 Flag_SharedUniforms = 1u << 7;
    static constexpr u16 Flag_SharedStorages = 1u << 8;

    const UniformLocations* pUniforms = nullptr;   // +0x00
    const StorageLocations* pStorages = nullptr;   // +0x08
    const TextureLocations* pTextures = nullptr;   // +0x10
    u64 unk18 = 0;
    const void* pNvnProgram = nullptr;             // +0x20
    u32 stages = 0;                                // +0x28
    u32 unk2c = 0;
    u16 flags = 0;                                 // +0x30
};
static_assert(NN_OFFSETOF(DrawProgram, flags) == 0x30);

/// The locations all programs with a Flag_Shared flag have
struct SharedLocations {
    u32 view = 0;
    u32 sceneMaterial = 0;
    u32 env = 0;
    u32 pass[2] = {};
};

/// The textures of the material that a program reads
struct ProgramTextures {
    struct Entry {
        u32 location = 0;   // +0x00
        u8 reserved04[0x0c] = {};
        u8 index = 0;       // +0x10: the material's sampler
        u8 reserved11[7] = {};
    };
    struct Samplers {
        u8 reserved00[0x90] = {};
        const u64* pIds = nullptr;   // +0x90: the low half a sampler's id
    };

    const Samplers* pSamplers = nullptr;   // +0x000
    Entry entries[32];                     // +0x008
    u8 count = 0;                          // +0x308
};
static_assert(NN_OFFSETOF(ProgramTextures, count) == 0x308);

/// What a cache of an entry holds: the blocks and textures of one copy, recorded ahead
namespace CacheFlag {
constexpr u8 Valid = 1u << 0;
constexpr u8 HasCommands = 1u << 1;
}  // namespace CacheFlag

namespace ContextBits {
constexpr u32 BlendClass = 1u << 0;
constexpr u32 DefaultDepthWrite = 1u << 1;
constexpr u32 EntryCaches = 1u << 3;
constexpr u32 RecordedInputs = 1u << 4;
constexpr u32 TextureHandles = 1u << 7;
constexpr u32 NoCull = 1u << 9;
constexpr u32 SharedUniforms = 1u << 12;
constexpr u32 SharedStorages = 1u << 13;
constexpr u32 NoPassTextures = 1u << 15;
}  // namespace ContextBits

namespace Word {
constexpr u64 ReverseDepth = 1u << 6;
constexpr u64 OwnBlend = 1u << 16;
constexpr u64 NoStateWrites = 1u << 17;
}  // namespace Word

constexpr u32 kCullBoth = 3;
constexpr u8 kOverriddenTextures = 1u << 2;   // JobPass::queueFlags
constexpr u32 kShapeBlockSize = 0x100;
constexpr s32 kSystemTexture = 0x16;

u64 GetBufferAddress(const nn::gfx::Buffer& buffer) {
    return nn::gfx::Buffer::GetAddress(buffer.GetHandle());
}
u32 GetCopy(const ModelUnit& unit) { return unit.ring & 3u; }
/// The copy that the previous frame wrote
s32 GetCopyBefore(const ModelUnit& unit, u32 copy) {
    const u32 count = (unit.ring >> 2) & 3u;
    return static_cast<s32>(copy != 0 ? copy : count) - 1;
}
const ModelUnit& GetModel(const SetupShapeItem& item) {
    return *reinterpret_cast<const ModelUnit*>(item.pModel);
}
// ---- The material's state ---------------------------------------------------------

u8 ReverseDepthFunc(u8 func) {
    switch (static_cast<nn::gfx::DepthFunc>(func)) {
        case nn::gfx::DepthFunc::Less:
            return static_cast<u8>(nn::gfx::DepthFunc::Greater);
        case nn::gfx::DepthFunc::Lequal:
            return static_cast<u8>(nn::gfx::DepthFunc::Gequal);
        case nn::gfx::DepthFunc::Greater:
            return static_cast<u8>(nn::gfx::DepthFunc::Less);
        case nn::gfx::DepthFunc::Gequal:
            return static_cast<u8>(nn::gfx::DepthFunc::Lequal);
        default:
            return func;
    }
}

/// Sets a value; true when it was another one
template <typename T>
bool Change(T& target, T value) {
    if (target == value) return false;
    target = value;
    return true;
}

bool SetMaterialBlend(JobContext& ctx, const MaterialResource& material) {
    bool changed = false;
    u32 targets = 0;
    if (material.blends != 0) {
        targets = ctx.unk61;
        f32 bound[4];
        f32 wanted[4];
        std::memcpy(bound, ctx.blendColor, sizeof(bound));
        std::memcpy(wanted, material.blendColor, sizeof(wanted));
        for (s32 i = 0; i < 4; ++i) {
            if (bound[i] != wanted[i]) changed = true;
        }
        if (changed) std::memcpy(ctx.blendColor, material.blendColor, sizeof(ctx.blendColor));
        if ((ctx.passWord & Word::OwnBlend) == 0) {
            if (std::memcmp(ctx.blend, material.blend, sizeof(ctx.blend)) != 0) {
                std::memcpy(ctx.blend, material.blend, sizeof(ctx.blend));
                changed = true;
            }
        }
    }
    return Change(ctx.blendTargets, targets) || changed;
}

bool SetMaterialDepth(JobContext& ctx, const MaterialResource& material) {
    const bool reverse = (ctx.passWord & Word::ReverseDepth) != 0;
    bool changed = false;
    if ((material.stateMode & MaterialStateMode::Mask) == MaterialStateMode::Translucent) {
        if (ctx.depthTest != 1 || (ctx.depthWrite & 1u) != 0) {
            ctx.depthTest = 1;
            ctx.depthWrite = 0;
            changed = true;
        }
        const nn::gfx::DepthFunc func = reverse ? nn::gfx::DepthFunc::Gequal : nn::gfx::DepthFunc::Lequal;
        return Change(ctx.depthFunc, static_cast<u8>(func)) || changed;
    }
    changed = Change(ctx.depthTest, material.depthTest);
    changed = Change(ctx.depthWrite, material.depthWrite) || changed;
    const u8 func = reverse ? ReverseDepthFunc(material.depthFunc) : material.depthFunc;
    return Change(ctx.depthFunc, func) || changed;
}

/// The item's polygon state and the material's blend and depth state, where they differ from the bound ones
void BindMaterialState(JobContext& ctx, const SetupShapeItem& item) {
    bool changed = false;
    if (Change(ctx.groupBits, item.stateFlags)) {
        u32 bits = item.stateFlags;
        if ((ctx.flags & ContextBits::NoCull) != 0) bits |= kCullBoth;
        changed = SetGroupBits(ctx, bits | ctx.unk3a);
    }
    if ((ctx.flags & ContextBits::BlendClass) != 0) {
        const MaterialResource& material = *item.pMaterialResource;
        if (Change(ctx.materialState, material.stateId)) {
            const u8 mode = material.stateMode & MaterialStateMode::Mask;
            if (mode == MaterialStateMode::Translucent || mode == MaterialStateMode::Custom) {
                changed = SetMaterialBlend(ctx, material) || changed;
                if ((ctx.flags & ContextBits::DefaultDepthWrite) != 0) changed = SetMaterialDepth(ctx, material) || changed;
            }
        }
    }
    if (changed && (ctx.passWord & Word::NoStateWrites) == 0) WriteDrawState(ctx);
}

// ---- The program, and the pass's blocks and textures --------------------------------

void BindMaterialBlock(void* pCmd, const ModelUnit& unit, u16 index, u32 location, u32 copy) {
    const Material& material = *unit.GetMaterial(index);
    if (material.blockSize == 0) return;
    const auto* pBuffers = static_cast<const nn::gfx::Buffer*>(material.pBuffers);
    agl::BindUniformRange(pCmd, location, GetBufferAddress(pBuffers[copy]), static_cast<u32>(material.blockSize));
}

/// Returns whether the program's table of uniform locations is another one than the last program's
bool BindPassUniforms(JobContext& ctx, const DrawProgram& program) {
    const bool shared = (program.flags & DrawProgram::Flag_SharedUniforms) != 0;
    if (shared && (ctx.flags & ContextBits::SharedUniforms) != 0) return false;

    const bool changed = Change(ctx.uniformTable, program.pUniforms->table);
    const auto& sharedLocations = *static_cast<const SharedLocations*>(engine::GetAddresses().pSharedLocations);
    u32 view = program.pUniforms->view;
    u32 sceneMaterial = program.pUniforms->sceneMaterial;
    u32 env = program.pUniforms->env;
    if (shared) {
        ctx.flags |= ContextBits::SharedUniforms;
        view = sharedLocations.view;
        sceneMaterial = sharedLocations.sceneMaterial;
        env = sharedLocations.env;
    } else {
        ctx.flags &= ~ContextBits::SharedUniforms;
    }
    if (!changed) return false;

    void* pCmd = HolderOf(ctx).pCommands;
    if (Change(ctx.viewLocation, view)) {
        agl::BindBlock(pCmd, *reinterpret_cast<const agl::UniformBlock*>(ctx.pViewBlock), view, 0);
    }
    if (Change(ctx.materialLocation, sceneMaterial)) {
        const ModelUnit* pUnit = ctx.pPass->pSceneMaterialUnit;
        // (a unit without materials has none to bind)
        if (pUnit != nullptr && pUnit->GetMaterial(0) != nullptr) {
            BindMaterialBlock(pCmd, *pUnit, 0, sceneMaterial, GetCopy(*pUnit));
        }
    }
    if (Change(ctx.envLocation, env)) ctx.boundEnv = 0xff;
    return true;
}

void BindPassStorages(JobContext& ctx, const DrawProgram& program, bool uniformsChanged) {
    const bool shared = (program.flags & DrawProgram::Flag_SharedStorages) != 0;
    bool tableChanged = false;
    if (!shared || (ctx.flags & ContextBits::SharedStorages) == 0) {
        const auto& sharedLocations = *static_cast<const SharedLocations*>(engine::GetAddresses().pSharedLocations);
        const u32* pLocations = program.pStorages->pass;
        if (shared) {
            ctx.flags |= ContextBits::SharedStorages;
            pLocations = sharedLocations.pass;
        } else {
            ctx.flags &= ~ContextBits::SharedStorages;
        }
        if (Change(ctx.storageTable, program.pStorages->table)) {
            void* pCmd = HolderOf(ctx).pCommands;
            const agl::UniformBlock* const pBlocks[2] = {ctx.pPass->pBlock538, ctx.pPass->pBlock540};
            for (s32 i = 0; i < 2; ++i) {
                if (Change(ctx.passLocations[i], pLocations[i])) agl::BindBlock(pCmd, *pBlocks[i], pLocations[i], 0);
            }
            tableChanged = true;
        }
    }
    if (tableChanged || uniformsChanged) ctx.boundPassBlocks = 0;
}

/// A sampler of the pass, brought up to date when something changed
void BindSampler(void* pCmd, u32 location, const void* pSampler) {
    auto& sampler = *static_cast<agl::TextureSamplerData*>(const_cast<void*>(pSampler));
    sampler.Refresh();
    agl::BindTextureIds(pCmd, location, sampler.textureId, static_cast<u16>(sampler.samplerId));
}

void BindPassTextures(JobContext& ctx, const DrawProgram& program) {
    if ((ctx.flags & ContextBits::NoPassTextures) != 0) return;
    const TextureLocations& textures = *program.pTextures;
    if (!Change(ctx.textureTable, textures.table)) return;

    void* pCmd = HolderOf(ctx).pCommands;
    for (s32 i = 0; i < kPassTextures; ++i) {
        const u32 location = textures.locations[i];
        if (((textures.mask >> i) & 1u) == 0 || location == agl::LocationWord::kNone) continue;
        if ((ctx.flags & ContextBits::TextureHandles) == 0) {
            BindSampler(pCmd, location, ctx.ppPassTextures[i]);
            continue;
        }
        const u64* pHandle = reinterpret_cast<const u64*>(ctx.tableItem) + ctx.pPass->textureHandles[i].handle;
        nn::gfx::CommandBuffer cmd(Marked(pCmd));
        agl::ForEachLocationStage(location, [&](agl::ShaderStage stage, s32 slot) {
            cmd.BindTexturesDeferred(static_cast<u32>(stage), slot, 1, pHandle);
        });
    }
}

void BindProgram(JobContext& ctx, const DrawProgram& program) {
    if (ctx.pBoundProgram == &program) return;
    nn::gfx::CommandBuffer(HolderOf(ctx).nvnCommands).GetBackend()->BindProgram(
        HolderOf(ctx).nvnCommands, program.pNvnProgram, program.stages);
    ctx.vertexState = 0;
    ctx.pBoundProgram = &program;
    const bool uniformsChanged = BindPassUniforms(ctx, program);
    BindPassStorages(ctx, program, uniformsChanged);
    BindPassTextures(ctx, program);
}

// ---- The sets of blocks -------------------------------------------------------------

/// Binds the set's blocks the program reads; a bit per bound block (DrawBlockSet::mask's)
u32 BindBlockSet(const DrawBlockSet& set, void* pCmd, const DrawProgram& program, s32 copy) {
    u32 bound = 0;
    const auto bind = [&](const agl::UniformBlock* pBlock, u32 location, s32 bit) {
        if (location == agl::LocationWord::kNone || pBlock == nullptr) return;
        agl::BindBlockAt(pCmd, *pBlock, location, agl::GetBlockCopyAddress(*pBlock, copy), pBlock->GetSize());
        bound |= 1u << bit;
    };
    if ((set.mask & DrawBlockSet::Uniforms) != 0) {
        for (s32 i = 0; i < 4; ++i) bind(set.pUniforms[i], program.pUniforms->set[i], i);
    }
    if ((set.mask & DrawBlockSet::Storages) != 0) {
        for (s32 i = 0; i < 8; ++i) bind(set.pStorages[i], program.pStorages->set[i], 4 + i);
    }
    return bound;
}

const DrawBlockSet& GetViewBlocks(const ModelUnit& unit, u32 view) {
    return *reinterpret_cast<const DrawBlockSet*>(unit.pLodBlocks[view].reserved90);
}

/// The pass's own blocks, where the item has none in their place
void BindPassBlocks(JobContext& ctx, const SetupShapeItem& item) {
    if (ctx.passBlockMask == 0) return;
    u32 wanted = ctx.passBlockMask & ~static_cast<u32>(item.viewParamMask);
    if ((wanted & ~static_cast<u32>(ctx.boundPassBlocks)) != 0) {
        wanted = BindBlockSet(ctx.pPass->blocks, HolderOf(ctx).pCommands,
                              *static_cast<const DrawProgram*>(ctx.pBoundProgram), agl::CurrentCopy);
    }
    ctx.boundPassBlocks = static_cast<u16>(wanted);
}

/// The item's env block, written by the first draw that binds it
void BindEnv(JobContext& ctx, const SetupShapeItem& item) {
    const JobPass& pass = *ctx.pPass;
    if (pass.pEnvBlocks == nullptr || item.textureListIndex == ctx.boundEnv) return;
    if (ctx.envLocation == agl::LocationWord::kNone) return;
    const u32 index = item.textureListIndex < pass.envCount ? item.textureListIndex : 0;
    JobEnvBlock& env = pass.pEnvs[item.textureListIndex == 0xff ? 0 : index];
    if (__atomic_fetch_or(&env.written, 1u, __ATOMIC_RELAXED) == 0) {
        const_cast<RmViewRecord&>(reinterpret_cast<const RmViewRecord&>(pass)).WriteEnvBlock(static_cast<s8>(item.textureListIndex));
    }
    agl::BindBlock(HolderOf(ctx).pCommands, env.block, ctx.envLocation, 0);
    ctx.boundEnv = item.textureListIndex;
}

// ---- The shape's inputs, textures and blocks ------------------------------------------

/// A shape's vertex input: the states and the buffers
struct VertexInput {
    struct Buffer {
        const nn::gfx::Buffer* pBuffer = nullptr;   // +0x00
        s32 stride = 0;                             // +0x08
        u32 size = 0;                               // +0x0c
        u8 bufferIndex = 0;                         // +0x10: among the shape's vertex buffers
        u8 reserved11[7] = {};
    };
    struct State {
        u32 unk00 = 0;
        s32 streamCount = 0;                        // +0x04
        s32 attributeCount = 0;                     // +0x08
        u32 unk0c = 0;
        const void* pStreams = nullptr;             // +0x10
        const void* pAttributes = nullptr;          // +0x18
    };

    Buffer buffers[16];          // +0x000
    State state;                 // +0x180
    u8 reserved1a0[0x80] = {};
    u8 bufferCount = 0;          // +0x220
    u8 reserved221[4] = {};
    u8 isSet = 0;                // +0x225
};
static_assert(NN_OFFSETOF(VertexInput, state) == 0x180);
static_assert(NN_OFFSETOF(VertexInput, bufferCount) == 0x220);
static_assert(NN_OFFSETOF(VertexInput, isSet) == 0x225);

/// The block that a program slot brings itself
struct SlotObject {
    struct BlockRow {
        u8 reserved00[0x1a] = {};
        u16 size = 0;             // +0x1a
        u8 reserved1c[4] = {};
    };
    struct Resource {
        u8 reserved00[0x58] = {};
        const BlockRow* pRowsA = nullptr;   // +0x58
        u8 reserved60[0x10] = {};
        const BlockRow* pRowsB = nullptr;   // +0x70
        u8 reserved78[0x7b] = {};
        s8 rowA = -1;                       // +0xf3
        u8 reservedf4[4] = {};
        s8 rowB = -1;                       // +0xf8
    };
    static_assert(NN_OFFSETOF(Resource, rowB) == 0xf8);

    const Resource* pResource = nullptr;    // +0x00
    u8 hasBlock = 0;                        // +0x08
    u8 reserved09[0x37] = {};
    const nn::gfx::Buffer* pBuffer = nullptr;   // +0x40

    u32 GetBlockSize() const {
        const Resource& res = *pResource;
        if (res.rowA >= 0) return res.pRowsA[res.rowA].size;
        return res.rowB >= 0 ? res.pRowsB[res.rowB].size : 0;
    }
};

/// The system's default object block
struct ManagerBlocks {
    u8 reserved000[0x998] = {};
    const agl::UniformBlock* pDefaultObject = nullptr;   // +0x998
};

/// (a shape's file: the index buffer of its mesh with meshlets)
struct MeshletSource {
    struct Mesh {
        u8 reserved00[8] = {};
        const nn::gfx::Buffer* pIndexBuffer = nullptr;    // +0x08
        const u32* pIndexBufferSize = nullptr;            // +0x10
        u8 reserved18[0x20] = {};
    };
    u8 reserved00[0x18] = {};
    const Mesh* pMeshes = nullptr;   // +0x18
    u8 reserved20[0x30] = {};
    u16 shapeIndex = 0;              // +0x50
    u8 reserved52[9] = {};
    u8 meshletMesh = 0;              // +0x5b
};
static_assert(NN_OFFSETOF(MeshletSource, shapeIndex) == 0x50);
static_assert(NN_OFFSETOF(MeshletSource, meshletMesh) == 0x5b);

const VertexInput& GetVertexInput(const ShapeResource& shape, s32 slot) {
    return *static_cast<const VertexInput*>(shape.ppVertexInputs[shape.slots[slot].vertexInput]);
}

void BindVertexBuffer(void* pCmd, s32 index, const nn::gfx::Buffer& buffer, u32 size) {
    nn::gfx::CommandBuffer(pCmd).SetVertexBuffer(index, nn::gfx::GpuAddress(GetBufferAddress(buffer)), 0, size);
}

/// The vertex input of a shape's program slot, the slot's own block and the meshlet indices
void BindShapeInputs(const ShapeResource& shape, void* pCmd, s32 slot) {
    const ShapeProgramSlot& programSlot = shape.slots[slot];
    if (programSlot.pProgramObject == nullptr) return;
    const auto& program = *static_cast<const DrawProgram*>(programSlot.pProgramObject);
    BindVertexInput(shape, pCmd, slot);

    const u32 object = program.pUniforms->object;
    if (object != agl::LocationWord::kNone) {
        const auto* pObject = reinterpret_cast<const SlotObject*>(programSlot.unk00);
        if (pObject != nullptr && pObject->hasBlock == 1) {
            agl::BindUniformRange(pCmd, object, GetBufferAddress(*pObject->pBuffer), pObject->GetBlockSize());
        } else {
            const auto* pManager = *static_cast<const ManagerBlocks* const*>(engine::GetAddresses().pRenderManager);
            agl::BindBlock(pCmd, *pManager->pDefaultObject, object, 0);
        }
    }

    const u8 meshKind = reinterpret_cast<const agl::ShapeResource&>(shape).meshKind;
    if (meshKind >= 1 && meshKind <= 3 && program.pStorages->meshIndices != agl::LocationWord::kNone) {
        const auto& file = *reinterpret_cast<const MeshletSource*>(shape.pFile);
        const MeshletSource::Mesh& mesh = file.pMeshes[file.meshletMesh];
        agl::BindStorageRange(pCmd, program.pStorages->meshIndices, GetBufferAddress(*mesh.pIndexBuffer), *mesh.pIndexBufferSize);
    }
}

/// The system's textures (from their table)
struct SystemTextures {
    struct Texture {
        u8 reserved00[8] = {};
        u8 reserved08[0x90] = {};
        s32 viewId = -1;             // +0x98
    };
    u8 reserved000[0x108] = {};
    const Texture* pTextures[0x17] = {};   // +0x108
};
static_assert(NN_OFFSETOF(SystemTextures::Texture, viewId) == 0x98);

void BindMaterialTextures(const SetupShapeItem& item, void* pCmd, const ProgramTextures& textures, bool overridden) {
    const Material& material = *GetModel(item).GetMaterial(item.materialIndex);
    for (s32 i = 0; i < textures.count; ++i) {
        const ProgramTextures::Entry& entry = textures.entries[i];
        const u16 samplerId = static_cast<u16>(textures.pSamplers->pIds[entry.index]);
        if (overridden) {
            const auto* pSystem = *static_cast<const SystemTextures* const*>(engine::GetAddresses().pSystemTextures);
            agl::BindTextureIds(pCmd, entry.location, pSystem->pTextures[kSystemTexture]->viewId, samplerId);
            continue;
        }
        const MaterialTextureEntry* pTexture = material.ppTextures[entry.index];
        if (pTexture == nullptr || pTexture->pView == nullptr) continue;
        agl::BindTextureIds(pCmd, entry.location, pTexture->pView->id, samplerId);
    }
}

/// The item's textures and blocks, of the model's first view
void BindItemResources(const SetupShapeItem& item, agl::DrawHolder& holder, const DrawProgram* pProgram,
                       const ProgramTextures* pTextures, u32 view, u32 copy, bool overridden) {
    if (pProgram == nullptr) return;
    void* pCmd = holder.pCommands;
    const ModelUnit& unit = GetModel(item);
    const UniformLocations& locations = *pProgram->pUniforms;

    const MaterialTextures& scene = *unit.GetMaterial(item.materialIndex)->pTextures;
    if (scene.pTextureA != nullptr && pProgram->pTextures->materialA != agl::LocationWord::kNone) {
        BindSampler(pCmd, pProgram->pTextures->materialA, scene.pTextureA);
    }
    if (scene.pTextureB != nullptr && pProgram->pTextures->materialB != agl::LocationWord::kNone) {
        BindSampler(pCmd, pProgram->pTextures->materialB, scene.pTextureB);
    }
    if (pTextures != nullptr) BindMaterialTextures(item, pCmd, *pTextures, overridden);

    BindMaterialBlock(pCmd, unit, item.materialIndex, locations.material, copy);
    BindBlockSet(GetViewBlocks(unit, 0), pCmd, *pProgram, static_cast<s32>(copy));

    const s32 before = GetCopyBefore(unit, copy);
    const nn::g3d::SkeletonObj& skeleton = *unit.pSkeleton;
    const u32 skeletonSize = static_cast<u32>(skeleton.GetMtxBlockSize());
    if (skeleton.GetMtxBlockSize() != 0) {
        agl::BindUniformRange(pCmd, locations.skeleton, GetBufferAddress(*skeleton.GetMtxBlock(static_cast<s32>(copy))),
                              skeletonSize);
        agl::BindUniformRange(pCmd, locations.skeletonBefore, GetBufferAddress(*skeleton.GetMtxBlock(before)),
                              skeletonSize);
    }

    const nn::g3d::ShapeObj& shape = unit.pShapeEntries[item.shapeIndex];
    agl::BindUniformRange(pCmd, locations.shape, GetBufferAddress(*shape.GetShapeBlockSlot(static_cast<s32>(copy))),
                          kShapeBlockSize);
    if ((item.pathFlags & ItemPathFlag::Record1b) != 0) {
        agl::BindUniformRange(pCmd, locations.shapeBefore, GetBufferAddress(*shape.GetShapeBlockSlot(before)), kShapeBlockSize);
    }
    for (const ShapeLink* pLink = item.pShape->pLinks; pLink != nullptr; pLink = pLink->pNext) {
        const u16 index = reinterpret_cast<const MeshletSource*>(pLink->pTarget)->shapeIndex;
        const nn::g3d::ShapeObj& linked = unit.pShapeEntries[index];
        DrawShapeLod(*reinterpret_cast<const agl::ShapeResource*>(item.pShape), holder.pCommands, 0, 1);
        BindShapeBlock(pCmd, linked, locations.shape, view, static_cast<s32>(copy));
        BindShapeBlock(pCmd, linked, locations.shapeBefore, view, before);
    }
}

/// The shape's own blocks of a view after the first
void BindViewShapeBlocks(const SetupShapeItem& item, void* pCmd, const DrawProgram& program, u32 view, u32 copy) {
    const ModelUnit& unit = GetModel(item);
    const nn::g3d::ShapeObj& shape = unit.pShapeEntries[item.shapeIndex];
    BindShapeBlock(pCmd, shape, program.pUniforms->shape, view, static_cast<s32>(copy));
    if ((item.pathFlags & ItemPathFlag::Record1b) != 0) {
        BindShapeBlock(pCmd, shape, program.pUniforms->shapeBefore, view, GetCopyBefore(unit, copy));
    }
}

}  // namespace

void BindItemBlocks(const SetupShapeItem& item, agl::DrawHolder& holder, const void* pProgramObject, u32 view) {
    BindItemResources(item, holder, static_cast<const DrawProgram*>(pProgramObject), nullptr, view, GetCopy(GetModel(item)), false);
}

void BindItemTextures(const SetupShapeItem& item, agl::DrawHolder& holder, s32 slot) {
    BindMaterialTextures(item, holder.pCommands, *static_cast<const ProgramTextures*>(item.pShape->slots[slot].pTextures), false);
}

void BindVertexInput(const ShapeResource& shape, void* pCmd, s32 slot) {
    const VertexInput& input = GetVertexInput(shape, slot);
    if (input.isSet == 0) return;
    nn::gfx::CommandBuffer cmd(pCmd);
    cmd.GetBackend()->BindVertexAttribState(pCmd, input.state.attributeCount, input.state.pAttributes);
    cmd.GetBackend()->BindVertexStreamState(pCmd, input.state.streamCount, input.state.pStreams);
    for (s32 i = 0; i < input.bufferCount; ++i) {
        BindVertexBuffer(pCmd, i, *input.buffers[i].pBuffer, input.buffers[i].size);
    }
}

void BindShapeBlock(void* pCmd, const nn::g3d::ShapeObj& shape, u32 location, u32 view, s32 copy) {
    const s32 index = copy + (shape.IsPerView() ? static_cast<s32>(view) * shape.GetViewStride() : 0);
    agl::BindUniformRange(pCmd, location, GetBufferAddress(*shape.GetShapeBlockSlot(index)), kShapeBlockSize);
}

s32 GetProgramSlot(const JobContext& ctx, const SetupShapeItem& item) {
    if (ctx.slotOverride != 0xff) return static_cast<s8>(ctx.slotOverride);
    return static_cast<s8>(item.passSlots[ctx.passByte]);
}

bool BindMaterial(JobContext& ctx, const SetupShapeItem& item) {
    const s32 slot = GetProgramSlot(ctx, item);
    const s8 entryIndex = item.slotEntries[slot];
    const ShapeBindingEntry& entry = entryIndex == SetupShapeItem::NoEntry
                                         ? *static_cast<const ShapeBindingEntry*>(engine::GetAddresses().pNoBindingEntry)
                                         : item.GetEntry(entryIndex);
    if (entry.pProgram == nullptr) return false;

    engine::CheckShape(item.pShape->pName);
    BindMaterialState(ctx, item);
    BindProgram(ctx, *static_cast<const DrawProgram*>(entry.pProgramObject));
    BindPassBlocks(ctx, item);
    BindEnv(ctx, item);

    agl::DrawHolder& holder = HolderOf(ctx);
    void* pCmd = holder.pCommands;
    const ModelUnit& unit = GetModel(item);
    const u32 copy = GetCopy(unit);
    const auto& program = *static_cast<const DrawProgram*>(ctx.pBoundProgram);
    const ShapeBindingCache& cache = const_cast<ShapeBindingEntry&>(entry).GetCaches()[copy];
    if ((ctx.flags & ContextBits::EntryCaches) != 0 && (cache.unk08 & CacheFlag::Valid) != 0) {
        if ((cache.unk08 & CacheFlag::HasCommands) != 0) nn::gfx::CommandBuffer(Marked(pCmd)).CallCommands(1, &cache.unk00);
        if (ctx.viewSlot != 0 && (item.pathFlags & ItemPathFlag::EntryBit2) != 0) {
            BindViewShapeBlocks(item, pCmd, program, ctx.viewSlot, copy);
        }
    } else {
        const ShapeProgramSlot& programSlot = item.pShape->slots[slot];
        if ((ctx.flags & ContextBits::RecordedInputs) != 0 && programSlot.pState != nullptr &&
            (item.bindingFlags & ItemBindingFlag::Variation) != 0) {
            if ((programSlot.pState->flags & ShapeProgramState::Recorded) != 0) {
                nn::gfx::CommandBuffer(Marked(pCmd)).CallCommands(1, &programSlot.pState->commands);
            }
        } else {
            BindShapeInputs(*item.pShape, pCmd, slot);
        }
        BindItemResources(item, holder, static_cast<const DrawProgram*>(entry.pProgramObject), static_cast<const ProgramTextures*>(programSlot.pTextures), ctx.viewSlot, copy,
                          (ctx.pPass->queueFlags & kOverriddenTextures) != 0);
    }
    if (ctx.viewSlot != 0 && item.viewParamMaskAny != 0) {
        BindBlockSet(GetViewBlocks(unit, ctx.viewSlot), pCmd, program, static_cast<s32>(copy));
    }
    return true;
}

// ---- The index stream ------------------------------------------------------------------

namespace {

/// A view of the query: the block of its index stream (the draw's arguments first) and where a LOD's indices begin
struct IndexStreamView {
    const agl::UniformBlock* pBlock = nullptr;   // +0x00
    u64 offset = 0;                              // +0x08
    u64 lodSize = 0;                             // +0x10
    u64 unk18 = 0;
};
static_assert(sizeof(IndexStreamView) == sizeof(ShapeOcclusionQueryView));
constexpr u32 kIndirectArgumentBytes = 0x14;

const IndexStreamView& GetStreamView(const ShapeOcclusionQuery& query, u32 view) {
    const u32 count = static_cast<u32>(query.views.size());
    return reinterpret_cast<const IndexStreamView*>(query.views.data())[view < count ? view : 0];
}

}  // namespace

bool BindIndexStream(const ShapeOcclusionQuery& query, void* pNvnCommands, u32 view, s32 lod) {
    if (query.indexStreamLocation == agl::LocationWord::kNone) return false;
    const IndexStreamView& stream = GetStreamView(query, view);
    if (stream.pBlock == nullptr) return false;
    const u32 offset = static_cast<u32>(stream.offset) + static_cast<u32>(stream.lodSize) * static_cast<u32>(lod);
    agl::BindBlockAt(pNvnCommands, *stream.pBlock, query.indexStreamLocation, stream.pBlock->GetBaseAddress() + offset,
                     stream.lodSize);
    return true;
}

void DrawIndexStreamLod(const ShapeOcclusionQuery& query, void* pNvnCommands, u32 view, s32 lod) {
    const IndexStreamView& stream = GetStreamView(query, view);
    const u64 arguments = stream.pBlock->GetBaseAddress() + stream.offset + stream.lodSize * static_cast<u64>(static_cast<s64>(lod));
    nn::gfx::CommandBuffer(pNvnCommands).DrawElementsIndirect(
        static_cast<u32>(nn::gfx::DrawPrimitive::Triangles), static_cast<u32>(query.indexFormat),
        arguments + kIndirectArgumentBytes, arguments);
}

void DrawIndexStream(const ShapeOcclusionQuery& query, void* pNvnCommands, u32 view) {
    if (GetStreamView(query, view).pBlock == nullptr) return;
    nn::gfx::CommandBuffer cmd(pNvnCommands);
    cmd.SetPrimitiveRestart(query.restartIndex != 0, query.restartIndex);
    DrawIndexStreamLod(query, pNvnCommands, view, 0);
    cmd.SetPrimitiveRestart(false, 0);
}

void BindBlendShapeBuffers(const SetupShapeItem& item, JobContext& ctx) {
    const ModelUnit& unit = GetModel(item);
    const nn::g3d::ShapeObj& shape = unit.pShapeEntries[item.shapeIndex];
    constexpr u32 kBlended = 6;
    if ((shape.GetFlags() & kBlended) != kBlended) return;
    const VertexInput& input = GetVertexInput(*item.pShape, GetProgramSlot(ctx, item));
    for (s32 i = 0; i < input.bufferCount; ++i) {
        const VertexInput::Buffer& buffer = input.buffers[i];
        const nn::gfx::Buffer* pBlended = shape.GetBlendShapeBuffer(buffer.bufferIndex, static_cast<s32>(GetCopy(unit)));
        if (pBlended != nullptr) BindVertexBuffer(HolderOf(ctx).pCommands, i, *pBlended, buffer.size);
    }
    ctx.vertexState = 0;
}

}  // namespace gsys
