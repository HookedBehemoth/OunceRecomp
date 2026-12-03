#include <algorithm>
#include <bit>

#include "agl/agl_BlockBind.h"
#include "agl/agl_DrawRecord.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_RenderJob.h"
#include "tera/tera_GroundDraw.h"

namespace tera {

// The baked ambient occlusion, the baked light and the custom textures
u8 g_ExtraDescriptorIds[3] = {0x8a, 0x92, 0x9a};

namespace {

constexpr u32 kTextureSlots = 32;
constexpr s32 kNoSlot = -1;
constexpr u8 kGroundDescriptor = 0;
constexpr u8 kExtra0Descriptor = 8;
constexpr u8 kExtra1Descriptor = 1;
constexpr u32 kTerrainFlags = 0xc;
constexpr u32 kTerrainOverrideMode = 0xfe;
constexpr u8 kDepthLess = 3;

const Descriptor* FindDescriptor(const Scene& scene, u8 id) {
    for (s32 i = 0; i < scene.descriptors.size(); i++) {
        if (scene.descriptors[i]->id == id) return scene.descriptors[i];
    }
    return Descriptor::Default();
}

/// The textures bound for one shape: what each of the program's texture slots holds.
class ShapeTextures {
public:
    ShapeTextures(const ShapeProgram& program, const ShapeMaterial& material, agl::DrawHolder& holder)
        : m_Program(program), m_Material(material), m_Holder(holder) {
        std::fill(m_Samplers, m_Samplers + kTextureSlots, kNoSlot);
        for (s32 i = 0; i < program.sampler_count; i++) m_Samplers[program.samplers[i].texture_slot] = i;
    }

    /// The slot, or none when the program does not sample it
    s32 FindSlot(s32 slot) const { return slot != kNoSlot && m_Samplers[slot] != kNoSlot ? slot : kNoSlot; }

    void Bind(s32 slot, const agl::TexData& texture) {
        if (slot == kNoSlot) return;
        m_Textures[slot] = &texture;
        BindSampler(m_Samplers[slot]);
    }

    /// The node's texture of the descriptor, unless the slot already holds the node's
    void BindNode(s32 slot, const Node* node, const Descriptor& descriptor) {
        if (slot == kNoSlot || m_Nodes[slot] == node) return;
        m_Nodes[slot] = node;
        Bind(slot, node->FindResource(descriptor.slot)->data->texture);
    }

private:
    void BindSampler(s32 sampler) {
        const ProgramSampler& s = m_Program.samplers[sampler];
        const agl::TexData* texture = m_Textures[s.texture_slot];
        if (texture == nullptr) {
            const MaterialTexture* own = m_Material.textures[s.texture_slot];
            texture = own != nullptr ? own->data : nullptr;
        }
        if (texture == nullptr) return;
        const nn::gfx::DescriptorSlot samplerId = m_Program.resource->sampler_ids[s.texture_slot];
        if (!texture->slot.IsValid() || !samplerId.IsValid()) return;
        agl::BindTextureIds(m_Holder.pCommands, s.location, static_cast<s32>(texture->slot.GetIndex()), static_cast<u16>(samplerId.GetIndex()));
    }

    const ShapeProgram& m_Program;
    const ShapeMaterial& m_Material;
    agl::DrawHolder& m_Holder;
    s32 m_Samplers[kTextureSlots];
    const Node* m_Nodes[kTextureSlots] = {};
    const agl::TexData* m_Textures[kTextureSlots] = {};
};

}  // namespace

const DrawGlobals* DrawGlobals::GetInstance() { return *static_cast<const DrawGlobals* const*>(engine::GetAddresses().pDrawGlobals); }
const TerrainManager* TerrainManager::GetInstance() {
    return *static_cast<const TerrainManager* const*>(engine::GetAddresses().pTerrainManager);
}

bool DrawGlobals::IsTerrainDrawn() const {
    if ((flags & kTerrainFlags) != kTerrainFlags || busy != 0) return false;
    if ((config->flags & 1u) == 0) return false;
    if (draw_override == nullptr) return true;
    return (draw_override->flags & 1u) == 0 && draw_override->mode == kTerrainOverrideMode;
}

void Drawable::DrawShape(u32 viewIndex, const DrawArgs& args) {
    agl::DrawContext* ctx = args.ctx;
    auto& holder = *reinterpret_cast<agl::DrawHolder*>(ctx->pJob);
    const u8 pass = ctx->passByte;
    const Scene* scene = drawer;
    const DrawerUnit* unit = static_cast<const DrawerUnit*>(scene->view_slots[0]);
    const DrawViewEntry& entry = scene->views[viewIndex < static_cast<u32>(scene->views.size()) ? static_cast<s32>(viewIndex) : 0];
    const DrawView& view = *entry.view;
    const DrawGlobals& globals = *DrawGlobals::GetInstance();
    const TerrainManager& manager = *TerrainManager::GetInstance();
    GridMesh* const* meshes = pass == static_cast<u8>(TerrainPass::kAltMeshes) ? manager.cube_meshes : view.meshes;

    if (!globals.IsTerrainDrawn()) return;
    if ((view.flags & DrawView::Flag_NoDraw) != 0 || scene->root == nullptr) return;

    GroundStage* stage = nullptr;
    for (s32 i = 0; i < view.stages.size(); i++) {
        if (static_cast<const StageHeader*>(view.stages[i])->type == kGroundStageType) {
            stage = static_cast<GroundStage*>(view.stages[i]);
            break;
        }
    }

    const u32* materials = unit->material_indices;
    const u32* found = std::find(materials, materials + DrawerUnit::kMaterialCount, args.shape->material_index);
    if (found == materials + DrawerUnit::kMaterialCount) return;
    const MaterialTextureSlots& unitSlots = unit->texture_slots[found - materials];

    ShapeInfo shape;
    if (!ShapeParse(args.shape->GetName(), pass, &shape)) return;
    if (args.locations == nullptr || args.locations->table == nullptr) return;
    const LocationTable& locations = *args.locations->table;
    if (!ShapeGate(shape, pass, scene->settings->flags, manager.cascades_disabled)) return;

    MaskCacheArgs lookup;
    lookup.cache = &cache;
    lookup.drawer_view = viewIndex;
    lookup.ctx = ctx;
    lookup.cameras = static_cast<const CameraTable*>(ctx->pRenderPass);
    lookup.workers = globals.config->workers;
    lookup.deformables = &scene->deformables;
    lookup.occluder = entry.occluder;
    lookup.stage = stage;
    lookup.alt_far = manager.cube_far;
    lookup.cascades = globals.config->cascades;
    const RecordMask mask{MaskCacheLookup(lookup)->mask};

    const auto& program = *static_cast<const ShapeProgram*>(args.shape->resource->passes[pass].pProgram);
    ShapeTextures bound(program, args.shape->GetMaterial(), holder);
    agl::record::BindBlock(holder, entry.view_block, locations.GetBlockLocation(unit->view_block), 0);

    const s32 ground = bound.FindSlot(unitSlots.ground);
    const s32 groundSecond = bound.FindSlot(unitSlots.ground_second);
    const s32 extraSlots[5] = {bound.FindSlot(unitSlots.extra0), bound.FindSlot(unitSlots.extra1),
                               bound.FindSlot(unitSlots.extra2), bound.FindSlot(unitSlots.extra3),
                               bound.FindSlot(unitSlots.extra4)};
    const Descriptor& groundDescriptor = *FindDescriptor(*scene, kGroundDescriptor);
    const Descriptor* extraDescriptors[5] = {
        FindDescriptor(*scene, kExtra0Descriptor),       FindDescriptor(*scene, kExtra1Descriptor),
        FindDescriptor(*scene, g_ExtraDescriptorIds[0]), FindDescriptor(*scene, g_ExtraDescriptorIds[1]),
        FindDescriptor(*scene, g_ExtraDescriptorIds[2]),
    };
    auto bindExtras = [&](const TextureEntry& textures) {
        for (u32 k = 0; k < 5; k++) {
            const Node* node = textures.extras[k].node;
            if (k >= 2 && node == nullptr) continue;   // the drawer's own texture stays
            bound.BindNode(extraSlots[k], node, *extraDescriptors[k]);
        }
    };

    meshes[0]->BeginPrimitiveRestart(holder);
    for (u32 k = 0; k < 3; k++) bound.Bind(extraSlots[2 + k], textures[k].data);
    const u32 patchLocation = locations.GetBlockLocation(unit->patch_block);
    const s32 log2Resolution = 31 - std::countl_zero(meshes[0]->GetCellsX());

    const bool mainPass = pass == static_cast<u8>(TerrainPass::kMain) || pass == static_cast<u8>(TerrainPass::kMain2);
    const bool blend = mainPass && shape.blend_kind && (shape.class_mask & 1u) != 0;
    if (blend) {
        agl::DrawState state = ctx->GetDrawState();
        state.depthTest = 1;
        state.depthWrite = 0;
        state.depthFunc = kDepthLess;
        agl::record::Apply(holder, state);
    }

    s32 triangles = 0;
    if (shape.kind == ShapeKind::kSeamZ || shape.kind == ShapeKind::kSeamX) {
        const bool alongX = shape.kind == ShapeKind::kSeamX;
        for (Seam* seam : alongX ? stage->seams_x : stage->seams_z) {
            if (!IsSeamDrawn(*seam, mask)) continue;
            if (seam->pair == nullptr) SeamBlockWrite(stage, seam);
            agl::record::BindBlock(holder, stage->buffers[1], patchLocation, seam->index);
            bound.BindNode(ground, seam->pair->first->main.node, groundDescriptor);
            bound.BindNode(groundSecond, seam->pair->second->main.node, groundDescriptor);
            bindExtras(*seam->pair->first);
            const u32 half = seam->record->IsHalfRes() || seam->neighbour->IsHalfRes() ? 1u : 0u;
            GridMesh* mesh = meshes[(alongX ? 4u : 2u) + half];
            triangles += mesh->Draw(holder, log2Resolution - static_cast<s32>(half)) - 2;
        }
    } else {
        for (Record* record : stage->records) {
            if (!IsRecordDrawn(*record, shape, mask)) continue;
            if (record->entry == nullptr) RecordBlockWrite(stage, record);
            agl::record::BindBlock(holder, stage->buffers[0], patchLocation, record->index);
            bound.BindNode(ground, record->texture.node, groundDescriptor);
            bindExtras(*record->entry);
            const u32 half = record->IsHalfRes() ? 1u : 0u;
            triangles += meshes[half]->Draw(holder, log2Resolution - static_cast<s32>(half)) - 2;
        }
    }

    meshes[0]->EndPrimitiveRestart(holder);
    if (blend) gsys::BindStateGroup(*reinterpret_cast<gsys::JobContext*>(ctx));
    ctx->triangleCount += triangles;
}

}  // namespace tera
